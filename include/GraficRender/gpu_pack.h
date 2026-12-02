/**
 * @file gpu_pack.h
 * @brief Упаковка данных сцены (CPU) в плоские структуры для GPU
 */
#ifndef GRAFICRENDER_GPU_PACK_H
#define GRAFICRENDER_GPU_PACK_H

#include "bvh.h"
#include "gpu_types.h"
#include "scene.h"

#include <cstddef>
#include <vector>

/** @brief Маршрут и исходные треугольники одного подвижного объекта */
struct AnimatedObject {
    std::vector<Vec3> points;
    std::vector<double> distances;        ///< Накопленная длина пути до каждой точки
    double speed = 1.0;
    std::size_t firstTriangle = 0;
    std::vector<GpuWorldTri> relativeTriangles;  ///< После поворота и масштаба, до переноса в мир
    std::optional<std::size_t> lightIndex;
};

/**
 * @brief Мировая геометрия, освещение и BVH для загрузки на GPU
 */
struct PackedGeometry {
    std::vector<GpuMaterial> materials;   ///< Материалы по индексу объекта
    std::vector<GpuWorldTri> triangles;   ///< Невырожденные грани в мировых координатах
    std::vector<GpuLight> lights;         ///< Точечные источники света
    Bvh bvh;                              ///< BVH по мировым треугольникам
    std::vector<AnimatedObject> animatedObjects;
};

/** @brief Террейн, готовый к отправке на GPU */
struct PackedTerrain {
    GpuTerrain params;                ///< params.cells.z == 0 без террейна
    std::vector<float> heights;       ///< Карта высот или один нуль без террейна
};

/**
 * @brief Упаковывает базис камеры, угол обзора в радианах и пропорции кадра
 * @param camera Камера сцены
 * @param width  Ширина кадра в пикселях
 * @param height Высота кадра в пикселях
 * @return Камера в формате GPU
 */
GpuCamera packCamera(const CameraData& camera, int width, int height);

/**
 * @brief Упаковывает один материал
 * @param material Материал из сцены
 * @return Материал в формате GPU (цвет остается в sRGB, перевод в линейный делает ядро)
 */
GpuMaterial packMaterial(const Material& material);

/**
 * @brief Упаковывает материалы и мировые треугольники и строит BVH
 * @param scene Сцена
 * @return Материалы, мировые треугольники и дерево ускорения
 */
PackedGeometry packGeometry(const Scene& scene);

/** @brief Обновляет геометрию и свет по времени сцены в секундах */
void animateGeometry(PackedGeometry& geometry, double elapsedSeconds);

/**
 * @brief Упаковывает свет, небо и настройки трассировки
 * @param scene    Сцена (свет и настройки)
 * @param geometry Упакованная геометрия (нужны число треугольников и узлов дерева)
 * @return Параметры в формате GPU
 */
GpuSceneParams packSceneParams(const Scene& scene, const PackedGeometry& geometry);

/**
 * @brief Упаковывает террейн
 * @param terrain Данные террейна (с уже построенной картой высот)
 * @return Параметры и высоты; для выключенного или поврежденного террейна -- выключенная заглушка
 */
PackedTerrain packTerrain(const TerrainData& terrain);

#endif // GRAFICRENDER_GPU_PACK_H
