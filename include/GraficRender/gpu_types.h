/**
 * @file gpu_types.h
 * @brief Структуры, раскладка которых байт в байт совпадает с типами в render_kernel.cl.
 *
 * Все выровнены по 16 байт, как векторы float4/int4 в OpenCL. Если меняется поле здесь --
 * нужно изменить и структуру в ядре (CameraGPU, MaterialGPU, WorldTriGPU, BvhNodeGPU, TerrainGPU, SceneParamsGPU, TriGPU).
 */
#ifndef GRAFICRENDER_GPU_TYPES_H
#define GRAFICRENDER_GPU_TYPES_H

/** @brief Аналог float4 из OpenCL. */
struct alignas(16) GpuFloat4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

/** @brief Аналог int4 из OpenCL. */
struct alignas(16) GpuInt4 {
    int x = 0, y = 0, z = 0, w = 0;
};

/** @brief Камера (ядро: CameraGPU). Базис и положение приходят готовыми -- в ядре нет sin/cos. */
struct alignas(16) GpuCamera {
    GpuFloat4 right;      ///< Ось X камеры в мире.
    GpuFloat4 up;         ///< Ось Y камеры в мире.
    GpuFloat4 forward;    ///< Куда смотрит камера.
    GpuFloat4 position;   ///< xyz -- положение, w -- угол обзора (радианы).
    float aspect = 1.0f;  ///< Ширина / высота кадра.
    float pad0 = 0.0f, pad1 = 0.0f, pad2 = 0.0f;
};

/**
 * @brief Материал объекта (ядро: MaterialGPU).
 *
 * Хост кладет в color цвет как в файле сцены (sRGB), в emission -- линейную яркость.
 * Перевод sRGB в линейное пространство делает ядро.
 */
struct alignas(16) GpuMaterial {
    GpuFloat4 color;      ///< rgb -- базовый цвет (sRGB).
    GpuFloat4 params;     ///< x: metallic, y: roughness, z: transparency, w: ior.
    GpuFloat4 emission;   ///< rgb -- собственное свечение (линейное).
};

/** @brief Треугольник в мировых координатах (ядро: WorldTriGPU). Вершины уже перенесены в мир. */
struct alignas(16) GpuWorldTri {
    GpuFloat4 v0, v1, v2; ///< Вершины (w не используется).
    GpuInt4 info;         ///< x -- номер объекта (по нему берется материал).
};

/**
 * @brief Узел BVH -- дерева ограничивающих коробок (ядро: BvhNodeGPU).
 *
 * Узлы лежат в порядке обхода в глубину: левый потомок всегда идет сразу за родителем,
 * поэтому хранить нужно только правого.
 */
struct alignas(16) GpuBvhNode {
    GpuFloat4 boundsMin;  ///< Нижний угол коробки.
    GpuFloat4 boundsMax;  ///< Верхний угол коробки.
    /// x -- для внутреннего узла номер правого потомка, для листа -- начало диапазона в списке
    /// треугольников; y -- число треугольников в листе (0 у внутреннего узла).
    GpuInt4 link;
};

/** @brief Параметры террейна (ядро: TerrainGPU). Сами высоты лежат в отдельном буфере. */
struct alignas(16) GpuTerrain {
    GpuFloat4 bounds;       ///< minX, minZ, размер клетки, размер плитки.
    GpuInt4 cells;          ///< клеток по X, по Z, включен ли (1/0), резерв.
    GpuFloat4 heightRange;  ///< minH, maxH, толщина сетки, длина оси Y.
    GpuFloat4 tileLight;    ///< Цвет светлых плиток.
    GpuFloat4 tileDark;     ///< Цвет темных плиток.
    GpuFloat4 gridColor;    ///< Цвет линий сетки.
    GpuFloat4 material;     ///< x: metallic, y: roughness, z: ior.
};

/**
 * @brief Точечный источник света (ядро: LightGPU) -- объект-светильник.
 *
 * Свет убывает обратно пропорционально квадрату расстояния. Владелец (номер объекта) нужен,
 * чтобы собственная сфера светильника не отбрасывала тень на свой же свет.
 */
struct alignas(16) GpuLight {
    GpuFloat4 position;   ///< xyz -- положение в мире, w -- радиус светящейся области (мягкие тени).
    GpuFloat4 color;      ///< rgb -- цвет, уже умноженный на силу света.
    GpuInt4 info;         ///< x -- номер объекта-владельца (индекс материала).
};

/** @brief Свет, небо и настройки трассировки (ядро: SceneParamsGPU). */
struct alignas(16) GpuSceneParams {
    GpuFloat4 lightDir;     ///< xyz -- единичное направление НА свет; w -- 1, если тени включены.
    GpuFloat4 lightColor;   ///< rgb -- цвет света, уже умноженный на яркость.
    GpuFloat4 skyTop;       ///< Небо в зените (sRGB).
    GpuFloat4 skyBottom;    ///< Небо у горизонта и ниже (sRGB).
    GpuFloat4 misc;         ///< x -- рассеянная подсветка, y -- яркость диска солнца, z -- множитель ослепления, w -- alpha^2 для его профиля GGX.
    GpuFloat4 sunDisk;      ///< xyz -- направление на диск солнца в небе, w -- косинус его углового радиуса (> 1 -- диска нет).
    GpuInt4 counts;         ///< x -- глубина трассировки, y -- число мировых треугольников, z -- число узлов BVH, w -- число точечных источников.
    GpuInt4 shadow;         ///< x -- число теневых лучей на источник (>= 1).
    GpuFloat4 sunSoft;      ///< x -- tan углового радиуса солнца для мягких теней (0 -- резкие тени).
};

/**
 * @brief Готовый экранный треугольник (ядро: TriGPU).
 *
 * Хост его не заполняет -- это выход ядра setup_triangles; структура нужна только чтобы знать размер буфера.
 */
struct alignas(16) GpuTriangle {
    GpuFloat4 v0, v1, v2, bounds;
};

#endif //GRAFICRENDER_GPU_TYPES_H
