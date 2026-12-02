/**
 * @file gpu_pack.cpp
 * @brief Упаковка данных для GPU
 */
#include "GraficRender/gpu_pack.h"
#include "GraficRender/math3d.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace {

Vec3 motionPosition(const AnimatedObject& motion, double elapsedSeconds) {
    const double length = motion.distances.back();
    if (length == 0.0 || !std::isfinite(elapsedSeconds) || elapsedSeconds <= 0.0)
        return motion.points.front();
    const double cycle = 2.0 * length;
    double distance = std::fmod(elapsedSeconds, cycle / motion.speed) * motion.speed;
    if (distance > length)
        distance = cycle - distance;
    const auto end = std::upper_bound(motion.distances.begin(), motion.distances.end(), distance);
    if (end == motion.distances.end())
        return motion.points.back();

    const auto next = std::distance(motion.distances.begin(), end);
    const double start = motion.distances[next - 1];
    const double fraction = (distance - start) / (*end - start);
    const Vec3& a = motion.points[next - 1];
    const Vec3& b = motion.points[next];
    return {static_cast<float>(a.x * (1.0 - fraction) + b.x * fraction),
            static_cast<float>(a.y * (1.0 - fraction) + b.y * fraction),
            static_cast<float>(a.z * (1.0 - fraction) + b.z * fraction)};
}

GpuWorldTri translateTriangle(const GpuWorldTri& triangle, const Vec3& position) {
    const auto translate = [&](const GpuFloat4& v) {
        return GpuFloat4{v.x + position.x, v.y + position.y, v.z + position.z, v.w};
    };
    return {translate(triangle.v0), translate(triangle.v1), translate(triangle.v2), triangle.info};
}

/**
 * @brief Ориентирует грани выпуклого тела наружу при включённом auto_orient
 * @param vertices Вершины объекта
 * @param[in,out] faces Грани объекта; у части из них меняется порядок вершин
 */
void makeOutward(const std::vector<Vec3>& vertices, std::vector<Tri>& faces) {
    Vec3 center{};
    if (!vertices.empty()) {
        for (const Vec3& v : vertices)
            center = add(center, v);
        center = mul(center, 1.0f / static_cast<float>(vertices.size()));
    }
    const int count = static_cast<int>(vertices.size());
    for (Tri& tri : faces) {
        if (tri.a < 0 || tri.b < 0 || tri.c < 0 || tri.a >= count || tri.b >= count || tri.c >= count) {
            continue;
        }
        const Vec3& a = vertices[tri.a];
        const Vec3& b = vertices[tri.b];
        const Vec3& c = vertices[tri.c];
        const Vec3 normal = cross(sub(b, a), sub(c, a));
        const Vec3 mid = mul(add(a, add(b, c)), 1.0f / 3.0f);
        if (dot(normal, sub(mid, center)) < 0.0f)
            std::swap(tri.b, tri.c);
    }
}

} // namespace

GpuCamera packCamera(const CameraData& camera, int width, int height) {
    const CameraBasis basis = cameraBasis(camera.rotationDeg.x, camera.rotationDeg.y, camera.rotationDeg.z);
    GpuCamera packed{};
    packed.right = {basis.right.x, basis.right.y, basis.right.z, 0.0f};
    packed.up = {basis.up.x, basis.up.y, basis.up.z, 0.0f};
    packed.forward = {basis.forward.x, basis.forward.y, basis.forward.z, 0.0f};
    packed.position = {camera.position.x, camera.position.y, camera.position.z, deg2rad(camera.fovDeg)};
    packed.aspect = height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f;
    return packed;
}

GpuMaterial packMaterial(const Material& m) {
    GpuMaterial out{};
    out.color = {m.color.x, m.color.y, m.color.z, 1.0f};
    out.params = {m.metallic, m.roughness, m.transparency, m.ior};
    out.emission = {m.emission.x, m.emission.y, m.emission.z, 0.0f};
    return out;
}

