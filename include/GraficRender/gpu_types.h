/**
 * @file gpu_types.h
 * @brief Структуры, раскладка которых байт в байт совпадает с типами в render_kernel.cl.
 *
 * Все выровнены по 16 байт, как векторы float4/int4 в OpenCL. Если меняется поле здесь --
 * нужно изменить и структуру в ядре (CameraGPU, ObjectGPU, TerrainGPU, TriGPU).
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

/** @brief Объект сцены (ядро: ObjectGPU): преобразование в мир, цвет и диапазоны данных. */
struct alignas(16) GpuObject {
    GpuFloat4 axisX;      ///< Локальная X, умноженная на масштаб, уже повёрнутая в мир.
    GpuFloat4 axisY;      ///< То же для Y.
    GpuFloat4 axisZ;      ///< То же для Z.
    GpuFloat4 position;   ///< Положение в мире.
    GpuFloat4 color;      ///< rgb (sRGB) и 1.
    GpuInt4 ranges;       ///< x: смещение вершин, y: число вершин, z: смещение граней, w: число граней.
};

/** @brief Параметры террейна (ядро: TerrainGPU). Сами высоты лежат в отдельном буфере. */
struct alignas(16) GpuTerrain {
    GpuFloat4 bounds;       ///< minX, minZ, размер клетки, размер плитки.
    GpuInt4 cells;          ///< клеток по X, по Z, включён ли (1/0), резерв.
    GpuFloat4 heightRange;  ///< minH, maxH, толщина сетки, длина оси Y.
    GpuFloat4 tileLight;    ///< Цвет светлых плиток.
    GpuFloat4 tileDark;     ///< Цвет тёмных плиток.
    GpuFloat4 gridColor;    ///< Цвет линий сетки.
};

/**
 * @brief Готовый экранный треугольник (ядро: TriGPU).
 *
 * Хост его не заполняет -- это выход ядра setup_triangles; структура нужна только чтобы знать размер буфера.
 */
struct alignas(16) GpuTriangle {
    GpuFloat4 v0, v1, v2, bounds, color;
};

#endif //GRAFICRENDER_GPU_TYPES_H
