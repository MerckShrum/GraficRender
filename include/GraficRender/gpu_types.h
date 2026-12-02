/**
 * @file gpu_types.h
 * @brief Форматы GPU с 16-байтовым выравниванием, соответствующие структурам render_kernel.cl
 */
#ifndef GRAFICRENDER_GPU_TYPES_H
#define GRAFICRENDER_GPU_TYPES_H

/** @brief Аналог float4 из OpenCL */
struct alignas(16) GpuFloat4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

/** @brief Аналог int4 из OpenCL */
struct alignas(16) GpuInt4 {
    int x = 0, y = 0, z = 0, w = 0;
};

/** @brief Камера с готовым базисом (CameraGPU) */
struct alignas(16) GpuCamera {
    GpuFloat4 right;      ///< Ось X камеры в мире
    GpuFloat4 up;         ///< Ось Y камеры в мире
    GpuFloat4 forward;    ///< Куда смотрит камера
    GpuFloat4 position;   ///< xyz -- положение, w -- угол обзора (радианы)
    float aspect = 1.0f;  ///< Ширина / высота кадра
    float pad0 = 0.0f, pad1 = 0.0f, pad2 = 0.0f;
};

/**
 * @brief Материал с цветом sRGB и линейным свечением (MaterialGPU)
 */
struct alignas(16) GpuMaterial {
    GpuFloat4 color;      ///< rgb -- базовый цвет (sRGB)
    GpuFloat4 params;     ///< x: metallic, y: roughness, z: transparency, w: ior
    GpuFloat4 emission;   ///< rgb -- собственное свечение (линейное)
};

/** @brief Треугольник в мировых координатах (WorldTriGPU) */
struct alignas(16) GpuWorldTri {
    GpuFloat4 v0, v1, v2; ///< Вершины (w не используется)
    GpuInt4 info;         ///< x -- номер объекта (по нему берется материал)
};

/**
 * @brief Узел BVH с левым потомком сразу после родителя (BvhNodeGPU)
 */
struct alignas(16) GpuBvhNode {
    GpuFloat4 boundsMin;  ///< Нижний угол коробки
    GpuFloat4 boundsMax;  ///< Верхний угол коробки
    /// У ветви x -- правый потомок, y -- 0, у листа x -- начало диапазона, y -- число треугольников
    GpuInt4 link;
};

/** @brief Параметры террейна без отдельной карты высот (TerrainGPU) */
struct alignas(16) GpuTerrain {
    GpuFloat4 bounds;       ///< minX, minZ, размер клетки, размер плитки
    GpuInt4 cells;          ///< клеток по X, по Z, включен ли (1/0), резерв
    GpuFloat4 heightRange;  ///< minH, maxH, толщина сетки, длина оси Y
    GpuFloat4 tileLight;    ///< Цвет светлых плиток
    GpuFloat4 tileDark;     ///< Цвет темных плиток
    GpuFloat4 gridColor;    ///< Цвет линий сетки
    GpuFloat4 material;     ///< x: metallic, y: roughness, z: ior
};

/**
 * @brief Точечный источник, собственная сфера которого пропускает его свет (LightGPU)
 */
struct alignas(16) GpuLight {
    GpuFloat4 position;   ///< xyz -- положение в мире, w -- радиус светящейся области (мягкие тени)
    GpuFloat4 color;      ///< rgb -- цвет, уже умноженный на силу света
    GpuInt4 info;         ///< x -- номер объекта-владельца (индекс материала)
};

/** @brief Свет, небо и настройки трассировки (ядро: SceneParamsGPU) */
struct alignas(16) GpuSceneParams {
    GpuFloat4 lightDir;     ///< xyz -- единичное направление к свету, w -- флаг теней
    GpuFloat4 lightColor;   ///< rgb -- цвет света, уже умноженный на яркость
    GpuFloat4 skyTop;       ///< Небо в зените (sRGB)
    GpuFloat4 skyBottom;    ///< Небо у горизонта и ниже (sRGB)
    GpuFloat4 misc;         ///< x -- подсветка, y -- яркость диска солнца, z -- сила блума, w -- alpha^2 GGX
    GpuFloat4 sunDisk;      ///< xyz -- направление на диск солнца в небе, w -- косинус его углового радиуса (> 1 -- диска нет)
    GpuInt4 counts;         ///< x -- глубина трассировки, y -- число треугольников, z -- число узлов BVH, w -- число светильников
    GpuInt4 shadow;         ///< x -- число теневых лучей на источник (>= 1)
    GpuFloat4 sunSoft;      ///< x -- tan углового радиуса солнца для мягких теней (0 -- резкие тени)
};

/**
 * @brief Экранный треугольник из setup_triangles (TriGPU)
 */
struct alignas(16) GpuTriangle {
    GpuFloat4 v0, v1, v2, bounds;
};

#endif // GRAFICRENDER_GPU_TYPES_H
