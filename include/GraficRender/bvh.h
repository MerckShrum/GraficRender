/**
 * @file bvh.h
 * @brief Иерархия ограничивающих коробок для поиска пересечений лучей
 */
#ifndef GRAFICRENDER_BVH_H
#define GRAFICRENDER_BVH_H

#include "gpu_types.h"

#include <vector>

/** @brief Готовое дерево: узлы и порядок треугольников в листьях */
struct Bvh {
    std::vector<GpuBvhNode> nodes;  ///< Корень в индексе 0, пусто без треугольников
    std::vector<int> order;         ///< Индексы треугольников по листьям
};

/** @brief Максимум треугольников в листе */
constexpr int kBvhLeafSize = 4;

/**
 * @brief Строит BVH по медиане вдоль самой длинной оси границ центров
 * @param triangles Треугольники сцены (порядок сохраняется; дерево хранит только их номера)
 * @return Узлы (в порядке обхода в глубину, левый потомок -- сразу за родителем) и порядок листьев
 */
Bvh buildBvh(const std::vector<GpuWorldTri>& triangles);

/** @brief Обновляет коробки после движения треугольников, сохраняя топологию и порядок */
void refitBvh(Bvh& bvh, const std::vector<GpuWorldTri>& triangles);

#endif // GRAFICRENDER_BVH_H
