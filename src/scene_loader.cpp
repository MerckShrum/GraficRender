/**
 * @file scene_loader.cpp
 * @brief Реализация чтения .gscene
 */
#include "GraficRender/scene_loader.h"
#include "GraficRender/terrain.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace {

/**
 * @brief Убирает пробелы и переводы строк по краям
 * @param s Сырая строка
 * @return Приготовленная строка
 */
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

/**
 * @brief Ошибка разбора с номером строки
 * @param lineNo  Номер строки файла
 * @param message Ошибка
 * @note Исключение перехватывает loadScene() и превращает в текст error
 */
[[noreturn]] void fail(int lineNo, const std::string& message) {
    throw std::runtime_error("line " + std::to_string(lineNo) + ": " + message);
}

/**
 * @brief Разбирает вектор x y z
 * @param s      Текст значения
 * @param lineNo Номер строки
 * @return Разобранный вектор
 */
Vec3 parseVec3(const std::string& s, int lineNo) {
    std::istringstream iss(s);
    Vec3 v;
    std::string extra;
    if (!(iss >> v.x >> v.y >> v.z) || (iss >> extra))
        fail(lineNo, "expected three numbers, got '" + s + "'");

    return v;
}

/**
 * @brief Разбирает число с плавающей точкой; весь текст должен быть числом
 * @param s      Текст значения
 * @param lineNo Номер строки
 * @return Значение
 */
float parseFloat(const std::string& s, int lineNo) {
    size_t used = 0;
    float value = 0.0f;
    try {
        value = std::stof(s, &used);
    } catch (const std::exception&) {
        fail(lineNo, "expected a number, got '" + s + "'");
    }
    if (used != s.size())
        fail(lineNo, "expected a number, got '" + s + "'");
    return value;
}

/**
 * @brief Разбирает целое число; весь текст должен быть числом
 * @param s      Текст значения
 * @param lineNo Номер строки
 * @return Значение
 */
int parseInt(const std::string& s, int lineNo) {
    size_t used = 0;
    int value = 0;
    try {
        value = std::stoi(s, &used);
    } catch (const std::exception&) {
        fail(lineNo, "expected an integer, got '" + s + "'");
    }
    if (used != s.size())
        fail(lineNo, "expected an integer, got '" + s + "'");
    return value;
}

/**
 * @brief Разбирает флаг из 0, 1, false или true
 * @param s      Текст значения
 * @param lineNo Номер строки
 * @return Значение флага
 */
bool parseBool(const std::string& s, int lineNo) {
    if (s == "1" || s == "true") return true;
    if (s == "0" || s == "false") return false;
    fail(lineNo, "expected 0/1 or true/false, got '" + s + "'");
    return false;
}

/**
 * @brief Читает блок вершин, рёбер или граней
 * @tparam Fn Функция вида void(std::istringstream&), парсящая одну строку
 * @param file      Открытый файл сцены (позиция -- сразу после заголовка блока)
 * @param count     Сколько строк читать
 * @param[in,out] lineNo Номер текущей строки
 * @param what      Название блока для сообщений об ошибках
 * @param parseLine Разбор одной строки
 */
template <typename Fn>
void readBlock(std::ifstream& file, int count, int& lineNo, const char* what, Fn parseLine) {
    if (count < 0) fail(lineNo, std::string("negative count of ") + what);
    for (int i = 0; i < count; ++i) {
        std::string raw;
        if (!std::getline(file, raw)) fail(lineNo, std::string("unexpected EOF while reading ") + what);
        ++lineNo;
        std::istringstream iss(trim(raw));
        parseLine(iss);
    }
}

/**
 * @brief Проверяет, что индексы граней и рёбер указывают на существующие вершины
 * @param obj Проверяемый объект
 * @throws std::runtime_error при неверном индексе
 */
void validateObject(const SceneObject& obj) {
    const int vertexCount = static_cast<int>(obj.vertices.size());
    auto bad = [&](int index) { return index < 0 || index >= vertexCount; };
    for (const Tri& tri : obj.faces) {
        if (bad(tri.a) || bad(tri.b) || bad(tri.c)) {
            throw std::runtime_error("object '" + obj.name + "': face " + std::to_string(tri.a) + " " +
                                     std::to_string(tri.b) + " " + std::to_string(tri.c) +
                                     " refers to a missing vertex (vertices: " + std::to_string(vertexCount) + ")");
        }
    }
    for (const auto& edge : obj.edges) {
        if (bad(edge.first) || bad(edge.second)) {
            throw std::runtime_error("object '" + obj.name + "': edge " + std::to_string(edge.first) + " " +
                                     std::to_string(edge.second) + " refers to a missing vertex");
        }
    }
}

