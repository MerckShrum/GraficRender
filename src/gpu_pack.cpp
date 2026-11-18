/**
 * @file gpu_pack.cpp
 * @brief Реализация упаковки данных для GPU.
 */
#include "GraficRender/gpu_pack.h"
#include "GraficRender/math3d.h"

#include <utility>

namespace {

/**
 * @brief Выравнивает обход граней наружу от центра фигуры.
 *
 * Если нормаль грани смотрит от центра внутрь — меняет местами две вершины (работает только для выпуклых)
 * Включается ключом auto_orient в сцене.
 *
 * @param vertices Вершины объекта.
 * @param[in,out] faces Грани объекта; у части из них меняется порядок вершин.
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

PackedGeometry packGeometry(const Scene& scene) {
    PackedGeometry out;

    for (const SceneObject& src : scene.objects) {
        std::vector<Tri> faces = src.faces;
        if (src.autoOrient)
            makeOutward(src.vertices, faces);

        // Локальные оси объекта, отмасштабированные и повернутые (чтобы в ядре было всего 3 умножения на вершину)
        const float pitch = src.rotationDeg.x;
        const float yaw = src.rotationDeg.y;
        const float roll = src.rotationDeg.z;
        const Vec3 axisX = rotateYawPitchRoll({src.scale.x, 0.0f, 0.0f}, pitch, yaw, roll);
        const Vec3 axisY = rotateYawPitchRoll({0.0f, src.scale.y, 0.0f}, pitch, yaw, roll);
        const Vec3 axisZ = rotateYawPitchRoll({0.0f, 0.0f, src.scale.z}, pitch, yaw, roll);

        GpuObject obj{};
        obj.axisX = {axisX.x, axisX.y, axisX.z, 0.0f};
        obj.axisY = {axisY.x, axisY.y, axisY.z, 0.0f};
        obj.axisZ = {axisZ.x, axisZ.y, axisZ.z, 0.0f};
        obj.position = {src.position.x, src.position.y, src.position.z, 0.0f};
        obj.color = {src.color.x, src.color.y, src.color.z, 1.0f};
        obj.ranges.x = static_cast<int>(out.vertices.size());
        obj.ranges.y = static_cast<int>(src.vertices.size());
        obj.ranges.z = static_cast<int>(out.faces.size());
        obj.ranges.w = static_cast<int>(faces.size());

        const int objectIndex = static_cast<int>(out.objects.size());
        for (const Vec3& v : src.vertices)
            out.vertices.push_back({v.x, v.y, v.z, 0.0f});
        for (const Tri& tri : faces)
            out.faces.push_back({tri.a, tri.b, tri.c, objectIndex});
        out.objects.push_back(obj);
    }
    return out;
}

PackedTerrain packTerrain(const TerrainData& terrain) {
    PackedTerrain out;
    const size_t verts = static_cast<size_t>(terrain.resolution) + 1;
    const bool valid = terrain.enabled && terrain.resolution > 0 && terrain.heights.size() == verts * verts;

    if (!valid) {
        out.heights.assign(1, 0.0f);   // костыль
        return out;
    }

    const float cell = terrain.size / static_cast<float>(terrain.resolution);
    out.params.bounds = {-0.5f * terrain.size, -0.5f * terrain.size, cell, terrain.tileSize};
    out.params.cells = {terrain.resolution, terrain.resolution, 1, 0};
    out.params.heightRange = {terrain.minHeight, terrain.maxHeight, terrain.gridWidth, terrain.axisLength};
    out.params.tileLight = {terrain.tileLight.x, terrain.tileLight.y, terrain.tileLight.z, 1.0f};
    out.params.tileDark = {terrain.tileDark.x, terrain.tileDark.y, terrain.tileDark.z, 1.0f};
    out.params.gridColor = {terrain.gridColor.x, terrain.gridColor.y, terrain.gridColor.z, 1.0f};
    out.heights = terrain.heights;

    return out;
}
