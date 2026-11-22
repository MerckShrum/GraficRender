// Имена параметров нельзя называть local/global/constant/private.
//
// Как устроен кадр
// ----------------
//   setup_triangles -- по одному потоку на грань: переводит мировые вершины в систему камеры,
//                     отсекает тыльные грани и ближней плоскостью и проецирует на экран.
//                     Результат -- экранные треугольники (только геометрия, без цвета).
//   render_kernel   -- по одному потоку на пиксель, потоки сгруппированы в ПЛИТКИ экрана
//                     (TILE_W x TILE_H пикселей = одна рабочая группа). Делает три вещи:
//                       1. ПЕРВИЧНАЯ ВИДИМОСТЬ: какая поверхность видна в пикселе -- террейн,
//                          ось или треугольник (плитка заранее отбирает нужные треугольники).
//                       2. ОСВЕЩЕНИЕ в найденной точке по материалу: прямой свет с тенью
//                          (теневой луч к солнцу), блики, рассеянная подсветка.
//                       3. ВТОРИЧНЫЕ ЛУЧИ (трассировка Уиттеда): зеркальное отражение и
//                          преломление в прозрачных материалах -- лучи ищут пересечения в BVH
//                          (треугольники) и в карте высот (террейн).
// Глубина первичных лучей -- расстояние вдоль +Z камеры (cam.z).
//
// Цвета в сцене задаются как на экране (sRGB). Освещение и смешивание считаем
// в линейном пространстве, а при выводе кодируем обратно (см. srgbToLinear/linearToSrgb).
//
// Размер плитки задает хост через -DTILE_W=.. -DTILE_H=.. (подбирается под устройство).
#ifndef TILE_W
#define TILE_W 16
#endif
#ifndef TILE_H
#define TILE_H 16
#endif
#define GROUP_SIZE (TILE_W * TILE_H)

// Размеры стеков (private-память потока): глубина BVH и очередь лучей трассировки.
#define BVH_STACK 32
#define RAY_STACK 8
// Сколько прозрачных поверхностей теневой луч может пройти насквозь, прежде чем сдаться.
#define SHADOW_STEPS 6
// Число Пи с запасом знаков: нужно для нормировки бликов (см. shadeLocal).
#define PI_F 3.14159265f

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

// Материал объекта (раскладка совпадает с GpuMaterial на хосте).
typedef struct {
    float4 color;      // rgb -- базовый цвет (sRGB)
    float4 params;     // x: metallic, y: roughness, z: transparency, w: ior
    float4 emission;   // rgb -- собственное свечение (линейное)
} MaterialGPU;

// Треугольник в мировых координатах (раскладка совпадает с GpuWorldTri).
typedef struct {
    float4 v0;
    float4 v1;
    float4 v2;
    int4 info;         // x -- номер объекта (материала)
} WorldTriGPU;

// Узел BVH (раскладка совпадает с GpuBvhNode).
typedef struct {
    float4 bmin;
    float4 bmax;
    int4 link;         // внутренний: x -- правый потомок; лист: x -- начало диапазона, y -- число
} BvhNodeGPU;

// Раскладка совпадает с GpuTerrain в gpu_types.h.
typedef struct {
    float4 bounds;       // x,y = minX,minZ угла террейна; z = размер клетки; w = размер плитки
    int4   cells;        // x,y = клеток по X и по Z; z = 1, если террейн включен
    float4 heightRange;  // x = minH, y = maxH, z = толщина сетки, w = длина оси Y
    float4 tileLight;    // цвета шахматки и линий сетки (rgb)
    float4 tileDark;
    float4 gridColor;
    float4 material;     // x = metallic, y = roughness, z = ior
} TerrainGPU;

// Точечный источник света -- объект-светильник (раскладка совпадает с GpuLight).
typedef struct {
    float4 position;     // xyz -- положение в мире, w -- радиус светящейся области (мягкие тени)
    float4 color;        // rgb -- цвет, умноженный на силу света
    int4   info;         // x -- номер объекта-владельца (его собственная сфера не затеняет свет)
} LightGPU;

// Свет, небо и настройки (раскладка совпадает с GpuSceneParams).
typedef struct {
    float4 lightDir;     // xyz -- на свет (единичный), w = 1, если тени включены
    float4 lightColor;   // rgb -- цвет света, умноженный на яркость
    float4 skyTop;       // sRGB
    float4 skyBottom;    // sRGB
    float4 misc;         // x -- рассеянная подсветка, y -- яркость диска солнца, z -- множитель ослепления, w -- alpha^2 его профиля GGX
    float4 sunDisk;      // xyz -- направление на диск солнца в небе, w -- косинус его углового радиуса
    int4   counts;       // x -- глубина трассировки, y -- число треугольников, z -- число узлов BVH, w -- число точечных источников
    int4   shadow;       // x -- число теневых лучей на источник света (>= 1)
    float4 sunSoft;      // x -- tan углового радиуса солнца (0 -- резкие тени)
} SceneParamsGPU;

// Готовый к растеризации треугольник (раскладка совпадает с GpuTriangle в gpu_types.h).
// У грани после обрезки может получиться 4 вершины, поэтому на грань отводится 2 слота.
// Пустой слот имеет bounds с minX > maxX -- тест по рамке отбросит его сам.
// Номер грани = номер слота / 2 = номер мирового треугольника.
typedef struct {
    float4 v0;      // xy -- экранные координаты, z -- 1/z камеры, w (только у v0) -- площадь
    float4 v1;
    float4 v2;
    float4 bounds;  // minX, minY, maxX, maxY в пикселях
} TriGPU;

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
 * Без обрезки вершина за камерой проецируется не туда, и грань пропадает или растягивается на весь кадр.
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
 * @param focal  1 / tan(fov / 2).
 * @param aspect Ширина / высота кадра.
 * @param width  Ширина кадра.
 * @param height Высота кадра.
 * @param[out] out Результат.
 * @return 0 для вырожденного треугольника (нулевая площадь), иначе 1.
 */
int makeTriangle(
    float3 c0, float3 c1, float3 c2,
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
    return 1;
}

/**
 * @brief Ядро подготовки граней: один поток -- одна грань.
 *
 * Переводит мировые вершины грани в систему камеры, отсекает тыльные грани и ближней плоскостью
 * и проецирует на экран. Каждой грани отведено 2 слота (обрезка дает до двух треугольников);
 * пустой слот имеет рамку с minX > maxX. Цвет здесь больше не считается: освещение зависит от
 * материала, теней и отражений, поэтому его вычисляет render_kernel в каждом пикселе.
 * Номер грани (= слот / 2) совпадает с номером мирового треугольника.
 * Вызывается каждый кадр, потому что проекция зависит от камеры.
 *
 * @param cameraIn   Камера.
 * @param worldTris  Треугольники в мировых координатах.
 * @param triCount   Число треугольников.
 * @param width      Ширина кадра.
 * @param height     Высота кадра.
 * @param[out] triangles Готовые экранные треугольники, 2 слота на грань.
 */
__kernel void setup_triangles(
    __global const CameraGPU* cameraIn,
    __global const WorldTriGPU* worldTris,
    int triCount,
    int width,
    int height,
    __global TriGPU* triangles
) {
    int f = get_global_id(0);
    if (f >= triCount) return;

    // Оба слота сначала помечаем пустыми.
    TriGPU empty;
    empty.v0 = empty.v1 = empty.v2 = (float4)(0.0f);
    empty.bounds = (float4)(1.0f, 1.0f, 0.0f, 0.0f);
    triangles[2 * f] = empty;
    triangles[2 * f + 1] = empty;

    CameraGPU cam = cameraIn[0];
    WorldTriGPU tri = worldTris[f];
    float3 c0 = worldToCamera(cam, tri.v0.xyz);
    float3 c1 = worldToCamera(cam, tri.v1.xyz);
    float3 c2 = worldToCamera(cam, tri.v2.xyz);

    // Камера в нуле смотрит в +Z. Лицевая грань смотрит на камеру, ее нормаль против c0.
    // Так отсекается внутренняя сторона, независимо от переворота Y на экране.
    float3 faceNormal = cross(c1 - c0, c2 - c0);
    if (dot(faceNormal, c0) >= 0.0f) return;

    float3 poly[4];
    int n = clipNear(c0, c1, c2, poly);
    if (n < 3) return;

    float focal = 1.0f / tan(cam.position.w * 0.5f);
    TriGPU out;
    if (makeTriangle(poly[0], poly[1], poly[2], focal, cam.aspect, width, height, &out)) {
        triangles[2 * f] = out;
    }
    if (n == 4 && makeTriangle(poly[0], poly[2], poly[3], focal, cam.aspect, width, height, &out)) {
        triangles[2 * f + 1] = out;
    }
}