/**
 * @brief Применяет общий ключ материала для [material], [object] и [terrain]
 * @param[in,out] m Материал
 * @param key       Ключ (в нижнем регистре)
 * @param value     Текст значения
 * @param lineNo    Номер строки (для сообщений об ошибках)
 * @return true, если ключ относится к материалу и применен; false -- ключ чужой
 */
bool applyMaterialKey(Material& m, const std::string& key, const std::string& value, int lineNo) {
    if (key == "color")
        m.color = parseVec3(value, lineNo);
    else if (key == "metallic")
        m.metallic = parseFloat(value, lineNo);
    else if (key == "roughness")
        m.roughness = parseFloat(value, lineNo);
    else if (key == "transparency")
        m.transparency = parseFloat(value, lineNo);
    else if (key == "ior")
        m.ior = parseFloat(value, lineNo);
    else if (key == "emission")
        m.emission = parseVec3(value, lineNo);
    else
        return false;
    return true;
}

/**
 * @brief Проверяет диапазоны параметров материала
 * @param m     Материал
 * @param owner Чей это материал (для сообщения об ошибке), например "object 'cube'"
 * @throws std::runtime_error, если параметр вне допустимых границ
 */
void validateMaterial(const Material& m, const std::string& owner) {
    auto unit = [&](float v, const char* name) {
        if (v < 0.0f || v > 1.0f)
            throw std::runtime_error(owner + ": " + name + " must be in 0..1");
    };
    unit(m.metallic, "metallic");
    unit(m.roughness, "roughness");
    unit(m.transparency, "transparency");
    if (m.ior < 1.0f || m.ior > 5.0f)
        throw std::runtime_error(owner + ": ior must be in 1..5");
    if (m.emission.x < 0.0f || m.emission.y < 0.0f || m.emission.z < 0.0f)
        throw std::runtime_error(owner + ": emission must be >= 0");
}

/**
 * @brief Проверяет свет и настройки трассировки
 * @param scene Сцена
 * @throws std::runtime_error при недопустимом значении
 */
void validateRender(const Scene& scene) {
    if (scene.light.intensity < 0.0f)
        throw std::runtime_error("light: intensity must be >= 0");
    if (scene.light.radiusDeg < 0.0f || scene.light.radiusDeg > 30.0f)
        throw std::runtime_error("light: radius must be in 0..30");
    if (scene.render.shadowSamples < 1 || scene.render.shadowSamples > 256)
        throw std::runtime_error("render: shadow_samples must be in 1..256");
    if (scene.render.ambient < 0.0f)
        throw std::runtime_error("render: ambient must be >= 0");
    if (scene.render.glare < 0.0f)
        throw std::runtime_error("render: glare must be >= 0");
    if (scene.render.glareRoughness < 0.0f || scene.render.glareRoughness > 1.0f)
        throw std::runtime_error("render: glare_roughness must be in 0..1");
    if (scene.render.sunSize < 0.0f || scene.render.sunSize > 30.0f)
        throw std::runtime_error("render: sun_size must be in 0..30");
    if (scene.render.sunBrightness < 0.0f)
        throw std::runtime_error("render: sun_brightness must be >= 0");
    if (scene.render.sunDirection && length(*scene.render.sunDirection) < 1e-6f)
        throw std::runtime_error("render: sun_direction must not be zero");
    if (scene.render.maxDepth < 0 || scene.render.maxDepth > 6)
        throw std::runtime_error("render: max_depth must be in 0..6");
}

/**
 * @brief Проверяет допустимость параметров (размер, разрешение, размер плитки) террейна
 * @param t Параметры террейна
 * @throws std::runtime_error при недопустимом значении
 */
void validateTerrain(const TerrainData& t) {
    if (t.size <= 0.0f)
        throw std::runtime_error("terrain: size must be > 0");
    if (t.resolution < 1 || t.resolution > 4096)
        throw std::runtime_error("terrain: resolution must be in 1..4096");
    if (t.tileSize <= 0.0f)
        throw std::runtime_error("terrain: tile_size must be > 0");
    if (t.gridWidth < 0.0f)
        throw std::runtime_error("terrain: grid_width must be >= 0");
}

