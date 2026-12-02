/**
 * @file bvh.cpp
 * @brief Построение и обновление BVH
 */
#include "GraficRender/bvh.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace {

/**
 *@brief Границы и центр полигона
 */
struct TriBounds {
    float lo[3];
    float hi[3];
    float center[3];
};

constexpr float kBoundsPadding = 1e-4f;

TriBounds triangleBounds(const GpuWorldTri& tri) {
    TriBounds bounds {
        {std::min({tri.v0.x, tri.v1.x, tri.v2.x}),
         std::min({tri.v0.y, tri.v1.y, tri.v2.y}),
         std::min({tri.v0.z, tri.v1.z, tri.v2.z})},
        {std::max({tri.v0.x, tri.v1.x, tri.v2.x}),
         std::max({tri.v0.y, tri.v1.y, tri.v2.y}),
         std::max({tri.v0.z, tri.v1.z, tri.v2.z})},
        {}
    };
    return bounds;
}

void setBounds(GpuBvhNode& node, const float* lo, const float* hi) {
    node.boundsMin = {
        lo[0] - kBoundsPadding,
        lo[1] - kBoundsPadding,
        lo[2] - kBoundsPadding,
        0.0f
    };
    node.boundsMax = {
        hi[0] + kBoundsPadding,
        hi[1] + kBoundsPadding,
        hi[2] + kBoundsPadding,
        0.0f
    };
}

/**
 *@brief Билдер BVH
 */
class Builder {
public:
    /**
     * @param triangles Полигоны
     * @param[out] result Куда записывается дерево
     */
    Builder(const std::vector<GpuWorldTri>& triangles, Bvh& result) : out(result) {
        bounds.resize(triangles.size());
        for (size_t i = 0; i < triangles.size(); ++i) {
            TriBounds& b = bounds[i];
            b = triangleBounds(triangles[i]);
            for (int axis = 0; axis < 3; ++axis)
                b.center[axis] = 0.5f * (b.lo[axis] + b.hi[axis]);
        }
        out.order.resize(triangles.size());
        std::iota(out.order.begin(), out.order.end(), 0);
        out.nodes.reserve(triangles.size() / 2 + 1);

        if (!triangles.empty())
            build(0, static_cast<int>(triangles.size()));
    }

private:
    /**
     * @brief Строит поддерево для треугольников order[lo, hi)
     * @param lo Начало диапазона (включительно)
     * @param hi Конец диапазона (не включая)
     * @return Номер созданного узла
     */
    int build(int lo, int hi) {
        // Границы треугольников и их центров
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
        // Запас защищает от пропусков лучей на границе коробки
        setBounds(out.nodes[index], boxLo, boxHi);

        // Самая длинная ось границ центров
        int axis = 0;
        float extent = cHi[0] - cLo[0];
        for (int a = 1; a < 3; ++a) {
            if (cHi[a] - cLo[a] > extent) {
                extent = cHi[a] - cLo[a];
                axis = a;
            }
        }

        const int count = hi - lo;
        // Лист при малом числе треугольников или совпадении их центров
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

    Bvh& out;
    std::vector<TriBounds> bounds;     ///< Коробки треугольников
};

} // namespace

Bvh buildBvh(const std::vector<GpuWorldTri>& triangles) {
    Bvh result;
    Builder builder(triangles, result);
    return result;
}

void refitBvh(Bvh& bvh, const std::vector<GpuWorldTri>& triangles) {
    // Обратный обход обновляет потомков раньше родителей
    for (size_t i = bvh.nodes.size(); i > 0; --i) {
        GpuBvhNode& node = bvh.nodes[i - 1];
        if (node.link.y > 0) {
            TriBounds bounds = triangleBounds(triangles[bvh.order[node.link.x]]);
            for (int k = 1; k < node.link.y; ++k) {
                const TriBounds tri = triangleBounds(triangles[bvh.order[node.link.x + k]]);
                for (int axis = 0; axis < 3; ++axis) {
                    bounds.lo[axis] = std::min(bounds.lo[axis], tri.lo[axis]);
                    bounds.hi[axis] = std::max(bounds.hi[axis], tri.hi[axis]);
                }
            }
            setBounds(node, bounds.lo, bounds.hi);
        } else {
            const GpuBvhNode& left = bvh.nodes[i];
            const GpuBvhNode& right = bvh.nodes[node.link.x];
            node.boundsMin = {std::min(left.boundsMin.x, right.boundsMin.x),
                              std::min(left.boundsMin.y, right.boundsMin.y),
                              std::min(left.boundsMin.z, right.boundsMin.z), 0.0f};
            node.boundsMax = {std::max(left.boundsMax.x, right.boundsMax.x),
                              std::max(left.boundsMax.y, right.boundsMax.y),
                              std::max(left.boundsMax.z, right.boundsMax.z), 0.0f};
        }
    }
}