PackedGeometry packGeometry(const Scene& scene) {
    PackedGeometry out;

    for (const SceneObject& src : scene.objects) {
        AnimatedObject* motion = nullptr;
        Vec3 position = src.position;
        if (!src.motionPoints.empty()) {
            motion = &out.animatedObjects.emplace_back();
            motion->points = src.motionPoints;
            motion->speed = src.motionSpeed.value_or(1.0f);
            motion->firstTriangle = out.triangles.size();
            motion->distances.push_back(0.0);
            for (std::size_t i = 1; i < motion->points.size(); ++i) {
                const Vec3& a = motion->points[i - 1];
                const Vec3& b = motion->points[i];
                const double segment = std::hypot(static_cast<double>(b.x) - a.x,
                                                  static_cast<double>(b.y) - a.y,
                                                  static_cast<double>(b.z) - a.z);
                motion->distances.push_back(motion->distances.back() + segment);
            }
            position = motion->points.front();
        }

        std::vector<Tri> faces = src.faces;
        if (src.autoOrient)
            makeOutward(src.vertices, faces);

        // Мировая точка равна X * x + Y * y + Z * z + position, где X, Y, Z -- преобразованные локальные оси
        const float pitch = src.rotationDeg.x;
        const float yaw = src.rotationDeg.y;
        const float roll = src.rotationDeg.z;
        const Vec3 axisX = rotateYawPitchRoll({src.scale.x, 0.0f, 0.0f}, pitch, yaw, roll);
        const Vec3 axisY = rotateYawPitchRoll({0.0f, src.scale.y, 0.0f}, pitch, yaw, roll);
        const Vec3 axisZ = rotateYawPitchRoll({0.0f, 0.0f, src.scale.z}, pitch, yaw, roll);
        const Vec3 triangleOrigin = motion ? Vec3{} : position;
        auto transformVertex = [&](const Vec3& p) {
            return add(add(add(mul(axisX, p.x), mul(axisY, p.y)), mul(axisZ, p.z)), triangleOrigin);
        };

        const int objectIndex = static_cast<int>(out.materials.size());
        out.materials.push_back(packMaterial(src.material));

        if (src.lightIntensity > 0.0f) {
            GpuLight light{};
            light.position = {position.x, position.y, position.z, src.lightRadius};
            light.color = {src.lightColor.x * src.lightIntensity, src.lightColor.y * src.lightIntensity,
                           src.lightColor.z * src.lightIntensity, 0.0f};
            light.info.x = objectIndex;
            if (motion)
                motion->lightIndex = out.lights.size();
            out.lights.push_back(light);
        }

        for (const Tri& tri : faces) {
            const Vec3 a = transformVertex(src.vertices[tri.a]);
            const Vec3 b = transformVertex(src.vertices[tri.b]);
            const Vec3 c = transformVertex(src.vertices[tri.c]);

            // Отбрасываем грани нулевой площади
            const Vec3 n = cross(sub(b, a), sub(c, a));
            if (dot(n, n) < 1e-12f)
                continue;

            GpuWorldTri world{};
            world.v0 = {a.x, a.y, a.z, 0.0f};
            world.v1 = {b.x, b.y, b.z, 0.0f};
            world.v2 = {c.x, c.y, c.z, 0.0f};
            world.info.x = objectIndex;
            if (motion)
                motion->relativeTriangles.push_back(world);
            out.triangles.push_back(motion ? translateTriangle(world, position) : world);
        }
    }

    out.bvh = buildBvh(out.triangles);
    return out;
}

void animateGeometry(PackedGeometry& geometry, double elapsedSeconds) {
    bool hasMovingTriangles = false;
    for (const AnimatedObject& motion : geometry.animatedObjects) {
        const Vec3 position = motionPosition(motion, elapsedSeconds);
        for (std::size_t i = 0; i < motion.relativeTriangles.size(); ++i)
            geometry.triangles[motion.firstTriangle + i] = translateTriangle(motion.relativeTriangles[i], position);
        hasMovingTriangles |= !motion.relativeTriangles.empty();

        if (motion.lightIndex) {
            GpuFloat4& lightPosition = geometry.lights[*motion.lightIndex].position;
            lightPosition = {position.x, position.y, position.z, lightPosition.w};
        }
    }
    if (hasMovingTriangles)
        refitBvh(geometry.bvh, geometry.triangles);
}

