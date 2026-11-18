// Камера и объекты приходят уже готовыми базисами: в ядре нет sin/cos.
// Имена параметров нельзя называть local/global/constant/private.
//
// За кадр запускаются два ядра:
//   setup_triangles -- по одному потоку на грань:
//                          - переводит вершины в систему камеры,
//                          - отсекает тыльные грани и ближней плоскостью,
//                          - проецирует на экран,
//                          - считает цвет.
//                          Результат -- готовые проекции полигонов.
//   render_kernel -- по одному потоку на пиксель, потоки сгруппированы в тайлы экрана
//                     (TILE_W x TILE_H пикселей - один тайл). Сначала трассируется
//                     террейн и оси, затем рисуются полигоны. Каждый полигон заранее
//                     отбирает только те полигоны, что на него попадают.
// Глубина везде одна: расстояние вдоль +Z камеры (cam.z).
//
// Цвета в сцене задаются как на экране (sRGB). Освещение и смешивание считаем
// в линейном пространстве, а при выводе кодируем обратно (srgbToLinear/linearToSrgb).
//
// Размер тайла задает хост через -DTILE_W -DTILE_H.


#ifndef TILE_W
#define TILE_W 16
#endif
#ifndef TILE_H
#define TILE_H 16
#endif
#define GROUP_SIZE (TILE_W * TILE_H)

// Если ядро собрано с -DOUTPUT_IMAGE, кадр пишется прямо в общую с OpenGL текстуру,
// иначе -- в обычный буфер uchar4 (запасной путь без CL-GL interop).

typedef struct {
    float4 right;      // ось X камеры в мире
    float4 up;         // ось Y камеры в мире
    float4 forward;    // куда смотрит камера
    float4 position;   // xyz, fov в w
    float aspect;
    float pad0, pad1, pad2;
} CameraGPU;

typedef struct {
    float4 axisX;      // локальная X * scale.x в мире
    float4 axisY;
    float4 axisZ;
    float4 position;
    float4 color;      // rgb
    int4 ranges;       // vertexOffset, vertexCount, faceOffset, faceCount
} ObjectGPU;

// Раскладка совпадает с GpuTerrain в cl_renderer.h.
typedef struct {
    float4 bounds;       // x,y = minX,minZ угла террейна; z = размер клетки; w = размер тайла
    int4   cells;        // x,y = клеток по X и по Z; z = 1, если террейн включен
    float4 heightRange;  // x = minH, y = maxH, z = толщина сетки, w = длина оси Y
    float4 tileLight;    // цвета шахматки и линий сетки (rgb)
    float4 tileDark;
    float4 gridColor;
} TerrainGPU;

// Готовый к растеризации полигон (раскладка совпадает с GpuTriangle в cl_renderer.h).
// У грани после обрезки может получиться 4 вершины, поэтому на грань отводится 2 слота.
// Пустой слот имеет bounds с minX > maxX -- тест по рамке отбросит его сам.
typedef struct {
    float4 v0;      // xy -- экранные координаты, z -- 1/z камеры, w (только у v0) -- площадь
    float4 v1;
    float4 v2;
    float4 bounds;  // minX, minY, maxX, maxY в пикселях
    float4 color;   // итоговый цвет (линейный) с учетом освещения
} TriGPU;

/**
 * @brief Направление на свет в мире (единичный вектор) -- общее для граней и террейна.
 * @return Направление на источник света.
 */
float3 sceneLightWorld() {
    return normalize((float3)(0.45f, 0.85f, -0.25f));
}

/**
 * @brief Переводит цвет из sRGB в линейное пространство (приближение гаммой 2.2).
 * @param c Цвет sRGB, компоненты 0..1.
 * @return Линейный цвет.
 */
float3 srgbToLinear(float3 c) {
    return pow(max(c, (float3)(0.0f)), (float3)(2.2f));
}

/**
 * @brief Переводит линейный цвет в sRGB для вывода на экран (гамма 1/2.2).
 * @param c Линейный цвет; значения вне 0..1 обрезаются.
 * @return Цвет sRGB.
 */
float3 linearToSrgb(float3 c) {
    return pow(clamp(c, 0.0f, 1.0f), (float3)(1.0f / 2.2f));
}

