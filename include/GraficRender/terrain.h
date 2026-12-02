/**
 * @file terrain.h
 * @brief Процедурный террейн (карта высот) и работа с ним на CPU
 */
#ifndef GRAFICRENDER_TERRAIN_H
#define GRAFICRENDER_TERRAIN_H

#include "scene.h"

/**
 * @brief Для включённого террейна генерирует карту высот и её границы из шума с плоской площадкой
 * @param[in,out] terrain Террейн с обновляемыми heights, minHeight и maxHeight
 */
void buildTerrain(TerrainData& terrain);

/**
 * @brief Интерполирует высоту внутри треугольника клетки, ограничивая координаты краями террейна
 * @param terrain Террейн с уже построенной картой высот
 * @param x       Мировая координата X
 * @param z       Мировая координата Z
 * @return Высота поверхности или 0 без террейна
 */
float terrainHeightAt(const TerrainData& terrain, float x, float z);

/**
 * @brief При включённом террейне ставит основание объектов с onTerrain на минимальную высоту рельефа под ними
 * @param[in,out] scene Сцена с обновляемыми положениями объектов
 */
void snapObjectsToTerrain(Scene& scene);

#endif // GRAFICRENDER_TERRAIN_H
