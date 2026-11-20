/**
 * @file gpu_pack.h
 * @brief Упаковка данных сцены (CPU) в плоские структуры для GPU.
 *
 */
#ifndef GRAFICRENDER_GPU_PACK_H
#define GRAFICRENDER_GPU_PACK_H

#include "bvh.h"
#include "gpu_types.h"
#include "scene.h"

#include <vector>

/**
 * @brief Геометрия всех объектов, перенесенная в мир и готовая к трассировке.
 *
 * Преобразование из локальных координат в мир выполняется один раз на CPU: объекты в сцене
 * неподвижны, двигается только камера. Поэтому ядрам достаточно готовых мировых треугольников.
 */
struct PackedGeometry {
    std::vector<GpuMaterial> materials;   ///< Материал на каждый объект (индекс = номер объекта).
    std::vector<GpuWorldTri> triangles;   ///< Все грани в мировых координатах (вырожденные отброшены).
    std::vector<GpuLight> lights;         ///< Точечные источники света (объекты со светом).
    Bvh bvh;                              ///< Дерево ускорения для лучей (по этим же треугольникам).
};

/** @brief Террейн, готовый к отправке на GPU. */
struct PackedTerrain {
    GpuTerrain params;                ///< Параметры; params.cells.z == 0, если террейна нет.
    std::vector<float> heights;       ///< Карта высот (при отсутствии террейна -- один нуль).
};

/**
 * @brief Упаковывает камеру.
 *
 * Считает базис right/up/forward по углам, переводит угол обзора в радианы и добавляет
 * соотношение сторон кадра.
 *
 * @param camera Камера сцены.
 * @param width  Ширина кадра в пикселях.
 * @param height Высота кадра в пикселях.
 * @return Камера в формате GPU.
 */
GpuCamera packCamera(const CameraData& camera, int width, int height);

/**
 * @brief Упаковывает один материал.
 * @param material Материал из сцены.
 * @return Материал в формате GPU (цвет остается в sRGB, перевод в линейный делает ядро).
 */
GpuMaterial packMaterial(const Material& material);

/**
 * @brief Упаковывает все объекты сцены.
 *
 * Переносит вершины каждого объекта в мир (масштаб, поворот, положение), собирает список
 * мировых треугольников и строит по нему BVH. Объекты с autoOrient получают выровненный
 * наружу обход граней. Для каждого объекта записывается его материал.
 *
 * @param scene Сцена.
 * @return Материалы, мировые треугольники и дерево ускорения.
 */
PackedGeometry packGeometry(const Scene& scene);

/**
 * @brief Упаковывает свет, небо и настройки трассировки.
 * @param scene    Сцена (свет и настройки).
 * @param geometry Упакованная геометрия (нужны число треугольников и узлов дерева).
 * @return Параметры в формате GPU.
 */
GpuSceneParams packSceneParams(const Scene& scene, const PackedGeometry& geometry);

/**
 * @brief Упаковывает террейн.
 * @param terrain Данные террейна (с уже построенной картой высот).
 * @return Параметры и высоты; для выключенного или поврежденного террейна -- выключенная заглушка.
 */
PackedTerrain packTerrain(const TerrainData& terrain);

#endif //GRAFICRENDER_GPU_PACK_H
