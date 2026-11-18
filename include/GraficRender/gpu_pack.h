/**
 * @file gpu_pack.h
 * @brief Упаковка данных сцены (CPU) в плоские структуры для GPU.
 *
 */
#ifndef GRAFICRENDER_GPU_PACK_H
#define GRAFICRENDER_GPU_PACK_H

#include "gpu_types.h"
#include "scene.h"

#include <vector>

/** @brief Геометрия всех объектов, склеенная в три массива. */
struct PackedGeometry {
    std::vector<GpuObject> objects;   ///< По одному элементу на объект сцены.
    std::vector<GpuFloat4> vertices;  ///< Локальные вершины всех объектов подряд.
    std::vector<GpuInt4> faces;       ///< Грани (a, b, c, номер объекта), индексы локальные.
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
 * @brief Упаковывает все объекты сцены.
 *
 * Для каждого объекта строит три мировых оси (с учетом масштаба и поворота), записывает цвет
 * и диапазоны вершин/граней в общих массивах. Объекты с autoOrient получают выровненный
 * наружу обход граней.
 *
 * @param scene Сцена.
 * @return Объекты, вершины и грани в форматах GPU.
 */
PackedGeometry packGeometry(const Scene& scene);

/**
 * @brief Упаковывает террейн.
 * @param terrain Данные террейна (с уже построенной картой высот).
 * @return Параметры и высоты; для выключенного или поврежденного террейна -- выключенная заглушка.
 */
PackedTerrain packTerrain(const TerrainData& terrain);

#endif //GRAFICRENDER_GPU_PACK_H