/**
 * @brief Переводит точку из локальных координат объекта в мир.
 * @param obj   Объект: оси (уже со масштабом и поворотом) и положение.
 * @param point Точка в локальных координатах.
 * @return Точка в мире.
 */
float3 objectToWorld(ObjectGPU obj, float3 point) {
    return obj.axisX.xyz * point.x + obj.axisY.xyz * point.y + obj.axisZ.xyz * point.z + obj.position.xyz;
}

/**
 * @brief Переводит точку из мира в систему камеры.
 * Камера в своей системе стоит в нуле и смотрит вдоль +Z; x -- вправо, y -- вверх.
 * @param cam   Камера.
 * @param world Точка в мире.
 * @return Точка в системе камеры; ее z -- глубина.
 */
float3 worldToCamera(CameraGPU cam, float3 world) {
    float3 d = world - cam.position.xyz;
    return (float3)(dot(d, cam.right.xyz), dot(d, cam.up.xyz), dot(d, cam.forward.xyz));
}

/**
 * @brief Удвоенная знаковая площадь треугольника abc на экране.
 * @param a Вершина.
 * @param b Вершина.
 * @param c Вершина.
 * @return Площадь со знаком (знак зависит от обхода).
 */
float screenArea(float2 a, float2 b, float2 c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

/**
 * @brief Барицентрические координаты точки относительно экранного треугольника.
 * Внутри треугольника все три компоненты неотрицательны.
 * @param p    Точка (центр пикселя).
 * @param a    Вершина 0.
 * @param b    Вершина 1.
 * @param c    Вершина 2.
 * @param area Площадь треугольника abc (screenArea(a, b, c)).
 * @return Веса вершин (w0, w1, w2).
 */
float3 barycentric(float2 p, float2 a, float2 b, float2 c, float area) {
    return (float3)(screenArea(b, c, p), screenArea(c, a, p), screenArea(a, b, p)) / area;
}

/**
 * @brief Обрезает треугольник ближней плоскостью (z = 0.05).
 * Без обрезки вершина за камерой проецируется «не туда», и грань пропадает или растягивается на весь кадр.
 * @param a Вершина в системе камеры.
 * @param b Вершина в системе камеры.
 * @param c Вершина в системе камеры.
 * @param[out] outPoly Результат: 3 или 4 вершины (массив минимум на 4 элемента).
 * @return Число вершин результата; 0, если треугольник целиком за камерой.
 */
int clipNear(float3 a, float3 b, float3 c, __private float3* outPoly) {
    const float nearZ = 0.05f;
    float3 src[3] = {a, b, c};
    int inside[3];
    int countIn = 0;
    for (int i = 0; i < 3; ++i) {
        inside[i] = src[i].z >= nearZ;
        countIn += inside[i];
    }
    if (countIn == 0) return 0;
    if (countIn == 3) {
        outPoly[0] = a;
        outPoly[1] = b;
        outPoly[2] = c;
        return 3;
    }

    int n = 0;
    for (int i = 0; i < 3; ++i) {
        int prev = (i + 2) % 3;
        float3 cur = src[i];
        float3 before = src[prev];
        if (inside[i]) {
            if (!inside[prev]) {
                float t = (nearZ - before.z) / (cur.z - before.z);
                outPoly[n++] = before + t * (cur - before);
            }
            outPoly[n++] = cur;
        } else if (inside[prev]) {
            float t = (nearZ - before.z) / (cur.z - before.z);
            outPoly[n++] = before + t * (cur - before);
        }
    }
    return n;
}

/**
 * @brief Проецирует точку из системы камеры на экран.
 * Точка должна лежать перед ближней плоскостью (z >= 0.05).
 * @param cam    Точка в системе камеры.
 * @param focal  1 / tan(fov / 2); считается один раз за кадр.
 * @param aspect Ширина / высота кадра.
 * @param width  Ширина кадра, пиксели.
 * @param height Высота кадра, пиксели.
 * @return Экранные координаты в пикселях (y растет вниз).
 */
float2 projectPoint(float3 cam, float focal, float aspect, int width, int height) {
    float nx = (cam.x / cam.z) * (focal / aspect);
    float ny = (cam.y / cam.z) * focal;
    return (float2)((nx * 0.5f + 0.5f) * (float)width,
                    (1.0f - (ny * 0.5f + 0.5f)) * (float)height);
}

/**
 * @brief Собирает готовый экранный треугольник TriGPU.
 * Хранит 1/z в вершинах (именно оно линейно меняется по экрану) и площадь для барицентрических координат.
 * @param c0 Вершина 0 в системе камеры (после обрезки).
 * @param c1 Вершина 1.
 * @param c2 Вершина 2.
 * @param color  Итоговый (линейный) цвет грани.
 * @param focal  1 / tan(fov / 2).
 * @param aspect Ширина / высота кадра.
 * @param width  Ширина кадра.
 * @param height Высота кадра.
 * @param[out] out Результат.
 * @return 0 для вырожденного треугольника (нулевая площадь), иначе 1.
 */
int makeTriangle(
    float3 c0, float3 c1, float3 c2, float3 color,
    float focal, float aspect, int width, int height,
    __private TriGPU* out
) {
    c0.z = max(c0.z, 0.05f);
    c1.z = max(c1.z, 0.05f);
    c2.z = max(c2.z, 0.05f);
    float2 s0 = projectPoint(c0, focal, aspect, width, height);
    float2 s1 = projectPoint(c1, focal, aspect, width, height);
    float2 s2 = projectPoint(c2, focal, aspect, width, height);

    float area = screenArea(s0, s1, s2);
    if (fabs(area) < 1e-4f) return 0;

    // Храним 1/z, а не z: именно 1/z линейно меняется по экрану (перспектива).
    out->v0 = (float4)(s0.x, s0.y, 1.0f / c0.z, area);
    out->v1 = (float4)(s1.x, s1.y, 1.0f / c1.z, 0.0f);
    out->v2 = (float4)(s2.x, s2.y, 1.0f / c2.z, 0.0f);
    out->bounds = (float4)(min(s0.x, min(s1.x, s2.x)), min(s0.y, min(s1.y, s2.y)),
                           max(s0.x, max(s1.x, s2.x)), max(s0.y, max(s1.y, s2.y)));
    out->color = (float4)(color, 1.0f);
    return 1;
}

/**
 * @brief Ядро подготовки граней: один поток -- одна грань.
 * Переводит вершины в систему камеры, отсекает тыльные грани и ближней плоскостью, считает цвет с
 * освещением и проецирует на экран. Каждой грани отведено 2 слота (обрезка дает до двух треугольников);
 * пустой слот имеет рамку с minX > maxX. Вызывается каждый кадр, потому что проекция зависит от камеры.
 * @param cameraIn  Камера.
 * @param objects    Объекты сцены.
 * @param objectCount Число объектов.
 * @param vertices   Локальные вершины всех объектов.
 * @param faces      Грани (a, b, c, номер объекта).
 * @param faceCount  Число граней.
 * @param width      Ширина кадра.
 * @param height     Высота кадра.
 * @param[out] triangles Готовые треугольники, 2 слота на грань.
 */
__kernel void setup_triangles(
    __global const CameraGPU* cameraIn,
    __global const ObjectGPU* objects,
    int objectCount,
    __global const float4* vertices,
    __global const int4* faces,
    int faceCount,
    int width,
    int height,
    __global TriGPU* triangles
) {
    int f = get_global_id(0);
    if (f >= faceCount) return;

    // Оба слота сначала помечаем пустыми.
    TriGPU empty;
    empty.v0 = empty.v1 = empty.v2 = empty.color = (float4)(0.0f);
    empty.bounds = (float4)(1.0f, 1.0f, 0.0f, 0.0f);
    triangles[2 * f] = empty;
    triangles[2 * f + 1] = empty;

    CameraGPU cam = cameraIn[0];
    int4 face = faces[f];
    int objIndex = face.w;
    if (objIndex < 0 || objIndex >= objectCount) return;

    ObjectGPU obj = objects[objIndex];
    if (face.x < 0 || face.y < 0 || face.z < 0 ||
        face.x >= obj.ranges.y || face.y >= obj.ranges.y || face.z >= obj.ranges.y) {
        return;
    }

    int base = obj.ranges.x;
    float3 c0 = worldToCamera(cam, objectToWorld(obj, vertices[base + face.x].xyz));
    float3 c1 = worldToCamera(cam, objectToWorld(obj, vertices[base + face.y].xyz));
    float3 c2 = worldToCamera(cam, objectToWorld(obj, vertices[base + face.z].xyz));

    // Камера в нуле смотрит в +Z. Лицевая грань смотрит на камеру, ее нормаль против c0.
    // Так отсекается внутренняя сторона, независимо от переворота Y на экране.
    float3 faceNormal = cross(c1 - c0, c2 - c0);
    if (dot(faceNormal, c0) >= 0.0f) return;

    float3 poly[4];
    int n = clipNear(c0, c1, c2, poly);
    if (n < 3) return;

    // Плоский Ламберт: цвет один на всю грань, считаем его здесь, а не в каждом пикселе.
    float3 lightCam = normalize(worldToCamera(cam, cam.position.xyz + sceneLightWorld()));
    float diffuse = max(dot(normalize(faceNormal), lightCam), 0.0f);
    float3 color = srgbToLinear(obj.color.xyz) * (0.18f + 0.82f * diffuse);

    float focal = 1.0f / tan(cam.position.w * 0.5f);
    TriGPU tri;
    if (makeTriangle(poly[0], poly[1], poly[2], color, focal, cam.aspect, width, height, &tri)) {
        triangles[2 * f] = tri;
    }
    if (n == 4 && makeTriangle(poly[0], poly[2], poly[3], color, focal, cam.aspect, width, height, &tri)) {
        triangles[2 * f + 1] = tri;
    }
}

// ---------------------------------------------------------------------------
// Террейн
// ---------------------------------------------------------------------------

/**
 * @brief Сужает интервал [tNear, tFar] параметра луча до пересечения с отрезком [lo, hi] по одной оси (метод плит).
 * @param origin Координата начала луча по оси.
 * @param dir    Компонента направления луча по оси.
 * @param lo     Нижняя граница.
 * @param hi     Верхняя граница.
 * @param[in,out] tNear Начало интервала.
 * @param[in,out] tFar  Конец интервала.
 * @return 0, если луч мимо (интервал пуст).
 */
int clipSlab(float origin, float dir, float lo, float hi, __private float* tNear, __private float* tFar) {
    if (fabs(dir) < 1e-8f) return origin >= lo && origin <= hi;
    float inv = 1.0f / dir;
    float a = (lo - origin) * inv;
    float b = (hi - origin) * inv;
    *tNear = max(*tNear, min(a, b));
    *tFar = min(*tFar, max(a, b));
    return *tNear <= *tFar;
}

/**
 * @brief Пересечение луча с треугольником (Меллер -- Трамбор), без отсечения по сторонам.
 * @param o Начало луча.
 * @param d Направление луча.
 * @param a Вершина 0.
 * @param b Вершина 1.
 * @param c Вершина 2.
 * @param[out] hitT Параметр точки пересечения (t >= 0.05).
 * @return 1, если пересечение есть.
 */
int rayTriangle(float3 o, float3 d, float3 a, float3 b, float3 c, __private float* hitT) {
    float3 e1 = b - a;
    float3 e2 = c - a;
    float3 p = cross(d, e2);
    float det = dot(e1, p);
    if (fabs(det) < 1e-9f) return 0;
    float inv = 1.0f / det;
    float3 s = o - a;
    float u = dot(s, p) * inv;
    if (u < -1e-5f || u > 1.00001f) return 0;
    float3 q = cross(s, e1);
    float v = dot(d, q) * inv;
    if (v < -1e-5f || u + v > 1.00001f) return 0;
    float t = dot(e2, q) * inv;
    if (t < 0.05f) return 0;
    *hitT = t;
    return 1;
}

/**
 * @brief Ищет ближайшее пересечение луча с картой высот.
 *
 * Идем по клеткам сетки в порядке удаления от камеры (алгоритм DDA в плоскости XZ). Каждая клетка --
 * два треугольника с диагональю (0,0)-(1,1). Первая клетка, где нашлось пересечение, и содержит
 * ближайшую точку, поэтому дальше можно не идти. Направление d имеет z-компоненту камеры,
 * равную 1, поэтому параметр t совпадает с глубиной.
 *
 * @param terrain Параметры террейна.
 * @param heights Карта высот.
 * @param o Начало луча (камера).
 * @param d Направление луча.
 * @param[out] hitT Параметр точки пересечения.
 * @param[out] hitNormal Нормаль поверхности, повернутая к камере.
 * @return 1, если луч попал в террейн.
 */
int traceTerrain(
    TerrainGPU terrain,
    __global const float* heights,
    float3 o,
    float3 d,
    __private float* hitT,
    __private float3* hitNormal
) {
    const float cs = terrain.bounds.z;
    const int nx = terrain.cells.x;
    const int nz = terrain.cells.y;
    const int stride = nx + 1;
    const float minX = terrain.bounds.x;
    const float minZ = terrain.bounds.y;

    // Ограничиваем луч коробкой террейна. Верх и низ коробки -- min/max высот,
    // так что луч, летящий высоко над холмами, отсекается сразу.
    float tNear = 0.05f;
    float tFar = 1e9f;
    if (!clipSlab(o.x, d.x, minX, minX + cs * (float)nx, &tNear, &tFar)) return 0;
    if (!clipSlab(o.z, d.z, minZ, minZ + cs * (float)nz, &tNear, &tFar)) return 0;
    if (!clipSlab(o.y, d.y, terrain.heightRange.x - 1e-3f, terrain.heightRange.y + 1e-3f, &tNear, &tFar)) return 0;

    // Стартовая клетка -- та, где луч входит в коробку.
    float3 start = o + d * tNear;
    int ix = clamp((int)floor((start.x - minX) / cs), 0, nx - 1);
    int iz = clamp((int)floor((start.z - minZ) / cs), 0, nz - 1);

    // Параметры DDA: шаг по клеткам, значение t до следующей границы и t между границами.
    int stepX = d.x > 0.0f ? 1 : -1;
    int stepZ = d.z > 0.0f ? 1 : -1;
    float tDeltaX = 1e30f, tDeltaZ = 1e30f, tMaxX = 1e30f, tMaxZ = 1e30f;
    if (fabs(d.x) > 1e-8f) {
        tDeltaX = cs / fabs(d.x);
        tMaxX = (minX + (float)(ix + (stepX > 0 ? 1 : 0)) * cs - o.x) / d.x;
    }
    if (fabs(d.z) > 1e-8f) {
        tDeltaZ = cs / fabs(d.z);
        tMaxZ = (minZ + (float)(iz + (stepZ > 0 ? 1 : 0)) * cs - o.z) / d.z;
    }

    float tCell = tNear;
    for (int iter = 0; iter < nx + nz + 4; ++iter) {
        float tExit = min(min(tMaxX, tMaxZ), tFar);

        float h00 = heights[iz * stride + ix];
        float h10 = heights[iz * stride + ix + 1];
        float h01 = heights[(iz + 1) * stride + ix];
        float h11 = heights[(iz + 1) * stride + ix + 1];

        // Быстрый отказ: на протяжении клетки луч целиком выше или ниже ее высот.
        float yA = o.y + d.y * tCell;
        float yB = o.y + d.y * tExit;
        float cellMin = min(min(h00, h10), min(h01, h11));
        float cellMax = max(max(h00, h10), max(h01, h11));
        if (!(min(yA, yB) > cellMax || max(yA, yB) < cellMin)) {
            float x0 = minX + (float)ix * cs;
            float z0 = minZ + (float)iz * cs;
            float3 p00 = (float3)(x0,      h00, z0);
            float3 p10 = (float3)(x0 + cs, h10, z0);
            float3 p01 = (float3)(x0,      h01, z0 + cs);
            float3 p11 = (float3)(x0 + cs, h11, z0 + cs);

            float best = 1e30f;
            float t;
            float3 n = (float3)(0.0f, 1.0f, 0.0f);
            if (rayTriangle(o, d, p00, p01, p11, &t)) {
                best = t;
                n = cross(p01 - p00, p11 - p00);
            }
            if (rayTriangle(o, d, p00, p11, p10, &t) && t < best) {
                best = t;
                n = cross(p11 - p00, p10 - p00);
            }
            if (best < 1e29f) {
                n = normalize(n);
                // Смотрим на поверхность снизу -- разворачиваем нормаль к камере.
                if (dot(n, d) > 0.0f) n = -n;
                *hitT = best;
                *hitNormal = n;
                return 1;
            }
        }

        if (tExit >= tFar) break;
        // Переходим в соседнюю клетку через ближайшую границу.
        if (tMaxX < tMaxZ) {
            ix += stepX;
            tCell = tMaxX;
            tMaxX += tDeltaX;
        } else {
            iz += stepZ;
            tCell = tMaxZ;
            tMaxZ += tDeltaZ;
        }
        if (ix < 0 || ix >= nx || iz < 0 || iz >= nz) break;
    }
    return 0;
}

/**
 * @brief Покрытие пикселя линией: 1 внутри, 0 снаружи, на границе плавный переход шириной в один пиксель.
 * @param distance  Расстояние от точки до оси линии (мир).
 * @param halfWidth Половина толщины линии (мир).
 * @param footprint Размер пикселя в мире.
 * @return Покрытие 0..1.
 */
float lineCoverage(float distance, float halfWidth, float footprint) {
    return clamp((halfWidth - distance) / footprint + 0.5f, 0.0f, 1.0f);
}

/**
 * @brief Цвет точки террейна: шахматка, линии сетки, оси X и Z, затем освещение.
 * Вдали линии сетки тоньше пикселя и мерцали бы, поэтому их яркость плавно гасится.
 * Оси рисуются поверх сетки без освещения: красная X -- линия z = 0, синяя Z -- линия x = 0.
 * @param terrain   Параметры террейна.
 * @param p         Точка на поверхности (мир).
 * @param normal    Нормаль поверхности.
 * @param lightWorld Направление на свет.
 * @param footprint  Размер пикселя в мире в этой точке.
 * @return Линейный цвет.
 */
float3 shadeTerrain(TerrainGPU terrain, float3 p, float3 normal, float3 lightWorld, float footprint) {
    float tile = terrain.bounds.w;
    float gx = p.x / tile;
    float gz = p.z / tile;

    // Четность суммы индексов плитки дает шахматный узор.
    int parity = ((int)floor(gx) + (int)floor(gz)) & 1;
    float3 albedo = srgbToLinear(parity ? terrain.tileDark.xyz : terrain.tileLight.xyz);

    float diffuse = max(dot(normal, lightWorld), 0.0f);
    float3 lit = albedo * (0.18f + 0.82f * diffuse);

    // Линии сетки лежат на границах плиток. Вдали они тоньше пикселя и мерцали бы,
    // поэтому их яркость плавно гасится, когда ширина линии меньше пикселя.
    float fx = gx - floor(gx);
    float fz = gz - floor(gz);
    float edgeDist = min(min(fx, 1.0f - fx), min(fz, 1.0f - fz)) * tile;
    float gridWidth = terrain.heightRange.z;
    float gridMask = lineCoverage(edgeDist, 0.5f * gridWidth, footprint) * clamp(gridWidth / footprint, 0.0f, 1.0f);
    lit = mix(lit, srgbToLinear(terrain.gridColor.xyz) * (0.18f + 0.82f * diffuse), gridMask);

    // Оси рисуем поверх сетки, без освещения -- цвета остаются чистыми.
    // Ось X (красная) -- это линия z = 0, ось Z (синяя) -- линия x = 0.
    // Минимальная ширина оси ограничена снизу размером пикселя, чтобы она не пропадала вдали.
    float axisHalf = max(0.07f, footprint);
    float xMask = lineCoverage(fabs(p.z), axisHalf, footprint);
    float zMask = lineCoverage(fabs(p.x), axisHalf, footprint);
    lit = mix(lit, srgbToLinear((float3)(0.90f, 0.20f, 0.20f)), xMask);
    lit = mix(lit, srgbToLinear((float3)(0.25f, 0.45f, 0.95f)), zMask);
    return lit;
}

/**
 * @brief Вертикальная ось Y (зеленая) в начале координат: тонкий цилиндр вверх.
 * Находит точку луча, ближайшую к вертикальной прямой x = z = 0, и проверяет радиус.
 * @param o Начало луча.
 * @param d Направление луча.
 * @param minY Нижний конец оси (закрывается рельефом).
 * @param maxY Верхний конец оси.
 * @param footprintPerT Мировой размер пикселя на единицу t (дает минимальную толщину).
 * @param depthLimit Дальше этой глубины ось уже закрыта чем-то другим.
 * @param[out] hitT Параметр точки пересечения.
 * @return 1, если луч задел ось.
 */
int hitAxisY(
    float3 o, float3 d, float minY, float maxY,
    float footprintPerT, float depthLimit,
    __private float* hitT
) {
    float dd = d.x * d.x + d.z * d.z;
    if (dd < 1e-10f) return 0;
    float tc = -(o.x * d.x + o.z * d.z) / dd;
    if (tc < 0.05f || tc >= depthLimit) return 0;
    float cx = o.x + d.x * tc;
    float cz = o.z + d.z * tc;
    float radius = max(0.05f, footprintPerT * tc);
    if (cx * cx + cz * cz > radius * radius) return 0;
    float y = o.y + d.y * tc;
    if (y < minY || y > maxY) return 0;
    *hitT = tc;
    return 1;
}

/**
 * @brief Ядро отрисовки: один поток -- один пиксель, потоки сгруппированы в тайлы экрана.
 *
 * Цвет пикселя: фон -> террейн и оси (трассировка луча) -> полигоны (через общий список тайла).
 * Результат в sRGB пишется в изображение (-DOUTPUT_IMAGE) или в буфер uchar4.
 *
 * Тайловая отрисовка. Вместо того чтобы каждый пиксель проверял ВСЕ полигоны сцены, экран
 * режется на тайлы, и тайл выясняет, какие полигоны вообще
 * заходят на его участок экрана. Дальше его пиксели перебирают только этот короткий список.
 * Работа идет порциями по GROUP_SIZE полигонов:
 *  1. каждый поток группы берет ОДИН полигон порции и проверяет его рамку на пересечение
 *     с тайлом; подходящие дописывает в общий (локальный) список;
 *  2. барьер -- список готов;
 *  3. все пиксели плитки рисуют полигоны из списка;
 *  4. барьер -- можно собирать следующую порцию.
 * Порядок в списке не фиксирован (потоки пишут как успеют), поэтому при одинаковой глубине
 * побеждает полигон с меньшим номером: картинка не зависит от порядка потоков.
 *
 * @param output        Выход: текстура окна или буфер пикселей.
 * @param width         Ширина кадра.
 * @param height        Высота кадра.
 * @param cameraIn      Камера.
 * @param triangles     Готовые полигоны из setup_triangles.
 * @param triangleCount Число слотов полигонов.
 * @param terrainIn     Параметры террейна.
 * @param heights       Карта высот.
 */
__kernel __attribute__((reqd_work_group_size(TILE_W, TILE_H, 1)))
void render_kernel(
#ifdef OUTPUT_IMAGE
    __write_only image2d_t output,
#else
    __global uchar4* output,
#endif
    int width,
    int height,
    __global const CameraGPU* cameraIn,
    __global const TriGPU* triangles,
    int triangleCount,
    __global const TerrainGPU* terrainIn,
    __global const float* heights
) {
    // Список полигонов текущей порции, пересекающих тайл, и его длина.
    __local int tileList[GROUP_SIZE];
    __local int tileCount;

    int x = get_global_id(0);
    int y = get_global_id(1);
    int lid = (int)get_local_id(1) * TILE_W + (int)get_local_id(0);

    // Потоки за краем кадра НЕ выходят досрочно: им нужно участвовать в барьерах.
    bool inside = (x < width) && (y < height);

    // Границы тайла на экране.
    float tileX0 = (float)(get_group_id(0) * TILE_W);
    float tileY0 = (float)(get_group_id(1) * TILE_H);
    float tileX1 = tileX0 + (float)TILE_W;
    float tileY1 = tileY0 + (float)TILE_H;

    float2 pixel = (float2)((float)x + 0.5f, (float)y + 0.5f);
    CameraGPU cam = cameraIn[0];

    // Фон -- вертикальный градиент.
    float t = (float)y / (float)height;
    float3 color = srgbToLinear(mix((float3)(0.16f, 0.20f, 0.28f), (float3)(0.05f, 0.06f, 0.08f), t));
    float bestDepth = 1e9f;
    int bestTri = -1;   // -1: пока никакой полигон не победил (фон/террейн/ось)

    // --- Проход 1: террейн и оси ---
    // Луч через пиксель -- обратная операция к projectPoint. Z-компонента в системе камеры
    // равна 1, так что параметр луча t равен глубине и сравним с глубиной полигонов.
    TerrainGPU terrain = terrainIn[0];
    if (inside && terrain.cells.z != 0) {
        float3 lightWorld = sceneLightWorld();
        float tanHalf = tan(cam.position.w * 0.5f);
        float ndcX = (pixel.x / (float)width) * 2.0f - 1.0f;
        float ndcY = 1.0f - (pixel.y / (float)height) * 2.0f;
        float3 rayDir = cam.right.xyz * (ndcX * cam.aspect * tanHalf)
                      + cam.up.xyz * (ndcY * tanHalf)
                      + cam.forward.xyz;
        float3 rayOrigin = cam.position.xyz;
        // Мировой размер пикселя на единицу t -- нужен для сглаживания линий.
        float footprintPerT = length(rayDir) * 2.0f * tanHalf / (float)height;

        float hitT;
        float3 hitNormal;
        if (traceTerrain(terrain, heights, rayOrigin, rayDir, &hitT, &hitNormal)) {
            float3 hitPoint = rayOrigin + rayDir * hitT;
            float footprint = max(footprintPerT * hitT, 1e-4f);
            color = shadeTerrain(terrain, hitPoint, hitNormal, lightWorld, footprint);
            bestDepth = hitT;
        }

        // Ось Y видна, пока не закрыта рельефом.
        float axisT;
        if (hitAxisY(rayOrigin, rayDir, terrain.heightRange.x - 1.0f, terrain.heightRange.w,
                     footprintPerT, bestDepth, &axisT)) {
            color = srgbToLinear((float3)(0.25f, 0.85f, 0.30f));
            bestDepth = axisT;
        }
    }

    // --- Проход 2: полигоны, порциями через список тайла ---
    for (int base = 0; base < triangleCount; base += GROUP_SIZE) {
        if (lid == 0) tileCount = 0;
        barrier(CLK_LOCAL_MEM_FENCE);

        // Шаг 1: поток lid проверяет свой полигон порции.
        int i = base + lid;
        if (i < triangleCount) {
            float4 box = triangles[i].bounds;
            // Рамка пересекает плитку? (пустые слоты имеют minX > maxX и отсеются сами)
            if (box.x < tileX1 && box.z > tileX0 && box.y < tileY1 && box.w > tileY0) {
                int slot = atomic_inc(&tileCount);
                tileList[slot] = i;
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // Шаг 3: рисуем только отобранные полигоны.
        int n = tileCount;
        if (inside) {
            for (int k = 0; k < n; ++k) {
                int idx = tileList[k];
                TriGPU tri = triangles[idx];
                float3 w = barycentric(pixel, tri.v0.xy, tri.v1.xy, tri.v2.xy, tri.v0.w);
                if (w.x < 0.0f || w.y < 0.0f || w.z < 0.0f) continue;

                // Перспективно-корректная глубина: интерполируем 1/z и переворачиваем.
                // Для текстур по тому же правилу: uv = (w0*uv0/z0 + w1*uv1/z1 + w2*uv2/z2) * z.
                float invZ = w.x * tri.v0.z + w.y * tri.v1.z + w.z * tri.v2.z;
                float depth = 1.0f / invZ;
                bool closer = depth < bestDepth;
                bool tieWin = (depth == bestDepth) && bestTri >= 0 && idx < bestTri;
                if (closer || tieWin) {
                    bestDepth = depth;
                    bestTri = idx;
                    color = tri.color.xyz;
                }
            }
        }
        // Шаг 4: пока все не дочитали список, перезаписывать его нельзя.
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    if (!inside) return;

    float3 encoded = linearToSrgb(color);
#ifdef OUTPUT_IMAGE
    write_imagef(output, (int2)(x, y), (float4)(encoded, 1.0f));
#else
    output[y * width + x] = (uchar4)(convert_uchar_sat_rte(encoded.x * 255.0f),
                                     convert_uchar_sat_rte(encoded.y * 255.0f),
                                     convert_uchar_sat_rte(encoded.z * 255.0f),
                                     255);
#endif
}
