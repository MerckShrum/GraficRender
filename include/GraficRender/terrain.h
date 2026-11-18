/**
 * @file terrain.h
 * @brief Процедурный террейн (карта высот) и работа с ним на CPU.
 */
#ifndef GRAFICRENDER_TERRAIN_H
#define GRAFICRENDER_TERRAIN_H

#include "scene.h"

/**
 * @brief Заполняет terrain.heights процедурным рельефом и считает minHeight/maxHeight.
 *
 * Рельеф -- фрактальный шум значений, умноженный на heightScale и на плавную маску от
 * начала координат (плоская площадка радиуса flatRadius). Ничего не делает, если террейн
 * выключен.
 *
 * @param[in,out] terrain Параметры террейна; на выходе заполнены heights, minHeight, maxHeight.
 */
void buildTerrain(TerrainData& terrain);

/**
 * @brief Высота поверхности в точке мира (x, z).
 *
 * Считается ровно так же, как её видит ядро OpenCL: клетка делится диагональю на два
 * треугольника, внутри каждого высота линейна. За пределами террейна точка прижимается
 * к ближайшему краю.
 *
 * @param terrain Террейн с уже построенной картой высот.
 * @param x       Мировая координата X.
 * @param z       Мировая координата Z.
 * @return Высота Y поверхности; 0, если террейна нет.
 */
float terrainHeightAt(const TerrainData& terrain, float x, float z);

/**
 * @brief Ставит на рельеф объекты с onTerrain = true.
 *
 * Поднимает position.y так, чтобы основание объекта стояло на самой низкой точке рельефа под ним.
 *
 * @param[in,out] scene Сцена; меняются позиции подходящих объектов. Ничего не делает без террейна.
 */
void snapObjectsToTerrain(Scene& scene);

#endif //GRAFICRENDER_TERRAIN_H
