/**
 * @file scene.h
 * @brief Данные сцены на стороне CPU: камера, террейн, объекты.
 *
 * Эти структуры заполняет загрузчик (scene_loader.h), а затем упаковывает в формат GPU модуль gpu_pack.h.
 */
#ifndef GRAFICRENDER_SCENE_H
#define GRAFICRENDER_SCENE_H

#include "math3d.h"
#include <string>
#include <vector>
#include <utility>

/** @brief Камера: положение, ориентация и угол обзора. */
struct CameraData {
    Vec3 position;             ///< Положение в мире.
    Vec3 rotationDeg;          ///< (pitch, yaw, roll) в градусах.
    float fovDeg = 60.0f;      ///< Вертикальный угол обзора, градусы.
};

/**
 * @brief Треугольная грань -- три индекса вершин объекта.
 *
 * Лицевая сторона -- та, куда смотрит нормаль cross(b - a, c - a) (наружу тела).
 */
struct Tri {
    int a = 0, b = 0, c = 0;
};

/** @brief Объект сцены: сетка треугольников с цветом и преобразованием в мир. */
struct SceneObject {
    std::string name;                           ///< Имя (для сообщений об ошибках).
    Vec3 position;                              ///< Положение в мире.
    Vec3 rotationDeg;                           ///< (pitch, yaw, roll), градусы.
    Vec3 scale{1.0f, 1.0f, 1.0f};               ///< Масштаб по локальным осям.
    Vec3 color{1.0f, 1.0f, 1.0f};               ///< Цвет поверхности (sRGB, 0..1).
    /// Если true, position.y -- смещение ОТ поверхности террейна: загрузчик сам поднимает
    /// объект на нужную высоту.
    bool onTerrain = false;
    /// Если true, обход граней выравнивается наружу от центра фигуры (только для выпуклых
    /// замкнутых тел). По умолчанию обход берется из файла как есть.
    bool autoOrient = false;
    std::vector<Vec3> vertices;                 ///< Вершины в локальных координатах.
    std::vector<std::pair<int, int>> edges;     ///< Ребра (зарезервировано, не рисуются).
    std::vector<Tri> faces;                     ///< Грани.
};

/**
 * @brief Террейн -- квадратная карта высот ограниченного размера.
 *
 * Лежит в плоскости XZ (Y -- вверх) и центрирован в начале координат. Это не набор
 * треугольников в списке граней: ядро трассирует карту высот напрямую, поэтому стоимость
 * почти не зависит от числа клеток.
 */
struct TerrainData {
    bool enabled = false;       ///< Есть ли в сцене секция [terrain].

    // --- Геометрия ---
    float size = 80.0f;         ///< Сторона квадрата в мировых единицах.
    int resolution = 160;       ///< Число клеток на сторону (вершин на сторону = resolution + 1).
    float heightScale = 3.5f;   ///< Максимальная амплитуда холмов.
    float frequency = 0.05f;    ///< Частота шума: больше -- мельче холмы.
    int seed = 7;               ///< Зерно генератора: одинаковое зерно -- одинаковый рельеф.
    float flatRadius = 6.0f;    ///< Вокруг начала координат рельеф плоский (удобно для осей).
    float fadeRadius = 18.0f;   ///< На этом расстоянии рельеф достигает полной высоты.

    // --- Внешний вид ---
    float tileSize = 2.0f;      ///< Сторона шахматной плитки.
    float gridWidth = 0.05f;    ///< Толщина линий сетки между плитками.
    float axisLength = 6.0f;    ///< Высота вертикальной оси Y.
    Vec3 tileLight{0.62f, 0.62f, 0.62f};  ///< Цвет светлых плиток.
    Vec3 tileDark{0.42f, 0.42f, 0.42f};   ///< Цвет темных плиток.
    Vec3 gridColor{0.20f, 0.20f, 0.20f};  ///< Цвет линий сетки.

    // --- Результат генерации (заполняет buildTerrain) ---
    std::vector<float> heights; ///< (resolution+1)^2 высот, строка = фиксированный z.
    float minHeight = 0.0f;     ///< Минимум по карте высот.
    float maxHeight = 0.0f;     ///< Максимум по карте высот.
};

/** @brief Вся сцена целиком. */
struct Scene {
    CameraData camera;               ///< Начальная камера.
    TerrainData terrain;             ///< Террейн (если enabled).
    std::vector<SceneObject> objects;///< Объекты.
};

#endif //GRAFICRENDER_SCENE_H