/**
 * @brief Парсинг сцены: секции, ключи, блоки данных, проверки, генерация рельефа
 * @param path Путь к файлу
 * @param[out] scene Заполняемая сцена
 * @throws std::runtime_error при любой ошибке (loadScene() превратит её в сообщение)
 */
void parseScene(const std::string& path, Scene& scene) {
    std::ifstream file(path);
    if (!file.is_open())
        throw std::runtime_error("Could not open scene file: " + path);

    enum class Section {None, Camera, Terrain, Object, Light, Render, Material};
    Section section = Section::None;
    SceneObject* currentObject = nullptr;

    // Именованный материал сохраняется в конце секции
    std::map<std::string, Material> library;
    Material pending;
    std::string pendingName;
    int pendingLine = 0;
    auto commitMaterial = [&]() {
        if (section != Section::Material)
            return;
        if (pendingName.empty())
            fail(pendingLine, "[material] needs a 'name'");
        validateMaterial(pending, "material '" + pendingName + "'");
        library[pendingName] = pending;
    };
    // Ключ material копирует именованный материал в объект или террейн
    auto lookupMaterial = [&](const std::string& name, int lineNo) -> const Material& {
        auto it = library.find(name);
        if (it == library.end())
            fail(lineNo, "unknown material '" + name + "' (define [material] before using it)");
        return it->second;
    };

    std::string rawLine;
    int lineNo = 0;

    while (std::getline(file, rawLine)) {
        ++lineNo;
        std::string line = trim(rawLine);
        // Всё после '#' считается комментарием
        const size_t hash = line.find('#');
        if (hash != std::string::npos)
            line = trim(line.substr(0, hash));
        if (line.empty())
            continue;

        if (line.front() == '[' && line.back() == ']') {
            std::string name = trim(line.substr(1, line.size() - 2));
            std::transform(name.begin(), name.end(), name.begin(), ::tolower);
            commitMaterial();
            if (name == "camera") {
                section = Section::Camera;
                currentObject = nullptr;
            } else if (name == "terrain") {
                // Секция [terrain] включает террейн даже без параметров
                section = Section::Terrain;
                currentObject = nullptr;
                scene.terrain.enabled = true;
            } else if (name == "object") {
                section = Section::Object;
                scene.objects.emplace_back();
                currentObject = &scene.objects.back();
            } else if (name == "light") {
                section = Section::Light;
                currentObject = nullptr;
            } else if (name == "render") {
                section = Section::Render;
                currentObject = nullptr;
            } else if (name == "material") {
                section = Section::Material;
                currentObject = nullptr;
                pending = Material{};
                pendingName.clear();
                pendingLine = lineNo;
            } else {
                fail(lineNo, "unknown section [" + name + "]");
            }
            continue;
        }

        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            fail(lineNo, "expected 'key = value'");

        std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        std::transform(key.begin(), key.end(), key.begin(), ::tolower);

        if (key == "vertices" || key == "edges" || key == "faces" || key == "motion_points") {
            if (!currentObject)
                fail(lineNo, "'" + key + "' outside of [object]");
            const int count = parseInt(value, lineNo);
            if (key == "vertices") {
                currentObject->vertices.reserve(static_cast<size_t>(std::max(count, 0)));
                readBlock(file, count, lineNo, "vertices", [&](std::istringstream& iss) {
                    Vec3 v;
                    std::string extra;
                    if (!(iss >> v.x >> v.y >> v.z) || (iss >> extra))
                        fail(lineNo, "bad vertex line");
                    currentObject->vertices.push_back(v);
                });
            } else if (key == "motion_points") {
                auto& points = currentObject->motionPoints;
                if (!points.empty())
                    fail(lineNo, "duplicate motion_points block");
                if (count < 2)
                    fail(lineNo, "motion_points needs at least two points");
                readBlock(file, count, lineNo, "motion points", [&](std::istringstream& iss) {
                    Vec3 point;
                    std::string extra;
                    if (!(iss >> point.x >> point.y >> point.z) || (iss >> extra) ||
                        !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
                        fail(lineNo, "expected three finite coordinates for a motion point");
                    points.push_back(point);
                });
                const Vec3 first = points.front();
                if (std::none_of(points.begin() + 1, points.end(), [&](const Vec3& p) {
                        return p.x != first.x || p.y != first.y || p.z != first.z;
                    }))
                    fail(lineNo, "motion_points needs at least two distinct points");
            } else if (key == "edges") {
                // Рёбра проверяются и сохраняются для каркасного режима
                readBlock(file, count, lineNo, "edges", [&](std::istringstream& iss) {
                    int a, b;
                    if (!(iss >> a >> b))
                        fail(lineNo, "bad edge line");
                    currentObject->edges.emplace_back(a, b);
                });
            } else {
                currentObject->faces.reserve(static_cast<size_t>(std::max(count, 0)));
                readBlock(file, count, lineNo, "faces", [&](std::istringstream& iss) {
                    Tri tri;
                    if (!(iss >> tri.a >> tri.b >> tri.c))
                        fail(lineNo, "bad face line");
                    currentObject->faces.push_back(tri);
                });
            }
        } else if (section == Section::Camera) {
            if (key == "position")
                scene.camera.position = parseVec3(value, lineNo);
            else if (key == "rotation")
                scene.camera.rotationDeg = parseVec3(value, lineNo);
            else if (key == "fov")
                scene.camera.fovDeg = parseFloat(value, lineNo);
            else
                std::cerr << "Scene warning, line " << lineNo << ": unknown camera key '" << key << "'" << std::endl;
        } else if (section == Section::Terrain) {
            TerrainData& t = scene.terrain;
            if (key == "size")
                t.size = parseFloat(value, lineNo);
            else if (key == "resolution")
                t.resolution = parseInt(value, lineNo);
            else if (key == "height")
                t.heightScale = parseFloat(value, lineNo);
            else if (key == "frequency")
                t.frequency = parseFloat(value, lineNo);
            else if (key == "seed")
                t.seed = parseInt(value, lineNo);
            else if (key == "flat_radius")
                t.flatRadius = parseFloat(value, lineNo);
            else if (key == "fade_radius")
                t.fadeRadius = parseFloat(value, lineNo);
            else if (key == "tile_size")
                t.tileSize = parseFloat(value, lineNo);
            else if (key == "grid_width")
                t.gridWidth = parseFloat(value, lineNo);
            else if (key == "axis_length")
                t.axisLength = parseFloat(value, lineNo);
            else if (key == "tile_light")
                t.tileLight = parseVec3(value, lineNo);
            else if (key == "tile_dark")
                t.tileDark = parseVec3(value, lineNo);
            else if (key == "grid_color")
                t.gridColor = parseVec3(value, lineNo);
            else if (key == "material")
                t.material = lookupMaterial(value, lineNo);
            else if (!applyMaterialKey(t.material, key, value, lineNo))
                std::cerr << "Scene warning, line " << lineNo << ": unknown terrain key '" << key << "'" << std::endl;
        } else if (section == Section::Object && currentObject) {
            if (key == "name")
                currentObject->name = value;
            else if (key == "position")
                currentObject->position = parseVec3(value, lineNo);
            else if (key == "rotation")
                currentObject->rotationDeg = parseVec3(value, lineNo);
            else if (key == "scale")
                currentObject->scale = parseVec3(value, lineNo);
            else if (key == "material")
                currentObject->material = lookupMaterial(value, lineNo);
            else if (key == "light_intensity")
                currentObject->lightIntensity = parseFloat(value, lineNo);
            else if (key == "light_color")
                currentObject->lightColor = parseVec3(value, lineNo);
            else if (key == "light_radius")
                currentObject->lightRadius = parseFloat(value, lineNo);
            else if (key == "motion_speed") {
                const float speed = parseFloat(value, lineNo);
                if (!std::isfinite(speed) || speed <= 0.0f)
                    fail(lineNo, "motion_speed must be finite and > 0");
                currentObject->motionSpeed = speed;
            }
            else if (key == "on_terrain")
                currentObject->onTerrain = parseBool(value, lineNo);
            else if (key == "auto_orient")
                currentObject->autoOrient = parseBool(value, lineNo);
            else if (!applyMaterialKey(currentObject->material, key, value, lineNo))
                std::cerr << "Scene warning, line " << lineNo << ": unknown object key '" << key << "'" << std::endl;
        } else if (section == Section::Light) {
            if (key == "direction")
                scene.light.direction = parseVec3(value, lineNo);
            else if (key == "color")
                scene.light.color = parseVec3(value, lineNo);
            else if (key == "intensity")
                scene.light.intensity = parseFloat(value, lineNo);
            else if (key == "radius")
                scene.light.radiusDeg = parseFloat(value, lineNo);
            else
                std::cerr << "Scene warning, line " << lineNo << ": unknown light key '" << key << "'" << std::endl;
        } else if (section == Section::Render) {
            if (key == "max_depth")
                scene.render.maxDepth = parseInt(value, lineNo);
            else if (key == "shadows")
                scene.render.shadows = parseBool(value, lineNo);
            else if (key == "shadow_samples")
                scene.render.shadowSamples = parseInt(value, lineNo);
            else if (key == "ambient")
                scene.render.ambient = parseFloat(value, lineNo);
            else if (key == "sky_top")
                scene.render.skyTop = parseVec3(value, lineNo);
            else if (key == "sky_bottom")
                scene.render.skyBottom = parseVec3(value, lineNo);
            else if (key == "glare")
                scene.render.glare = parseFloat(value, lineNo);
            else if (key == "glare_roughness")
                scene.render.glareRoughness = parseFloat(value, lineNo);
            else if (key == "sun_direction")
                scene.render.sunDirection = parseVec3(value, lineNo);
            else if (key == "sun_size")
                scene.render.sunSize = parseFloat(value, lineNo);
            else if (key == "sun_brightness")
                scene.render.sunBrightness = parseFloat(value, lineNo);
            else
                std::cerr << "Scene warning, line " << lineNo << ": unknown render key '" << key << "'" << std::endl;
        } else if (section == Section::Material) {
            if (key == "name")
                pendingName = value;
            else if (!applyMaterialKey(pending, key, value, lineNo))
                std::cerr << "Scene warning, line " << lineNo << ": unknown material key '" << key << "'" << std::endl;
        } else {
            fail(lineNo, "key '" + key + "' outside of any section");
        }
    }

    commitMaterial();   // Сохраняем материал из последней секции
    for (const SceneObject& obj : scene.objects) {
        if (obj.motionSpeed && obj.motionPoints.empty())
            throw std::runtime_error("object '" + obj.name + "': motion_speed requires motion_points");
        validateObject(obj);
        validateMaterial(obj.material, "object '" + obj.name + "'");
    }
    if (scene.terrain.enabled) {
        validateTerrain(scene.terrain);
        validateMaterial(scene.terrain.material, "terrain");
    }
    validateRender(scene);

    // Проверка светильников и настройка свечения
    int lightCount = 0;
    for (SceneObject& obj : scene.objects) {
        if (obj.lightIntensity < 0.0f)
            throw std::runtime_error("object '" + obj.name + "': light_intensity must be >= 0");
        if (obj.lightColor.x < 0.0f || obj.lightColor.y < 0.0f || obj.lightColor.z < 0.0f)
            throw std::runtime_error("object '" + obj.name + "': light_color must be >= 0");
        if (obj.lightRadius < 0.0f)
            throw std::runtime_error("object '" + obj.name + "': light_radius must be >= 0");
        if (obj.lightIntensity <= 0.0f)
            continue;
        ++lightCount;
        // Свечение по умолчанию равно I / (pi * R^2)
        const Vec3& e = obj.material.emission;
        if (e.x == 0.0f && e.y == 0.0f && e.z == 0.0f) {
            float localRadius = 0.0f;
            for (const Vec3& v : obj.vertices)
                localRadius = std::max(localRadius, length(v));
            const float maxScale = std::max(obj.scale.x, std::max(obj.scale.y, obj.scale.z));
            const float radius = std::max(localRadius * maxScale, 0.01f);
            const float radiance = obj.lightIntensity / (3.14159265f * radius * radius);
            obj.material.emission = {obj.lightColor.x * radiance, obj.lightColor.y * radiance, obj.lightColor.z * radiance};
        }
    }
    if (lightCount > kMaxPointLights)
        throw std::runtime_error("too many light objects (" + std::to_string(lightCount) +
                                 "), maximum is " + std::to_string(kMaxPointLights));

    buildTerrain(scene.terrain);
    snapObjectsToTerrain(scene);
}

} // namespace

bool loadScene(const std::string& path, Scene& scene, std::string& error) {
    try {
        parseScene(path, scene);
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}