// ---------------------------------------------------------------------------
// Пересечения лучей: треугольники, BVH, террейн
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
 * @param tMin Ближе этого параметра пересечения не засчитываются.
 * @param[out] hitT Параметр точки пересечения (t >= tMin).
 * @return 1, если пересечение есть.
 */
int rayTriangle(float3 o, float3 d, float3 a, float3 b, float3 c, float tMin, __private float* hitT) {
    float3 e1 = b - a;
    float3 e2 = c - a;
    float3 p = cross(d, e2);
    float det = dot(e1, p);
    if (fabs(det) < 1e-12f) return 0;
    float inv = 1.0f / det;
    float3 s = o - a;
    // Небольшой допуск по краям: у общего ребра двух соседних треугольников погрешность float
    // иначе оставляет щель, и луч просачивается между ними (на картинке -- одиночные пиксели неба).
    // Лишнее попадание у самого ребра безвредно: из нескольких попаданий берется ближайшее.
    const float edgeTolerance = 1e-4f;
    float u = dot(s, p) * inv;
    if (u < -edgeTolerance || u > 1.0f + edgeTolerance) return 0;
    float3 q = cross(s, e1);
    float v = dot(d, q) * inv;
    if (v < -edgeTolerance || u + v > 1.0f + edgeTolerance) return 0;
    float t = dot(e2, q) * inv;
    if (t < tMin) return 0;
    *hitT = t;
    return 1;
}

/**
 * @brief Ищет ближайшее пересечение луча с картой высот.
 *
 * Идем по клеткам сетки в порядке удаления от камеры (алгоритм DDA в плоскости XZ). Каждая клетка --
 * два треугольника с диагональю (0,0)-(1,1). Первая клетка, где нашлось пересечение, и содержит
 * ближайшую точку, поэтому дальше можно не идти. Направление d может быть любой длины:
 * параметр t отсчитывается в единицах этой длины.
 *
 * @param terrain Параметры террейна.
 * @param heights Карта высот.
 * @param o Начало луча.
 * @param d Направление луча.
 * @param tMin Ближе этого параметра пересечения не ищем (защита от попадания в свою же точку).
 * @param[out] hitT Параметр точки пересечения.
 * @param[out] hitNormal Нормаль поверхности, повернутая к камере.
 * @return 1, если луч попал в террейн.
 */
