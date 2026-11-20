/**
 * @file bvh.cpp
 * @brief Реализация построения BVH (см. bvh.h).
 */
#include "GraficRender/bvh.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace {

/** @brief Ограничивающая коробка и центр одного треугольника. */
struct TriBounds {
    float lo[3];
    float hi[3];
    float center[3];
};

/** @brief Построитель дерева: хранит исходные данные и результат. */
class Builder {
public:
    /**
     * @param triangles Треугольники сцены.
     * @param[out] result Куда записывается дерево.
     */
    Builder(const std::vector<GpuWorldTri>& triangles, Bvh& result) : out(result) {
        bounds.resize(triangles.size());
        for (size_t i = 0; i < triangles.size(); ++i) {
            const GpuFloat4* v[3] = {&triangles[i].v0, &triangles[i].v1, &triangles[i].v2};
            TriBounds& b = bounds[i];
            for (int axis = 0; axis < 3; ++axis) {
                float lo = component(*v[0], axis), hi = lo;
                for (int k = 1; k < 3; ++k) {
                    lo = std::min(lo, component(*v[k], axis));
                    hi = std::max(hi, component(*v[k], axis));
                }
                b.lo[axis] = lo;
                b.hi[axis] = hi;
                b.center[axis] = 0.5f * (lo + hi);
            }
        }
        out.order.resize(triangles.size());
        std::iota(out.order.begin(), out.order.end(), 0);
        out.nodes.reserve(triangles.size() / 2 + 1);
        if (!triangles.empty()) build(0, static_cast<int>(triangles.size()));
    }

private:
    /** @brief Компонента вектора по номеру оси (0 = x, 1 = y, 2 = z). */
    static float component(const GpuFloat4& v, int axis) {
        return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
    }

    /**
     * @brief Строит поддерево для треугольников order[lo, hi).
     * @param lo Начало диапазона (включительно).
     * @param hi Конец диапазона (не включая).
     * @return Номер созданного узла.
     */
    int build(int lo, int hi) {
        // Коробка всех треугольников диапазона и коробка их центров.
        float boxLo[3] = {1e30f, 1e30f, 1e30f}, boxHi[3] = {-1e30f, -1e30f, -1e30f};
        float cLo[3] = {1e30f, 1e30f, 1e30f}, cHi[3] = {-1e30f, -1e30f, -1e30f};
        for (int i = lo; i < hi; ++i) {
            const TriBounds& b = bounds[out.order[i]];
            for (int a = 0; a < 3; ++a) {
                boxLo[a] = std::min(boxLo[a], b.lo[a]);
                boxHi[a] = std::max(boxHi[a], b.hi[a]);
                cLo[a] = std::min(cLo[a], b.center[a]);
                cHi[a] = std::max(cHi[a], b.center[a]);
            }
        }

        const int index = static_cast<int>(out.nodes.size());
        out.nodes.emplace_back();
        // Запас в долю миллиметра: луч, скользящий по самому ребру коробки, не должен промахнуться.
        const float pad = 1e-4f;
        out.nodes[index].boundsMin = {boxLo[0] - pad, boxLo[1] - pad, boxLo[2] - pad, 0.0f};
        out.nodes[index].boundsMax = {boxHi[0] + pad, boxHi[1] + pad, boxHi[2] + pad, 0.0f};

        // Самая длинная ось коробки центров.
        int axis = 0;
        float extent = cHi[0] - cLo[0];
        for (int a = 1; a < 3; ++a) {
            if (cHi[a] - cLo[a] > extent) {
                extent = cHi[a] - cLo[a];
                axis = a;
            }
        }

        const int count = hi - lo;
        // Лист: мало треугольников либо все центры совпали (делить нечем).
        if (count <= kBvhLeafSize || extent <= 0.0f) {
            out.nodes[index].link = {lo, count, 0, 0};
            return index;
        }

        const int mid = lo + count / 2;
        std::nth_element(out.order.begin() + lo, out.order.begin() + mid, out.order.begin() + hi,
                         [&](int a, int b) { return bounds[a].center[axis] < bounds[b].center[axis]; });

        build(lo, mid);                       // левый потомок получит номер index + 1
        const int right = build(mid, hi);
        out.nodes[index].link = {right, 0, 0, 0};
        return index;
    }

    Bvh& out;                          ///< Результат.
    std::vector<TriBounds> bounds;     ///< Коробки треугольников.
};

} // namespace

// Документация -- в bvh.h.
Bvh buildBvh(const std::vector<GpuWorldTri>& triangles) {
    Bvh result;
    Builder builder(triangles, result);
    return result;
}
