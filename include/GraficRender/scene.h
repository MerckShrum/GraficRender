/**
 * @file scene.h
 * @brief Данные сцены на CPU
 */
#ifndef GRAFICRENDER_SCENE_H
#define GRAFICRENDER_SCENE_H

#include "math3d.h"
#include <optional>
#include <string>
#include <vector>
#include <utility>

/** @brief Камера: положение, ориентация и угол обзора */
struct CameraData {
    Vec3 position;             ///< Положение в мире
    Vec3 rotationDeg;          ///< (pitch, yaw, roll) в градусах
    float fovDeg = 60.0f;      ///< Вертикальный угол обзора, градусы
};

/**
 * @brief Грань с внешней нормалью cross(b - a, c - a)
 */
struct Tri {
    int a = 0, b = 0, c = 0;
};

/**
 * @brief Материал metallic-roughness с прозрачностью для диэлектриков
 */
struct Material {
    Vec3 color{0.8f, 0.8f, 0.8f};  ///< Базовый цвет в sRGB (0..1)
    float metallic = 0.0f;         ///< 0 -- диэлектрик (пластик, камень), 1 -- металл
    float roughness = 0.8f;        ///< 0 -- зеркальная гладкость, 1 -- полностью матовая
    float transparency = 0.0f;     ///< 0 -- непрозрачный, 1 -- прозрачный (стекло)
    float ior = 1.5f;              ///< Показатель преломления (1 -- без преломления)
    Vec3 emission{0.0f, 0.0f, 0.0f};  ///< Линейное свечение, может превышать 1
};

/** @brief Максимум точечных источников света */
constexpr int kMaxPointLights = 8;

/** @brief Направленный свет солнца */
struct LightData {
    Vec3 direction{0.45f, 0.85f, -0.25f};  ///< Направление к источнику
    Vec3 color{1.0f, 1.0f, 1.0f};          ///< Цвет света (0..1)
    float intensity = 1.0f;                ///< Множитель цвета света
    /// Угловой радиус солнца для мягких теней в градусах (0..30)
    float radiusDeg = 2.0f;
};

/** @brief Настройки трассировки лучей и окружения */
struct RenderSettings {
    int maxDepth = 4;            ///< Максимум отражений/преломлений вдоль одного луча (0..6)
    bool shadows = true;         ///< Включает теневые лучи
    /// Число теневых лучей на источник (1..256)
    int shadowSamples = 16;
    float ambient = 0.18f;       ///< Яркость рассеянной подсветки
    Vec3 skyTop{0.16f, 0.20f, 0.28f};     ///< Цвет неба в зените (sRGB)
    Vec3 skyBottom{0.05f, 0.06f, 0.08f};  ///< Цвет неба у горизонта и ниже (sRGB)
    /// Направление на диск солнца, по умолчанию совпадает с направлением на свет
    std::optional<Vec3> sunDirection;
    float sunSize = 2.5f;        ///< Угловой радиус диска солнца в градусах (0 -- солнца на небе нет, 0..30)
    float glare = 1.0f;          ///< Множитель ослепления вокруг прямо видимого света (0 -- выключить)
    /// Шероховатость блума (0..1) задаёт ширину блика
    float glareRoughness = 0.0f;
    float sunBrightness = 6.0f;  ///< HDR-множитель яркости диска
};

/** @brief Сетка с материалом и преобразованием в мировые координаты */
struct SceneObject {
    std::string name;                           ///< Имя (для сообщений об ошибках)
    Vec3 position;                              ///< Положение в мире
    Vec3 rotationDeg;                           ///< (pitch, yaw, roll), градусы
    Vec3 scale{1.0f, 1.0f, 1.0f};               ///< Масштаб по локальным осям
    Material material;                          ///< Материал всех граней объекта
    /// При true position.y задаёт смещение над террейном
    bool onTerrain = false;
    /// При true ориентирует грани замкнутого выпуклого тела наружу
    bool autoOrient = false;
    /// Положительная мощность делает объект точечным источником в position
    float lightIntensity = 0.0f;
    /// Радиус светящейся области для мягких теней (0 -- точка)
    float lightRadius = 0.15f;
    Vec3 lightColor{1.0f, 1.0f, 1.0f}; ///< Цвет света этого объекта (0..1)
    std::vector<Vec3> vertices;                 ///< Вершины в локальных координатах
    std::vector<std::pair<int, int>> edges;     ///< Рёбра для каркасного режима
    std::vector<Tri> faces;                     ///< Грани
    std::vector<Vec3> motionPoints;             ///< Маршрут туда и обратно от первой точки
    std::optional<float> motionSpeed;           ///< Мировые единицы в секунду, по умолчанию 1
};

/**
 * @brief Квадратная карта высот в плоскости XZ с центром в начале координат
 */
struct TerrainData {
    bool enabled = false;       ///< Есть ли в сцене секция [terrain]

    // Геометрия
    float size = 80.0f;         ///< Сторона квадрата в мировых единицах
    int resolution = 160;       ///< Число клеток на сторону
    float heightScale = 3.5f;   ///< Максимальная амплитуда холмов
    float frequency = 0.05f;    ///< Частота шума: больше -- мельче холмы
    int seed = 7;               ///< Зерно генератора рельефа
    float flatRadius = 6.0f;    ///< Радиус плоской площадки
    float fadeRadius = 18.0f;   ///< На этом расстоянии рельеф достигает полной высоты

    // Внешний вид
    float tileSize = 2.0f;      ///< Сторона шахматной плитки
    float gridWidth = 0.05f;    ///< Толщина линий сетки между плитками
    float axisLength = 6.0f;    ///< Высота вертикальной оси Y
    Vec3 tileLight{0.62f, 0.62f, 0.62f};  ///< Цвет светлых плиток
    Vec3 tileDark{0.42f, 0.42f, 0.42f};   ///< Цвет темных плиток
    Vec3 gridColor{0.20f, 0.20f, 0.20f};  ///< Цвет линий сетки
    /// Материал земли использует metallic, roughness и ior, а цвет берётся из плиток
    Material material;

    // Результат buildTerrain
    std::vector<float> heights; ///< (resolution+1)^2 высот, строка = фиксированный z
    float minHeight = 0.0f;     ///< Минимум по карте высот
    float maxHeight = 0.0f;     ///< Максимум по карте высот
};

/** @brief Сцена */
struct Scene {
    CameraData camera;
    TerrainData terrain;             ///< Террейн при enabled
    LightData light;
    RenderSettings render;
    std::vector<SceneObject> objects;
};

#endif // GRAFICRENDER_SCENE_H
