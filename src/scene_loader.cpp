/**
 * @file scene_loader.cpp
 * @brief Реализация чтения .gscene.
 */
#include "GraficRender/scene_loader.h"
#include "GraficRender/terrain.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

/**
 * @brief Убирает пробелы и переводы строк по краям.
 * @param s Сырая строка.
 * @return Приготовленная строка.
 */
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

/**
 * @brief Исключение с сообщением об ошибке парсинга и номером строки.
 * @param lineNo  Номер строки файла.
 * @param message Ошибка.
 * @note Исключение перехватывает loadScene() и превращает в текст error.
 */
[[noreturn]] void fail(int lineNo, const std::string& message) {
    throw std::runtime_error("line " + std::to_string(lineNo) + ": " + message);
}

/**
 * @brief Разбирает вектор x y z.
 * @param s      Текст значения.
 * @param lineNo Номер строки.
 * @return Разобранный вектор.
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
 * @brief Разбирает число с плавающей точкой; весь текст должен быть числом.
 * @param s      Текст значения.
 * @param lineNo Номер строки.
 * @return Значение.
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
 * @brief Разбирает целое число; весь текст должен быть числом.
 * @param s      Текст значения.
 * @param lineNo Номер строки.
 * @return Значение.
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
 * @brief Читает вершины, рёбра или грани из count строк .
 * @tparam Fn Функция вида void(std::istringstream&), парсящая одну строку.
 * @param file      Открытый файл сцены (позиция — сразу после заголовка блока).
 * @param count     Сколько строк читать.
 * @param[in,out] lineNo Номер текущей строки.
 * @param what      Название блока для сообщений об ошибках.
 * @param parseLine Разбор одной строки.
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
 * @brief Проверяет, что индексы граней и рёбер указывают на существующие вершины.
 *
 * @param obj Проверяемый объект.
 * @throws std::runtime_error при неверном индексе.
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
 * @brief Проверяет допустимость параметров (размер, разрешение, размер плитки) террейна.
 * @param t Параметры террейна.
 * @throws std::runtime_error при недопустимом значении.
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
 * @brief Парсинг сцены: секции, ключи, блоки данных, проверки, генерация рельефа.
 * @param path Путь к файлу.
 * @param[out] scene Заполняемая сцена.
 * @throws std::runtime_error при любой ошибке (loadScene() превратит её в сообщение).
 */
void parseScene(const std::string& path, Scene& scene) {
    std::ifstream file(path);
    if (!file.is_open())
        throw std::runtime_error("Could not open scene file: " + path);

    enum class Section {None, Camera, Terrain, Object};
    Section section = Section::None;
    SceneObject* currentObject = nullptr;

    std::string rawLine;
    int lineNo = 0;

    while (std::getline(file, rawLine)) {
        ++lineNo;
        std::string line = trim(rawLine);
        // Комментарий — всё после '#', в том числе в конце строки с ключом.
        const size_t hash = line.find('#');
        if (hash != std::string::npos)
            line = trim(line.substr(0, hash));
        if (line.empty())
            continue;

        if (line.front() == '[' && line.back() == ']') {
            std::string name = trim(line.substr(1, line.size() - 2));
            std::transform(name.begin(), name.end(), name.begin(), ::tolower);
            if (name == "camera") {
                section = Section::Camera;
                currentObject = nullptr;
            } else if (name == "terrain") {
                // Секция [terrain] включает террейн; все ключи необязательны.
                section = Section::Terrain;
                currentObject = nullptr;
                scene.terrain.enabled = true;
            } else if (name == "object") {
                section = Section::Object;
                scene.objects.emplace_back();
                currentObject = &scene.objects.back();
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

        if (key == "vertices" || key == "edges" || key == "faces") {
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
            } else if (key == "edges") {
                // Рёбра зарезервированы под каркасный режим: читаем и проверяем, но не рисуем.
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
            else std::cerr << "Scene warning, line " << lineNo << ": unknown terrain key '" << key << "'" << std::endl;
        } else if (section == Section::Object && currentObject) {
            if (key == "name")
                currentObject->name = value;
            else if (key == "position")
                currentObject->position = parseVec3(value, lineNo);
            else if (key == "rotation")
                currentObject->rotationDeg = parseVec3(value, lineNo);
            else if (key == "scale")
                currentObject->scale = parseVec3(value, lineNo);
            else if (key == "color")
                currentObject->color = parseVec3(value, lineNo);
            else if (key == "on_terrain")
                currentObject->onTerrain = (value == "1" || value == "true");
            else if (key == "auto_orient")
                currentObject->autoOrient = (value == "1" || value == "true");
            else std::cerr << "Scene warning, line " << lineNo << ": unknown object key '" << key << "'" << std::endl;
        } else {
            fail(lineNo, "key '" + key + "' outside of any section");
        }
    }

    for (const SceneObject& obj : scene.objects)
        validateObject(obj);
    if (scene.terrain.enabled)
        validateTerrain(scene.terrain);

    // Террейн генерируется в конце
    buildTerrain(scene.terrain);
    snapObjectsToTerrain(scene);
}

} // namespace

// Документация — в scene_loader.h.
bool loadScene(const std::string& path, Scene& scene, std::string& error) {
    try {
        parseScene(path, scene);
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}