int traceTerrain(
    TerrainGPU terrain,
    __global const float* heights,
    float3 o,
    float3 d,
    float tMin,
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
    float tNear = tMin;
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
            if (rayTriangle(o, d, p00, p01, p11, tMin, &t)) {
                best = t;
                n = cross(p01 - p00, p11 - p00);
            }
            if (rayTriangle(o, d, p00, p11, p10, tMin, &t) && t < best) {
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

// ---------------------------------------------------------------------------
// Все, что нужно лучу для поиска пересечений, собрано в одну структуру
// ---------------------------------------------------------------------------

// Указатели на данные сцены и параметры: ядро собирает ее один раз и передает функциям по ссылке.
typedef struct {
    __global const WorldTriGPU* tris;      // мировые треугольники
    __global const BvhNodeGPU* nodes;      // дерево ускорения
    __global const int* order;             // порядок треугольников в листьях дерева
    __global const MaterialGPU* materials; // материал на объект
    __global const LightGPU* lights;       // точечные источники света
    __global const float* heights;         // карта высот террейна
    TerrainGPU terrain;
    SceneParamsGPU params;
    uint seed;                             // случайное сид: поворачивает узор теневых лучей
} SceneView;

// Результат поиска ближайшей поверхности вдоль луча.
typedef struct {
    int kind;       // 0 -- луч ушел в небо, 1 -- треугольник, 2 -- террейн, 3 -- ось Y
    float t;        // расстояние от начала луча до точки (в мировых единицах)
    float3 p;       // точка попадания
    float3 n;       // нормаль поверхности, развернутая ПРОТИВ луча
    int object;     // номер объекта (kind == 1)
    int inside;     // 1, если луч попал в тыльную сторону грани, то есть находился внутри тела
} HitInfo;

// Оптические свойства точки поверхности (все уже в линейном пространстве).
typedef struct {
    float3 albedo;
    float metallic;
    float roughness;
    float transparency;
    float ior;
    float3 emission;
} Surface;

// Луч в очереди трассировки.
typedef struct {
    float3 o;       // начало
    float3 d;       // направление (единичное)
    float3 w;       // вес: какая доля света этого луча попадет в пиксель (произведение коэффициентов пути)
    float spread;   // мировой размер пикселя в начале луча (нужен для сглаживания линий сетки)
    int depth;      // сколько раз луч уже отражался/преломлялся
    int lens;       // 1 -- луч идет от камеры прямо или сквозь прозрачное тело, и на него действует ослепление
} Ray;

// ---------------------------------------------------------------------------
// Поверхность террейна и небо
// ---------------------------------------------------------------------------

/**
 * @brief Оптические свойства точки террейна: шахматка, линии сетки и цветные оси X и Z.
 *
 * Сетка и шахматка входят в цвет поверхности (albedo) и освещаются как обычно, поэтому на них
 * ложатся тени. Оси -- разметка: они рисуются поверх готового освещения без изменений, чтобы
 * цвета оставались чистыми. Вдали линии сетки тоньше пикселя и мерцали бы, поэтому их
 * яркость плавно гасится. Красная ось X -- линия z = 0, синяя ось Z -- линия x = 0.
 *
 * @param terrain   Параметры террейна.
 * @param p         Точка на поверхности (мир).
 * @param footprint Размер пикселя в мире в этой точке.
 * @param[out] albedo       Линейный цвет поверхности с учетом шахматки и сетки.
 * @param[out] overlayColor Линейный цвет осей (имеет смысл там, где overlayMask > 0).
 * @param[out] overlayMask  Доля оси в пикселе: 0 -- ось не задевает, 1 -- пиксель целиком ось.
 */
void terrainSurface(
    TerrainGPU terrain, float3 p, float footprint,
    __private float3* albedo, __private float3* overlayColor, __private float* overlayMask
) {
    float tile = terrain.bounds.w;
    float gx = p.x / tile;
    float gz = p.z / tile;

    // Четность суммы индексов плитки дает шахматный узор.
    int parity = ((int)floor(gx) + (int)floor(gz)) & 1;
    float3 base = srgbToLinear(parity ? terrain.tileDark.xyz : terrain.tileLight.xyz);

    // Линии сетки лежат на границах плиток.
    float fx = gx - floor(gx);
    float fz = gz - floor(gz);
    float edgeDist = min(min(fx, 1.0f - fx), min(fz, 1.0f - fz)) * tile;
    float gridWidth = terrain.heightRange.z;
    float gridMask = lineCoverage(edgeDist, 0.5f * gridWidth, footprint) * clamp(gridWidth / footprint, 0.0f, 1.0f);
    *albedo = mix(base, srgbToLinear(terrain.gridColor.xyz), gridMask);

    // Минимальная ширина оси ограничена снизу размером пикселя, чтобы она не пропадала вдали.
    float axisHalf = max(0.07f, footprint);
    float xMask = lineCoverage(fabs(p.z), axisHalf, footprint);
    float zMask = lineCoverage(fabs(p.x), axisHalf, footprint);
    // Смешивание сначала красная, потом синяя поверх в виде одной маски и одного цвета.
    float mask = 1.0f - (1.0f - xMask) * (1.0f - zMask);
    float3 red = srgbToLinear((float3)(0.90f, 0.20f, 0.20f));
    float3 blue = srgbToLinear((float3)(0.25f, 0.45f, 0.95f));
    *overlayMask = mask;
    *overlayColor = mask > 1e-4f ? (red * (xMask * (1.0f - zMask)) + blue * zMask) / mask : (float3)(0.0f);
}

/**
 * @brief Цвет фона неба без солнца: вертикальный градиент от горизонта к зениту.
 * Им же размытое окружение подсвечивает шероховатые поверхности (диск солнца там не нужен: для
 * блика от солнца у материалов есть своя формула).
 * @param sv  Данные сцены (цвета неба).
 * @param dir Направление (единичное).
 * @return Линейный цвет.
 */
float3 skyGradient(__private const SceneView* sv, float3 dir) {
    float s = clamp(dir.y * 0.5f + 0.5f, 0.0f, 1.0f);
    return srgbToLinear(mix(sv->params.skyBottom.xyz, sv->params.skyTop.xyz, s));
}

/**
 * @brief Цвет неба в направлении dir: градиент и диск солнца с ореолом.
 *
 * Небо видно там, где луч ничего не встретил, и отражается в зеркальных поверхностях (поэтому
 * солнце отражается в зеркале и в стекле). Диск -- круг заданного углового радиуса вокруг
 * направления sunDisk с мягким краем, вокруг него слабое свечение (ореол). Яркость диска
 * выше 1 (HDR): при выводе она обрезается, и диск выходит белым, а ореол -- цветным.
 *
 * @param sv  Данные сцены (цвета неба, свет и положение диска).
 * @param dir Направление (единичное).
 * @return Линейный цвет.
 */
float3 skyColor(__private const SceneView* sv, float3 dir) {
    float3 color = skyGradient(sv, dir);
    float cosRadius = sv->params.sunDisk.w;
    if (cosRadius > 1.0f) return color;                        // солнца на небе нет

    float cosAngle = dot(dir, sv->params.sunDisk.xyz);
    float edge = 1.0f - cosRadius;                             // ширина диска в косинусах
    float disc = smoothstep(cosRadius - 0.15f * edge, cosRadius + 0.15f * edge, cosAngle);
    float halo = pow(max(cosAngle, 0.0f), 64.0f) * 0.25f;      // широкое мягкое свечение
    float3 sun = sv->params.lightColor.xyz * sv->params.misc.y;
    return color + sun * disc + sv->params.lightColor.xyz * halo;
}

// ---------------------------------------------------------------------------
// Поиск ближайшей поверхности для произвольного луча: BVH (треугольники) + карта высот
// ---------------------------------------------------------------------------

/**
 * @brief Обратная величина без деления на ноль: нули в направлении луча заменяются крошечным числом.
 * @param v Компонента направления.
 * @return 1 / v.
 */
float safeInverse(float v) {
    return 1.0f / (fabs(v) < 1e-9f ? copysign(1e-9f, v) : v);
}

/**
 * @brief Ищет ближайший треугольник вдоль луча, спускаясь по BVH.
 *
 * Для каждого узла проверяется пересечение луча с его коробкой (метод плит); если луч мимо,
 * весь узел с его треугольниками пропускается. Из двух потомков первым обходится левый.
 * Коробка с ближней границей дальше уже найденного попадания тоже пропускается.
 *
 * @param sv   Данные сцены.
 * @param o    Начало луча.
 * @param d    Направление луча (любой длины, t считается в его единицах).
 * @param tMin Ближе этого параметра попадания не засчитываются.
 * @param[out] hitT   Параметр ближайшего пересечения.
 * @param[out] hitTri Номер мирового треугольника.
 * @return 1, если что-то найдено.
 */
int traceBvh(
    __private const SceneView* sv, float3 o, float3 d, float tMin,
    __private float* hitT, __private int* hitTri
) {
    if (sv->params.counts.z <= 0) return 0;

    float3 invD = (float3)(safeInverse(d.x), safeInverse(d.y), safeInverse(d.z));
    int stack[BVH_STACK];
    int sp = 0;
    stack[sp++] = 0;

    float best = 1e30f;
    int bestTri = -1;
    while (sp > 0) {
        int nodeIndex = stack[--sp];
        BvhNodeGPU node = sv->nodes[nodeIndex];

        // Пересечение луча с коробкой узла.
        float3 t0 = (node.bmin.xyz - o) * invD;
        float3 t1 = (node.bmax.xyz - o) * invD;
        float3 tNearV = min(t0, t1);
        float3 tFarV = max(t0, t1);
        float tNear = max(max(tNearV.x, tNearV.y), max(tNearV.z, tMin));
        float tFar = min(min(tFarV.x, tFarV.y), min(tFarV.z, best));
        if (tNear > tFar) continue;

        if (node.link.y > 0) {
            // Лист: перебираем его треугольники.
            for (int k = 0; k < node.link.y; ++k) {
                int triIndex = sv->order[node.link.x + k];
                WorldTriGPU tri = sv->tris[triIndex];
                float t;
                if (rayTriangle(o, d, tri.v0.xyz, tri.v1.xyz, tri.v2.xyz, tMin, &t) && t < best) {
                    best = t;
                    bestTri = triIndex;
                }
            }
        } else if (sp < BVH_STACK - 1) {
            stack[sp++] = node.link.x;      // правый потомок -- после левого
            stack[sp++] = nodeIndex + 1;    // левый потомок лежит сразу за родителем
        }
    }

    if (bestTri < 0) return 0;
    *hitT = best;
    *hitTri = bestTri;
    return 1;
}

/**
 * @brief Высота поверхности террейна в точке (x, z) -- ровно та же, что видит трассировка и CPU.
 *
 * Клетка делится диагональю (0,0)-(1,1) на два треугольника, внутри каждого высота линейна.
 * Нужна, чтобы понять, не стартует ли луч под землей.
 *
 * @param terrain Параметры террейна.
 * @param heights Карта высот.
 * @param x Мировая координата X (внутри террейна).
 * @param z Мировая координата Z (внутри террейна).
 * @return Высота Y поверхности.
 */
float terrainHeightAt(TerrainGPU terrain, __global const float* heights, float x, float z) {
    const float cs = terrain.bounds.z;
    const int nx = terrain.cells.x;
    const int nz = terrain.cells.y;
    float gx = clamp((x - terrain.bounds.x) / cs, 0.0f, (float)nx - 1e-4f);
    float gz = clamp((z - terrain.bounds.y) / cs, 0.0f, (float)nz - 1e-4f);
    int ix = (int)gx;
    int iz = (int)gz;
    float u = gx - (float)ix;   // вдоль X внутри клетки
    float v = gz - (float)iz;   // вдоль Z внутри клетки
    const int stride = nx + 1;
    float h00 = heights[iz * stride + ix];
    float h10 = heights[iz * stride + ix + 1];
    float h01 = heights[(iz + 1) * stride + ix];
    float h11 = heights[(iz + 1) * stride + ix + 1];
    if (v >= u) return h00 + (v - u) * (h01 - h00) + u * (h11 - h00);
    return h00 + v * (h11 - h00) + (u - v) * (h10 - h00);
}

/**
 * @brief Находит ближайшую поверхность вдоль луча среди треугольников и террейна.
 *
 * Используется всеми вторичными лучами: теневыми, отраженными, преломленными. Ось Y и
 * экранная растеризация сюда не входят -- они нужны только первичному лучу.
 *
 * @param sv   Данные сцены.
 * @param o    Начало луча.
 * @param d    Направление луча (единичное).
 * @param tMin Минимальное расстояние до пересечения.
 * @return Описание попадания; kind == 0, если луч ушел в небо.
 */
HitInfo traceScene(__private const SceneView* sv, float3 o, float3 d, float tMin) {
    HitInfo hit;
    hit.kind = 0;
    hit.t = 1e30f;
    hit.p = o;
    hit.n = -d;
    hit.object = -1;
    hit.inside = 0;

    // Луч, стартовавший под землей (например, вышедший из стеклянного тела, частично зарытого в рельеф),
    // упирается в землю сразу: сквозь нее смотреть нельзя. Без этой проверки такой луч уходил бы в небо.
    if (sv->terrain.cells.z != 0) {
        float minX = sv->terrain.bounds.x;
        float minZ = sv->terrain.bounds.y;
        float cs = sv->terrain.bounds.z;
        if (o.x >= minX && o.x <= minX + cs * (float)sv->terrain.cells.x &&
            o.z >= minZ && o.z <= minZ + cs * (float)sv->terrain.cells.y) {
            float ground = terrainHeightAt(sv->terrain, sv->heights, o.x, o.z);
            if (o.y < ground) {
                hit.kind = 2;
                hit.t = tMin;
                hit.p = (float3)(o.x, ground, o.z);
                hit.n = (float3)(0.0f, 1.0f, 0.0f);
                return hit;
            }
        }
    }

    float t;
    int tri;
    if (traceBvh(sv, o, d, tMin, &t, &tri)) {
        WorldTriGPU w = sv->tris[tri];
        float3 n = normalize(cross(w.v1.xyz - w.v0.xyz, w.v2.xyz - w.v0.xyz));  // наружу тела
        hit.kind = 1;
        hit.t = t;
        hit.p = o + d * t;
        hit.object = w.info.x;
        hit.inside = dot(n, d) > 0.0f;      // нормаль смотрит по ходу луча -- мы внутри тела
        hit.n = hit.inside ? -n : n;        // нормаль всегда против луча
    }

    if (sv->terrain.cells.z != 0) {
        float tTerrain;
        float3 nTerrain;
        if (traceTerrain(sv->terrain, sv->heights, o, d, tMin, &tTerrain, &nTerrain) && tTerrain < hit.t) {
            hit.kind = 2;
            hit.t = tTerrain;
            hit.p = o + d * tTerrain;
            hit.n = nTerrain;
            hit.object = -1;
            hit.inside = 0;
        }
    }
    return hit;
}

// ---------------------------------------------------------------------------
// Тени
// ---------------------------------------------------------------------------

/**
 * @brief Какая доля света солнца доходит до точки: трассировка теневого луча.
 *
 * Из точки к солнцу пускается луч. Непрозрачная поверхность на пути -- полная тень. Прозрачная
 * (стекло) пропускает часть света, окрашивая его цветом материала: луч продолжается дальше
 * от точки пересечения, а коэффициенты пропускания перемножаются. Так тень от стекла получается
 * светлой и цветной. После SHADOW_STEPS пересечений луч считается заблокированным.
 *
 * @param sv   Данные сцены.
 * @param p    Освещаемая точка.
 * @param n    Нормаль (в сторону наблюдателя и света).
 * @param bias Смещение начала луча вдоль нормали; без него поверхность затеняла бы сама себя.
 * @return RGB-множитель света: (1,1,1) -- без тени, (0,0,0) -- полная тень.
 */
float3 shadowRay(__private const SceneView* sv, float3 p, float3 n, float bias, float3 toLight) {
    float3 origin = p + n * bias;
    float3 visibility = (float3)(1.0f);

    for (int step = 0; step < SHADOW_STEPS; ++step) {
        HitInfo hit = traceScene(sv, origin, toLight, 1e-4f);
        if (hit.kind == 0) return visibility;          // дошли до солнца
        if (hit.kind == 2) return (float3)(0.0f);       // земля непрозрачна

        MaterialGPU m = sv->materials[hit.object];
        float pass = (1.0f - m.params.x) * m.params.z;  // металл свет не пропускает
        if (pass < 0.01f) return (float3)(0.0f);
        visibility *= pass * srgbToLinear(m.color.xyz);
        // Продолжаем луч за пересеченной поверхностью.
        origin = hit.p + toLight * bias;
    }
    return (float3)(0.0f);
}

/**
 * @brief Какая доля света ТОЧЕЧНОГО источника доходит до точки.
 *
 * Как shadowVisibility, но луч идет к конкретной точке и заканчивается на ней: поверхность
 * за светильником тень не отбрасывает. Собственная сфера светильника (owner) пропускается
 * без ослабления -- иначе светильник затенял бы сам себя. Остальные прозрачные поверхности
 * пропускают свет с оттенком, непрозрачные и земля дают тень.
 *
 * @param sv       Данные сцены.
 * @param p        Освещаемая точка.
 * @param n        Нормаль.
 * @param bias     Смещение начала луча вдоль нормали.
 * @param lightPos Положение светильника.
 * @param owner    Номер объекта-светильника.
 * @return RGB-множитель света: (1,1,1) -- без тени, (0,0,0) -- полная тень.
 */
float3 pointShadowRay(
    __private const SceneView* sv, float3 p, float3 n, float bias, float3 lightPos, int owner
) {
    float3 origin = p + n * bias;
    float3 visibility = (float3)(1.0f);

    for (int step = 0; step < SHADOW_STEPS; ++step) {
        float3 toLight = lightPos - origin;
        float dist = length(toLight);
        float3 dir = toLight / max(dist, 1e-6f);

        HitInfo hit = traceScene(sv, origin, dir, 1e-4f);
        if (hit.kind == 0 || hit.t >= dist) return visibility;   // дошли до светильника
        if (hit.kind == 2) return (float3)(0.0f);                // земля непрозрачна

        if (hit.object != owner) {
            MaterialGPU m = sv->materials[hit.object];
            float pass = (1.0f - m.params.x) * m.params.z;       // металл свет не пропускает
            if (pass < 0.01f) return (float3)(0.0f);
            visibility *= pass * srgbToLinear(m.color.xyz);
        }
        origin = hit.p + dir * bias;                             // идем дальше за пересеченной поверхностью
    }
    return (float3)(0.0f);
}

// ---------------------------------------------------------------------------
// Мягкие тени: много теневых лучей к разным точкам источника, результат усредняется
// ---------------------------------------------------------------------------

/** @brief Целочисленный хэш: из него получаем случайный для пикселя поворот узора лучей. */
uint hashUint(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

/** @brief Наибольший общий делитель. */
int gcdInt(int a, int b) {
    while (b != 0) {
        int t = a % b;
        a = b;
        b = t;
    }
    return a;
}

/**
 * @brief Точка i из n на единичном диске: спираль Фогеля с поворотом.
 *
 * Радиус sqrt((i+0.5)/n), угол i * золотой угол -- диск покрывается равномерно. Весь узор
 * поворачивается на случайный для пикселя угол: соседние пиксели получают разные узоры, и вместо
 * видимых ступенек (полос из n резких теней) край полутени превращается в мелкий шум,
 * который при усреднении глазом выглядит гладким градиентом.
 *
 * @param i        Номер точки (0..n-1).
 * @param n        Число точек.
 * @param rotation Поворот узора, радианы.
 * @return Точка в диске радиуса 1.
 */
float2 diskSample(int i, int n, float rotation) {
    const float goldenAngle = 2.39996323f;
    float r = sqrt(((float)i + 0.5f) / (float)n);
    float a = (float)i * goldenAngle + rotation;
    return (float2)(r * cos(a), r * sin(a));
}

/** @brief Два вектора, перпендикулярных единичному w (вместе с ним -- ортонормированный базис). */
void orthoBasis(float3 w, __private float3* u, __private float3* v) {
    float3 helper = fabs(w.x) < 0.9f ? (float3)(1.0f, 0.0f, 0.0f) : (float3)(0.0f, 1.0f, 0.0f);
    *u = normalize(cross(helper, w));
    *v = cross(w, *u);
}

/**
 * @brief Шаг перестановки лучей: j-й по порядку луч берет точку (j * stride) % n диска.
 * Так даже первые несколько лучей разбросаны по всему диску, а не лежат кучкой у его центра.
 * @param n Число лучей.
 * @return Число, взаимно простое с n.
 */
int sampleStride(int n) {
    int stride = max((int)((float)n * 0.6180339f), 1);
    while (gcdInt(stride, n) != 1) ++stride;
    return stride;
}

/** @brief Сколько первых лучей проверяются для раннего выхода (если все одинаковы -- остальные не нужны). */
#define SHADOW_PROBE 4

/**
 * @brief Доля света солнца, доходящая до точки, с мягкими краями тени.
 *
 * Солнце -- не точка, а диск с угловым радиусом. Из точки пускается N теневых лучей (shadow_samples)
 * к разным точкам этого диска, результаты усредняются. Диск виден целиком -- свет полный, не виден
 * совсем -- тень, виден частично -- полутень: её яркость плавно меняется от 0 до 1, поэтому граница
 * тени сглаживается. Усредняется RGB-множитель, а не "да/нет", поэтому цветные тени от стекла
 * тоже смягчаются.
 *
 * Ранний выход: если первые SHADOW_PROBE лучей дали одинаковый результат (точка далеко от границы
 * тени), остальные пропускаются -- полутень есть только у границы, так что почти весь кадр
 * обходится несколькими лучами вместо N.
 *
 * @param sv   Данные сцены.
 * @param p    Освещаемая точка.
 * @param n    Нормаль (в сторону наблюдателя и света).
 * @param bias Смещение начала луча вдоль нормали.
 * @return RGB-множитель света: (1,1,1) -- без тени, (0,0,0) -- полная тень.
 */
float3 shadowVisibility(__private const SceneView* sv, float3 p, float3 n, float bias) {
    if (sv->params.lightDir.w < 0.5f) return (float3)(1.0f);   // тени выключены в сцене

    float3 center = sv->params.lightDir.xyz;
    int count = sv->params.shadow.x;
    float tanRadius = sv->params.sunSoft.x;
    if (count <= 1 || tanRadius <= 0.0f)
        return shadowRay(sv, p, n, bias, center);               // один луч -- жесткая тень

    float3 u, v;
    orthoBasis(center, &u, &v);
    float rotation = 6.2831853f * (float)(sv->seed & 0xFFFFu) / 65536.0f;
    int stride = sampleStride(count);

    float3 sum = (float3)(0.0f);
    float3 first = (float3)(0.0f);
    bool uniform = true;
    int probe = min(SHADOW_PROBE, count);
    for (int j = 0; j < count; ++j) {
        float2 s = diskSample((j * stride) % count, count, rotation);
        float3 dir = normalize(center + (u * s.x + v * s.y) * tanRadius);
        float3 vis = shadowRay(sv, p, n, bias, dir);
        sum += vis;
        if (j == 0) first = vis;
        else if (j < probe) uniform = uniform && (fast_length(vis - first) < 1e-3f);
        if (j == probe - 1 && uniform) return first;            // край тени далеко -- хватит нескольких лучей
    }
    return sum / (float)count;
}

/**
 * @brief Доля света ТОЧЕЧНОГО источника, доходящая до точки, с мягкими краями тени.
 *
 * Светильник -- шар радиуса light.position.w.
 * Теневые лучи идут к точкам диска этого радиуса, перпендикулярного направлению на светильник , и усредняются.
 * Чем ближе предмет к освещаемой точке по сравнению со светильником, тем уже полутень.
 * Ранний выход -- как у shadowVisibility.
 *
 * @param sv       Данные сцены.
 * @param p        Освещаемая точка.
 * @param n        Нормаль.
 * @param bias     Смещение начала луча вдоль нормали.
 * @param lightPos Центр светильника.
 * @param radius   Радиус светящейся области.
 * @param owner    Номер объекта-светильника.
 * @return RGB-множитель света: (1,1,1) -- без тени, (0,0,0) -- полная тень.
 */
float3 pointShadowVisibility(
    __private const SceneView* sv, float3 p, float3 n, float bias, float3 lightPos, float radius, int owner
) {
    if (sv->params.lightDir.w < 0.5f) return (float3)(1.0f);   // тени выключены в сцене

    int count = sv->params.shadow.x;
    if (count <= 1 || radius <= 0.0f)
        return pointShadowRay(sv, p, n, bias, lightPos, owner);

    float3 toLight = lightPos - p;
    float3 w = toLight * rsqrt(max(dot(toLight, toLight), 1e-8f));
    float3 u, v;
    orthoBasis(w, &u, &v);
    float rotation = 6.2831853f * (float)((sv->seed >> 8) & 0xFFFFu) / 65536.0f;
    int stride = sampleStride(count);

    float3 sum = (float3)(0.0f);
    float3 first = (float3)(0.0f);
    bool uniform = true;
    int probe = min(SHADOW_PROBE, count);
    for (int j = 0; j < count; ++j) {
        float2 s = diskSample((j * stride) % count, count, rotation);
        float3 target = lightPos + (u * s.x + v * s.y) * radius;
        float3 vis = pointShadowRay(sv, p, n, bias, target, owner);
        sum += vis;
        if (j == 0) first = vis;
        else if (j < probe) uniform = uniform && (fast_length(vis - first) < 1e-3f);
        if (j == probe - 1 && uniform) return first;
    }
    return sum / (float)count;
}

// ---------------------------------------------------------------------------
// Освещение по материалу
// ---------------------------------------------------------------------------

/**
 * @brief Пятая степень (приближение Шлика для Френеля без вызова pow).
 * @param x Число 0..1.
 * @return x^5.
 */
float pow5(float x) {
    float x2 = x * x;
    return x2 * x2 * x;
}

/**
 * @brief Френель по Шлику: доля света, которая отражается зеркально.
 *
 * При взгляде в лоб отражается F0, на скользящих углах -- почти все. Для шероховатых
 * поверхностей верхний предел снижается (1 - roughness): матовый камень не превращается в
 * зеркало на горизонте. Это приближение Fdez-Agüera, оно дешево и убирает лишний блеск.
 *
 * @param f0        Отражательность при взгляде в лоб (rgb).
 * @param cosTheta  Косинус угла между нормалью и направлением взгляда.
 * @param roughness Шероховатость 0..1.
 * @return Доля отраженного света (rgb).
 */
float3 fresnelRough(float3 f0, float cosTheta, float roughness) {
    float3 upper = max((float3)(1.0f - roughness), f0);
    return f0 + (upper - f0) * pow5(1.0f - clamp(cosTheta, 0.0f, 1.0f));
}

/**
 * @brief Преломляет луч по закону Снеллиуса.
 * @param d   Направление падающего луча (единичное).
 * @param n   Нормаль, развернутая против луча.
 * @param eta Отношение показателей преломления n1 / n2 (из какой среды / в какую).
 * @param[out] result Направление преломленного луча (единичное).
 * @return 0 при полном внутреннем отражении (преломленного луча нет), иначе 1.
 */
int refractRay(float3 d, float3 n, float eta, __private float3* result) {
    float cosI = -dot(n, d);
    float k = 1.0f - eta * eta * (1.0f - cosI * cosI);
    if (k < 0.0f) return 0;
    *result = normalize(eta * d + (eta * cosI - sqrt(k)) * n);
    return 1;
}

/**
 * @brief Распределение микрограней GGX (D): какая доля микрограней смотрит в половинный вектор.
 *
 * Общая формула для блика на поверхности (lightResponse) и для блума при прямом взгляде (lightGlare).
 * Вместо косинуса используется пара nh2 = cos^2 и sin2 = sin^2 угла между нормалью и половинным вектором:
 * при малых углах разность 1 - cos^2 в float теряет точность, а sin2 передается напрямую.
 *
 * @param a2   alpha^2 (alpha = roughness^2, не меньше 0.01).
 * @param nh2  Квадрат косинуса угла.
 * @param sin2 Квадрат синуса угла (равен 1 - nh2).
 * @return D.
 */
float ggxD(float a2, float nh2, float sin2) {
    float denom = a2 * nh2 + sin2;      // то же, что nh2 * (a2 - 1) + 1
    return a2 / (PI_F * denom * denom);
}

/**
 * @brief Реакция поверхности на ОДИН источник света: рассеянная часть Ламберта и блик.
 *
 * Рассеянная (диффузная) часть -- модель Ламберта: albedo * cos(угла к свету). Блик --
 * микрограневая модель Кука -- Торренса: распределение GGX, геометрическое затенение Смита
 * (Шлик-GGX) и Френель. Тень сюда уже входит в radiance (ее считает вызывающий код).
 *
 * @param s             Свойства поверхности.
 * @param f0            Отражательность в лоб.
 * @param diffuseWeight Доля света, уходящая в рассеянную часть (с учетом металла, прозрачности и Френеля).
 * @param n             Нормаль (против луча).
 * @param v             Единичный вектор от точки к наблюдателю.
 * @param l             Единичный вектор от точки к источнику.
 * @param radiance      Сила света, дошедшего до точки (цвет * яркость * затухание * тень).
 * @return Линейная яркость, исходящая от точки к наблюдателю за счет этого источника.
 */
float3 lightResponse(
    Surface s, float3 f0, float3 diffuseWeight, float3 n, float3 v, float3 l, float3 radiance
) {
    float nl = dot(n, l);
    if (nl <= 0.0f) return (float3)(0.0f);   // точка отвернулась от источника

    float3 color = s.albedo * diffuseWeight * radiance * nl;

    float3 h = normalize(l + v);
    float nh = max(dot(n, h), 0.0f);
    float nv = max(dot(n, v), 1e-3f);
    float a = max(s.roughness * s.roughness, 0.01f);   // альфа GGX
    float a2 = a * a;
    float d = ggxD(a2, nh * nh, 1.0f - nh * nh);       // D: сколько микрограней смотрят в половинный вектор
    float k = 0.5f * a;
    float g = (nl / (nl * (1.0f - k) + k)) * (nv / (nv * (1.0f - k) + k));   // G: взаимное затенение микрограней
    float3 f = f0 + ((float3)(1.0f) - f0) * pow5(1.0f - max(dot(h, v), 0.0f));
    color += radiance * f * (PI_F * d * g / (4.0f * nv));
    return color;
}

/**
 * @brief Собственный вклад поверхности: свечение, рассеянный свет и ВСЕ источники света с тенями.
 *
 * Источников два рода: солнце (направленный свет, одно на сцену) и точечные светильники
 * (объекты сцены; свет убывает как 1/расстояние^2). Для каждого, до которого точка обращена,
 * пускается теневой луч, затем считается реакция поверхности (lightResponse). Зеркальное
 * отражение окружающего мира и преломление сюда не входят: ими занимается цикл трассировки.
 * Доля света, ушедшая в зеркальное отражение, вычитается из рассеянной части (закон
 * сохранения энергии), у металла и у прозрачных материалов рассеянная часть уменьшается.
 *
 * @param sv        Данные сцены.
 * @param s         Свойства поверхности.
 * @param f0        Отражательность в лоб.
 * @param fView     Френель при взгляде под текущим углом (доля, уходящая в отражение).
 * @param p         Точка.
 * @param n         Нормаль (против луча).
 * @param v         Единичный вектор от точки к наблюдателю.
 * @param bias      Смещение начала теневого луча.
 * @return Линейная яркость, исходящая из точки к наблюдателю.
 */
float3 shadeLocal(
    __private const SceneView* sv, Surface s, float3 f0, float3 fView,
    float3 p, float3 n, float3 v, float bias
) {
    float transmit = s.transparency * (1.0f - s.metallic);
    float3 diffuseWeight = (1.0f - s.metallic) * (1.0f - transmit) * ((float3)(1.0f) - fView);

    float3 color = s.emission + s.albedo * diffuseWeight * sv->params.misc.x;

    // Солнце.
    float3 l = sv->params.lightDir.xyz;
    if (dot(n, l) > 0.0f) {
        float3 visibility = shadowVisibility(sv, p, n, bias);
        if (max(max(visibility.x, visibility.y), visibility.z) > 0.0f)
            color += lightResponse(s, f0, diffuseWeight, n, v, l, sv->params.lightColor.xyz * visibility);
    }

    // Точечные светильники.
    for (int i = 0; i < sv->params.counts.w; ++i) {
        LightGPU light = sv->lights[i];
        float3 toLight = light.position.xyz - p;
        float dist2 = max(dot(toLight, toLight), 0.1f);   // нижняя граница: у самого светильника свет не должен уходить в бесконечность
        float3 dir = toLight * rsqrt(dist2);
        if (dot(n, dir) <= 0.0f) continue;                // отвернулись -- тень не нужна

        float3 visibility = pointShadowVisibility(sv, p, n, bias, light.position.xyz, light.position.w, light.info.x);
        if (max(max(visibility.x, visibility.y), visibility.z) <= 0.0f) continue;
        float3 radiance = light.color.xyz * visibility / dist2;
        color += lightResponse(s, f0, diffuseWeight, n, v, dir, radiance);
    }
    return color;
}

/**
 * @brief Собирает оптические свойства точки по результату поиска пересечения.
 * @param sv        Данные сцены.
 * @param hit       Попадание.
 * @param footprint Размер пикселя в мире в этой точке (для сетки террейна).
 * @param[out] overlayColor Цвет разметки поверх освещения (оси террейна).
 * @param[out] overlayMask  Доля разметки в пикселе (0 -- нет).
 * @return Свойства поверхности.
 */
Surface makeSurface(
    __private const SceneView* sv, HitInfo hit, float footprint,
    __private float3* overlayColor, __private float* overlayMask
) {
    Surface s;
    s.albedo = (float3)(0.0f);
    s.metallic = 0.0f;
    s.roughness = 1.0f;
    s.transparency = 0.0f;
    s.ior = 1.5f;
    s.emission = (float3)(0.0f);
    *overlayColor = (float3)(0.0f);
    *overlayMask = 0.0f;

    if (hit.kind == 1) {
        MaterialGPU m = sv->materials[hit.object];
        s.albedo = srgbToLinear(m.color.xyz);
        s.metallic = m.params.x;
        s.roughness = m.params.y;
        s.transparency = m.params.z;
        s.ior = m.params.w;
        s.emission = m.emission.xyz;
    } else if (hit.kind == 2) {
        terrainSurface(sv->terrain, hit.p, footprint, &s.albedo, overlayColor, overlayMask);
        s.metallic = sv->terrain.material.x;
        s.roughness = sv->terrain.material.y;
        s.ior = sv->terrain.material.z;
    } else {
        // Ось Y: чистый цвет без освещения.
        s.emission = srgbToLinear((float3)(0.25f, 0.85f, 0.30f));
        s.ior = 1.0f;
    }
    return s;
}

/**
 * @brief Профиль блума (GGX, как у зеркала, но для камеры).
 *
 * Камера смотрит на свет под углом phi.
 * Используется половинный угол phi / 2, то есть источник виден так, будто между ним и глазом стоит
 * зеркальная поверхность с шероховатостью glare_roughness.
 *
 * @param cosPhi  Косинус угла между лучом и направлением на источник (> 0).
 * @param sin2Phi Квадрат синуса этого угла (передается отдельно ради точности при малых углах).
 * @param a2      alpha^2 (из настройки glare_roughness).
 * @return Значение D половинного угла, то есть форма блика.
 */
float glareLobe(float cosPhi, float sin2Phi, float a2) {
    float sin2Half = sin2Phi / (2.0f * (1.0f + cosPhi));   // sin^2(phi/2) = (1 - cos phi) / 2
    return ggxD(a2, 1.0f - sin2Half, sin2Half);
}

/**
 * @brief Блум вокруг источников света, на которые смотрит камера.
 *
 * Считается ТЕМ ЖЕ способом, что блик источника на зеркальной поверхности (lightResponse).
 * Настройки сцены: glare (множитель, 0 -- выключить) и glare_roughness (ширина пика).
 *
 * @param sv  Данные сцены.
 * @param o   Начало луча.
 * @param d   Направление луча (единичное).
 * @param hit Что луч встретил первым (kind == 0 -- ничего, небо).
 * @return Добавка к яркости луча (линейная, может быть много больше 1).
 */
float3 lightGlare(__private const SceneView* sv, float3 o, float3 d, HitInfo hit) {
    const float strength = sv->params.misc.z;
    if (strength <= 0.0f) return (float3)(0.0f);
    const float a2 = sv->params.misc.w;
    float3 sum = (float3)(0.0f);

    // Солнце: бесконечно далекий источник, закрыт любой поверхностью.
    if (hit.kind == 0 && sv->params.sunDisk.w <= 1.0f) {
        float3 toSun = sv->params.sunDisk.xyz;
        float cosPhi = dot(d, toSun);
        if (cosPhi > 0.0f) {
            float3 c = cross(d, toSun);
            sum += sv->params.lightColor.xyz * (strength * 0.25f * PI_F * glareLobe(cosPhi, dot(c, c), a2));
        }
    }

    // Светильники: точечные источники сцены.
    for (int i = 0; i < sv->params.counts.w; ++i) {
        LightGPU light = sv->lights[i];
        float3 toLight = light.position.xyz - o;
        float dist2 = max(dot(toLight, toLight), 0.1f);
        float along = dot(toLight, d);                           // расстояние вдоль луча до ближайшей к свету точки
        if (along < 0.3f) continue;                              // светильник позади или вплотную к камере

        bool ownHit = (hit.kind == 1 && hit.object == light.info.x);
        if (hit.kind != 0 && hit.t < along && !ownHit) continue;   // что-то загораживает светильник

        float cosPhi = along * rsqrt(dist2);
        float3 offset = toLight - d * along;
        float sin2Phi = dot(offset, offset) / dist2;
        float3 radiance = light.color.xyz / dist2;               // как в shadeLocal
        sum += radiance * (strength * 0.25f * PI_F * glareLobe(cosPhi, sin2Phi, a2));
    }
    return sum;
}

// ---------------------------------------------------------------------------
// Трассировка по Уиттеду
// ---------------------------------------------------------------------------

/**
 * @brief Считает цвет пикселя: освещение в первой точке и все вторичные лучи.
 *
 * Классическая трассировка Уиттеда. В найденной точке считается собственный вклад
 * (shadeLocal -- со свечением, светом, тенью и бликом), а затем рождаются до двух новых лучей:
 *   - ОТРАЖЕННЫЙ -- зеркально от поверхности; его вес -- коэффициент Френеля;
 *   - ПРЕЛОМЛЕННЫЙ -- в глубь прозрачного тела по закону Снеллиуса; вес -- оставшаяся
 *     после Френеля доля, умноженная на прозрачность и цвет материала.
 * Каждый новый луч идет в очередь и обрабатывается так же. Рекурсии в OpenCL C нет, поэтому
 * очередь (стек) лучей -- явная; ее глубина ограничена настройкой max_depth. Лучи, чей вклад
 * в пиксель меньше 1%, не запускаются. Если лимит глубины исчерпан, вместо луча берется цвет неба.
 *
 * Шероховатость размывает отражение: гладкая поверхность отражает луч точно, шероховатая
 * вместо луча берет цвет неба в направлении отражения (размытое окружение), а между ними --
 * смесь (см. smoothstep ниже). Размывать отраженные предметы честно пришлось бы многими лучами
 * на пиксель -- для учебного рендера это лишнее.
 *
 * @param sv         Данные сцены.
 * @param first      Уже найденная первая поверхность (ее нашла растеризация плитки и трассировка террейна).
 * @param dir        Направление первичного луча (единичное).
 * @param spreadRate Рост мирового размера пикселя на единицу длины луча (2 * tan(fov/2) / высота).
 * @return Линейный цвет пикселя (до гамма-кодирования).
 */
float3 traceRadiance(__private const SceneView* sv, HitInfo first, float3 dir, float spreadRate) {
    const int maxDepth = sv->params.counts.x;

    Ray stack[RAY_STACK];
    int sp = 0;

    Ray cur;
    cur.o = first.p - dir * first.t;
    cur.d = dir;
    cur.w = (float3)(1.0f);
    cur.spread = 0.0f;
    cur.depth = 0;
    cur.lens = 1;
    HitInfo hit = first;
    bool haveHit = true;

    float3 radiance = (float3)(0.0f);

    for (int iteration = 0; iteration < 128; ++iteration) {
        if (!haveHit) hit = traceScene(sv, cur.o, cur.d, 1e-4f);

        // Блум
        if (cur.lens != 0)
            radiance += cur.w * lightGlare(sv, cur.o, cur.d, hit);

        if (hit.kind == 0) {
            radiance += cur.w * skyColor(sv, cur.d);
        } else {
            float footprint = max(cur.spread + spreadRate * hit.t, 1e-4f);
            float bias = 1e-3f + 2e-4f * hit.t;
            float3 v = -cur.d;

            float3 overlayColor;
            float overlayMask;
            Surface s = makeSurface(sv, hit, footprint, &overlayColor, &overlayMask);

            float metallic = s.metallic;
            float transmit = s.transparency * (1.0f - metallic);

            // Отражательность в лоб: у диэлектрика определяется показателем преломления, у металла -- цветом.
            float f0Scalar = (s.ior - 1.0f) / (s.ior + 1.0f);
            f0Scalar *= f0Scalar;
            float3 f0 = mix((float3)(f0Scalar), s.albedo, metallic);

            // Преломление: рассчитываем заранее -- угол преломления нужен и для Френеля при выходе из тела.
            float3 refracted = cur.d;
            bool canRefract = false;
            float cosForFresnel = clamp(dot(hit.n, v), 0.0f, 1.0f);
            bool totalInternal = false;
            if (transmit > 0.001f) {
                float eta = hit.inside ? s.ior : 1.0f / s.ior;   // из какой среды в какую
                canRefract = refractRay(cur.d, hit.n, eta, &refracted) != 0;
                totalInternal = !canRefract;
                if (hit.inside && canRefract) cosForFresnel = clamp(dot(refracted, -hit.n), 0.0f, 1.0f);
            }
            float3 fView = fresnelRough(f0, cosForFresnel, s.roughness);
            if (totalInternal) fView = (float3)(1.0f);          // полное внутреннее отражение

            // Собственный вклад точки; оси террейна рисуются поверх, без освещения.
            float3 own = shadeLocal(sv, s, f0, fView, hit.p, hit.n, v, bias);
            own = mix(own, overlayColor, overlayMask);
            radiance += cur.w * own;

            // Веса вторичных лучей. Разметка (оси) их гасит: оси не отражаются и не просвечивают.
            float keep = 1.0f - overlayMask;
            float rough = smoothstep(0.05f, 0.65f, s.roughness);
            float3 reflectDir = normalize(cur.d - 2.0f * dot(cur.d, hit.n) * hit.n);
            float3 weightReflect = fView * (1.0f - rough) * keep;           // точное отражение лучом
            float3 weightEnv = fView * rough * keep;                        // размытое: берем цвет неба
            float3 weightRefract = canRefract
                ? (((float3)(1.0f) - fView) * (1.0f - metallic) * s.transparency * s.albedo * keep)
                : (float3)(0.0f);

            radiance += cur.w * weightEnv * skyGradient(sv, reflectDir);

            bool deeper = cur.depth < maxDepth;
            float3 reflectW = cur.w * weightReflect;
            float3 refractW = cur.w * weightRefract;
            bool wantReflect = max(max(reflectW.x, reflectW.y), reflectW.z) > 0.01f;
            bool wantRefract = max(max(refractW.x, refractW.y), refractW.z) > 0.01f;

            if (deeper && sp < RAY_STACK - 1) {
                if (wantReflect) {
                    Ray r;
                    r.o = hit.p + hit.n * bias;
                    r.d = reflectDir;
                    r.w = reflectW;
                    r.spread = footprint;
                    r.depth = cur.depth + 1;
                    r.lens = 0;                      // в отражении блик уже посчитан на зеркале (shadeLocal)
                    stack[sp++] = r;
                }
                if (wantRefract) {
                    Ray r;
                    r.o = hit.p - hit.n * bias;      // луч уходит внутрь тела (или наружу, если мы внутри)
                    r.d = refracted;
                    r.w = refractW;
                    r.spread = footprint;
                    r.depth = cur.depth + 1;
                    r.lens = cur.lens;               // сквозь стекло камера по-прежнему "ослеплена"
                    stack[sp++] = r;
                }
            } else if (!deeper) {
                // Лимит глубины: вместо луча -- цвет неба, чтобы картинка не темнела резко.
                radiance += reflectW * skyColor(sv, reflectDir);
                radiance += refractW * skyColor(sv, refracted);
            }
        }

        if (sp == 0) break;
        cur = stack[--sp];
        haveHit = false;
    }
    return radiance;
}

/**
 * @brief Ядро отрисовки: один поток -- один пиксель, потоки сгруппированы в плитки экрана.
 *
 * Работа ядра в три этапа:
 *  1. ПЕРВИЧНАЯ ВИДИМОСТЬ -- какая поверхность видна в пикселе. Сначала трассируется террейн
 *     и ось Y, затем перебираются экранные треугольники (см. Плиточная отрисовка). Побеждает
 *     ближайшая поверхность.
 *  2. ОСВЕЩЕНИЕ найденной точки по ее материалу, с тенью от солнца (traceRadiance → shadeLocal).
 *  3. ВТОРИЧНЫЕ ЛУЧИ -- отражение и преломление; считаются там же, в traceRadiance.
 * Результат в sRGB пишется в изображение (-DOUTPUT_IMAGE) или в буфер uchar4.
 *
 * Плиточная отрисовка. Вместо того чтобы каждый пиксель проверял ВСЕ треугольники сцены, экран
 * режется на плитки, и плитка (рабочая группа) сначала сообща выясняет, какие треугольники вообще
 * заходят на ее участок экрана. Дальше ее пиксели перебирают только этот короткий список.
 * Работа идет порциями по GROUP_SIZE треугольников:
 *  1. каждый поток группы берет ОДИН треугольник порции и проверяет его рамку на пересечение
 *     с плиткой; подходящие дописывает в общий (локальный) список;
 *  2. барьер -- список готов;
 *  3. все пиксели плитки рисуют треугольники из списка;
 *  4. барьер -- можно собирать следующую порцию.
 * Порядок в списке не фиксирован (потоки пишут как успеют), поэтому при одинаковой глубине
 * побеждает треугольник с меньшим номером: картинка не зависит от порядка потоков.
 * Плитки помогают только первичным лучам: вторичные летят куда угодно и ищут пересечения в BVH.
 *
 * @param output        Выход: текстура окна или буфер пикселей.
 * @param width         Ширина кадра.
 * @param height        Высота кадра.
 * @param cameraIn      Камера.
 * @param triangles     Экранные треугольники из setup_triangles.
 * @param triangleCount Число слотов экранных треугольников (2 на грань).
 * @param terrainIn     Параметры террейна.
 * @param heights       Карта высот.
 * @param worldTris     Треугольники в мировых координатах (для освещения и вторичных лучей).
 * @param bvhNodes      Узлы BVH.
 * @param bvhOrder      Порядок треугольников в листьях BVH.
 * @param materials     Материал на каждый объект.
 * @param paramsIn      Свет, небо, настройки трассировки.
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
    __global const float* heights,
    __global const WorldTriGPU* worldTris,
    __global const BvhNodeGPU* bvhNodes,
    __global const int* bvhOrder,
    __global const MaterialGPU* materials,
    __global const SceneParamsGPU* paramsIn,
    __global const LightGPU* lights
) {
    // Список треугольников текущей порции, пересекающих плитку, и его длина.
    __local int tileList[GROUP_SIZE];
    __local int tileCount;

    int x = get_global_id(0);
    int y = get_global_id(1);
    int lid = (int)get_local_id(1) * TILE_W + (int)get_local_id(0);

    // Потоки за краем кадра НЕ выходят досрочно: им нужно участвовать в барьерах.
    bool inside = (x < width) && (y < height);

    // Границы плитки на экране.
    float tileX0 = (float)(get_group_id(0) * TILE_W);
    float tileY0 = (float)(get_group_id(1) * TILE_H);
    float tileX1 = tileX0 + (float)TILE_W;
    float tileY1 = tileY0 + (float)TILE_H;

    float2 pixel = (float2)((float)x + 0.5f, (float)y + 0.5f);
    CameraGPU cam = cameraIn[0];

    // Все, что нужно лучам, собираем в одну структуру.
    SceneView sv;
    sv.tris = worldTris;
    sv.nodes = bvhNodes;
    sv.order = bvhOrder;
    sv.materials = materials;
    sv.lights = lights;
    sv.heights = heights;
    sv.terrain = terrainIn[0];
    sv.params = paramsIn[0];
    sv.seed = hashUint((uint)x * 1973u + (uint)y * 9277u + 26699u);

    // Луч через пиксель -- обратная операция к projectPoint. Z-компонента в системе камеры
    // равна 1, так что параметр луча t равен глубине и сравним с глубиной треугольников.
    float tanHalf = tan(cam.position.w * 0.5f);
    float ndcX = (pixel.x / (float)width) * 2.0f - 1.0f;
    float ndcY = 1.0f - (pixel.y / (float)height) * 2.0f;
    float3 rayDir = cam.right.xyz * (ndcX * cam.aspect * tanHalf)
                  + cam.up.xyz * (ndcY * tanHalf)
                  + cam.forward.xyz;
    float3 rayOrigin = cam.position.xyz;
    float rayLength = length(rayDir);
    float3 dirUnit = rayDir / rayLength;
    // Мировой размер пикселя на единицу длины луча -- нужен для сглаживания линий.
    float spreadRate = 2.0f * tanHalf / (float)height;

    // Что видно в пикселе: 0 -- небо, 1 -- треугольник, 2 -- террейн, 3 -- ось Y.
    int kind = 0;
    float bestDepth = 1e9f;
    int bestTri = -1;
    float3 terrainNormal = (float3)(0.0f, 1.0f, 0.0f);

    // --- Проход 1: террейн и ось Y ---
    if (inside && sv.terrain.cells.z != 0) {
        float hitT;
        float3 hitNormal;
        if (traceTerrain(sv.terrain, heights, rayOrigin, rayDir, 0.05f, &hitT, &hitNormal)) {
            kind = 2;
            bestDepth = hitT;
            terrainNormal = hitNormal;
        }

        // Ось Y видна, пока не закрыта рельефом.
        float axisT;
        if (hitAxisY(rayOrigin, rayDir, sv.terrain.heightRange.x - 1.0f, sv.terrain.heightRange.w,
                     rayLength * spreadRate, bestDepth, &axisT)) {
            kind = 3;
            bestDepth = axisT;
        }
    }

    // --- Проход 2: треугольники, порциями через список плитки ---
    for (int base = 0; base < triangleCount; base += GROUP_SIZE) {
        if (lid == 0) tileCount = 0;
        barrier(CLK_LOCAL_MEM_FENCE);

        // Шаг 1: поток lid проверяет свой треугольник порции.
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

        // Шаг 3: рисуем только отобранные треугольники.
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
                bool tieWin = (depth == bestDepth) && kind == 1 && idx < bestTri;
                if (closer || tieWin) {
                    bestDepth = depth;
                    bestTri = idx;
                    kind = 1;
                }
            }
        }
        // Шаг 4: пока все не дочитали список, перезаписывать его нельзя.
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    if (!inside) return;

    // --- Описание первой видимой поверхности ---
    HitInfo first;
    first.kind = kind;
    first.object = -1;
    first.inside = 0;
    first.t = kind == 0 ? 0.0f : bestDepth * rayLength;   // глубина z -> расстояние вдоль луча
    first.p = rayOrigin + dirUnit * first.t;
    first.n = -dirUnit;
    if (kind == 1) {
        // Номер мирового треугольника = номер слота / 2. Тыльные грани setup_triangles уже отсек,
        // поэтому нормаль наружу смотрит на камеру.
        WorldTriGPU w = worldTris[bestTri >> 1];
        first.n = normalize(cross(w.v1.xyz - w.v0.xyz, w.v2.xyz - w.v0.xyz));
        first.object = w.info.x;
    } else if (kind == 2) {
        first.n = terrainNormal;
    }

    // --- Освещение, тени, отражения, преломление ---
    float3 color = traceRadiance(&sv, first, dirUnit, spreadRate);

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