GpuSceneParams packSceneParams(const Scene& scene, const PackedGeometry& geometry) {
    GpuSceneParams out{};

    Vec3 dir = scene.light.direction;
    if (length(dir) < 1e-6f)
        dir = {0.0f, 1.0f, 0.0f};   // Нулевое направление заменяем светом сверху
    dir = normalize(dir);
    out.lightDir = {dir.x, dir.y, dir.z, scene.render.shadows ? 1.0f : 0.0f};

    const float k = scene.light.intensity;
    out.lightColor = {scene.light.color.x * k, scene.light.color.y * k, scene.light.color.z * k, 0.0f};
    out.skyTop = {scene.render.skyTop.x, scene.render.skyTop.y, scene.render.skyTop.z, 0.0f};
    out.skyBottom = {scene.render.skyBottom.x, scene.render.skyBottom.y, scene.render.skyBottom.z, 0.0f};
    // Для GGX передаём alpha^2, где alpha = max(roughness^2, 0.01)
    const float glareAlpha = std::max(scene.render.glareRoughness * scene.render.glareRoughness, 0.01f);
    const float glareAlpha2 = glareAlpha * glareAlpha;
    out.misc = {scene.render.ambient, scene.render.sunBrightness, scene.render.glare, glareAlpha2};

    // По умолчанию диск солнца совпадает с направлением света
    Vec3 sky = scene.render.sunDirection ? *scene.render.sunDirection : dir;
    sky = normalize(sky);
    const float cosRadius = scene.render.sunSize > 0.0f ? std::cos(deg2rad(scene.render.sunSize)) : 2.0f;
    out.sunDisk = {sky.x, sky.y, sky.z, cosRadius};

    out.counts.x = std::min(std::max(scene.render.maxDepth, 0), 6);
    out.counts.y = static_cast<int>(geometry.triangles.size());
    out.counts.z = static_cast<int>(geometry.bvh.nodes.size());
    out.counts.w = static_cast<int>(geometry.lights.size());

    // Для мягких теней передаём число лучей и тангенс углового радиуса солнца
    out.shadow.x = std::min(std::max(scene.render.shadowSamples, 1), 256);
    out.sunSoft.x = std::tan(deg2rad(std::min(std::max(scene.light.radiusDeg, 0.0f), 30.0f)));
    return out;
}

PackedTerrain packTerrain(const TerrainData& terrain) {
    PackedTerrain out;
    const size_t verts = static_cast<size_t>(terrain.resolution) + 1;
    const bool valid = terrain.enabled && terrain.resolution > 0 && terrain.heights.size() == verts * verts;

    if (!valid) {
        out.heights.assign(1, 0.0f);   // OpenCL требует непустой буфер
        return out;
    }

    const float cell = terrain.size / static_cast<float>(terrain.resolution);
    out.params.bounds = {-0.5f * terrain.size, -0.5f * terrain.size, cell, terrain.tileSize};
    out.params.cells = {terrain.resolution, terrain.resolution, 1, 0};
    out.params.heightRange = {terrain.minHeight, terrain.maxHeight, terrain.gridWidth, terrain.axisLength};
    out.params.tileLight = {terrain.tileLight.x, terrain.tileLight.y, terrain.tileLight.z, 1.0f};
    out.params.tileDark = {terrain.tileDark.x, terrain.tileDark.y, terrain.tileDark.z, 1.0f};
    out.params.gridColor = {terrain.gridColor.x, terrain.gridColor.y, terrain.gridColor.z, 1.0f};
    out.params.material = {terrain.material.metallic, terrain.material.roughness, terrain.material.ior, 0.0f};
    out.heights = terrain.heights;

    return out;
}
