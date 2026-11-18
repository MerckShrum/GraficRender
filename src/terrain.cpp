/**
 * @file terrain.cpp
 * @brief Реализация процедурного террейна.
 */
#include "GraficRender/terrain.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

/**
 * @brief Целочисленный хэш -> псевдослучайное число [-1, 1].
 *
 * Нужен, чтобы шум был детерминированным: одно и то же зерно всегда даёт один и тот же рельеф.
 *
 * @param x    Целая координата узла решётки по X.
 * @param z    Целая координата узла решётки по Z.
 * @param seed Зерно генератора.
 * @return Число из диапазона [-1, 1].
 */
float hashToUnit(int x, int z, int seed) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u
                    + static_cast<std::uint32_t>(z) * 668265263u
                    + static_cast<std::uint32_t>(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f * 2.0f - 1.0f;
}

/**
 * @brief Сглаживающая кривая 3t^2 − 2t^3.
 * @param t [0, 1].
 */
float smoothFade(float t) {
    return t * t * (3.0f - 2.0f * t);
}

/**
 * @brief Cлучайные числа в узлах решётки, между узлами сглаженная билинейная интерполяция.
 * @param x    Координата X (в единицах решётки).
 * @param z    Координата Z (в единицах решётки).
 * @param seed Сид.
 * @return Шум [-1, 1].
 */
float valueNoise(float x, float z, int seed) {
    const float fx = std::floor(x);
    const float fz = std::floor(z);
    const int ix = static_cast<int>(fx);
    const int iz = static_cast<int>(fz);
    const float u = smoothFade(x - fx);
    const float v = smoothFade(z - fz);

    const float a = hashToUnit(ix,     iz,     seed);
    const float b = hashToUnit(ix + 1, iz,     seed);
    const float c = hashToUnit(ix,     iz + 1, seed);
    const float d = hashToUnit(ix + 1, iz + 1, seed);
    const float top = a + (b - a) * u;
    const float bottom = c + (d - c) * u;
    return top + (bottom - top) * v;
}

/**
 * @brief Фрактальный шум: 5 октав, каждая вдвое мельче и вдвое слабее предыдущей.
 * @param x    Координата X (в единицах решётки первой октавы).
 * @param z    Координата Z.
 * @param seed Сид.
 * @return Значение, нормированное в [-1, 1].
 */
float fractalNoise(float x, float z, int seed) {
    float sum = 0.0f;
    float amplitude = 1.0f;
    float norm = 0.0f;
    for (int octave = 0; octave < 5; ++octave) {
        sum += amplitude * valueNoise(x, z, seed + octave * 101);
        norm += amplitude;
        amplitude *= 0.5f;
        x *= 2.0f;
        z *= 2.0f;
    }
    return sum / norm;
}

/**
 * @brief Плавная переход.
 * @param edge0 Начало.
 * @param edge1 Конец.
 * @param x     Аргумент.
 */
float smoothstep(float edge0, float edge1, float x) {
    if (edge1 <= edge0)
        return x >= edge1 ? 1.0f : 0.0f;
    return smoothFade(clampf((x - edge0) / (edge1 - edge0), 0.0f, 1.0f));
}

} // namespace

void buildTerrain(TerrainData& terrain) {
    if (!terrain.enabled)
        return;

    terrain.resolution = std::max(terrain.resolution, 1);
    terrain.size = std::max(terrain.size, 1e-3f);

    const int verts = terrain.resolution + 1;
    const float cell = terrain.size / static_cast<float>(terrain.resolution);
    const float origin = -0.5f * terrain.size;

    terrain.heights.assign(static_cast<size_t>(verts) * static_cast<size_t>(verts), 0.0f);
    terrain.minHeight = 1e30f;
    terrain.maxHeight = -1e30f;

    for (int iz = 0; iz < verts; ++iz) {
        for (int ix = 0; ix < verts; ++ix) {
            const float x = origin + static_cast<float>(ix) * cell;
            const float z = origin + static_cast<float>(iz) * cell;

            // Плоская площадка
            const float dist = std::sqrt(x * x + z * z);
            const float mask = smoothstep(terrain.flatRadius, terrain.fadeRadius, dist);

            const float noise = fractalNoise(x * terrain.frequency, z * terrain.frequency, terrain.seed);
            const float h = noise * terrain.heightScale * mask;

            terrain.heights[static_cast<size_t>(iz) * verts + ix] = h;
            terrain.minHeight = std::min(terrain.minHeight, h);
            terrain.maxHeight = std::max(terrain.maxHeight, h);
        }
    }
}

float terrainHeightAt(const TerrainData& terrain, float x, float z) {
    if (!terrain.enabled || terrain.heights.empty())
        return 0.0f;

    const int cells = terrain.resolution;
    const int verts = cells + 1;
    const float cell = terrain.size / static_cast<float>(cells);
    const float origin = -0.5f * terrain.size;

    // Координаты в клетках
    const float gx = clampf((x - origin) / cell, 0.0f, static_cast<float>(cells) - 1e-4f);
    const float gz = clampf((z - origin) / cell, 0.0f, static_cast<float>(cells) - 1e-4f);
    const int ix = static_cast<int>(gx);
    const int iz = static_cast<int>(gz);
    const float u = gx - static_cast<float>(ix);  // вдоль X внутри клетки
    const float v = gz - static_cast<float>(iz);  // вдоль Z внутри клетки

    auto at = [&](int cx, int cz) {
        return terrain.heights[static_cast<size_t>(cz) * verts + cx];
    };
    const float h00 = at(ix, iz);
    const float h10 = at(ix + 1, iz);
    const float h01 = at(ix, iz + 1);
    const float h11 = at(ix + 1, iz + 1);

    // Диагональ идёт из (0,0) в (1,1)
    if (v >= u) {
        return h00 + (v - u) * (h01 - h00) + u * (h11 - h00);
    }
    return h00 + v * (h11 - h00) + (u - v) * (h10 - h00);
}

void snapObjectsToTerrain(Scene& scene) {
    if (!scene.terrain.enabled)
        return;

    for (SceneObject& obj : scene.objects) {
        if (!obj.onTerrain || obj.vertices.empty())
            continue;

        // Основание объекта -- вершины с минимальной локальной высотой
        float baseY = obj.vertices.front().y;
        for (const Vec3& v : obj.vertices) baseY = std::min(baseY, v.y);

        // Берём самую низкую точку рельефа под основанием
        float lowest = terrainHeightAt(scene.terrain, obj.position.x, obj.position.z);
        for (const Vec3& v : obj.vertices) {
            if (v.y > baseY + 1e-4f)
                continue;
            const Vec3 scaled{v.x * obj.scale.x, 0.0f, v.z * obj.scale.z};
            const Vec3 rotated = rotateYawPitchRoll(scaled, obj.rotationDeg.x, obj.rotationDeg.y, obj.rotationDeg.z);
            lowest = std::min(lowest, terrainHeightAt(scene.terrain,
                                                      obj.position.x + rotated.x,
                                                      obj.position.z + rotated.z));
        }

        // Если основание лежит не в y = 0 (куб от -1 до 1), опускаем его на scale
        obj.position.y += lowest - baseY * obj.scale.y;
    }
}
