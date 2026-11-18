/**
 * @file math3d.h
 * @brief Минимальная 3D-математика: векторы и повороты.
 *
 * Система координат: X -- вправо, Y -- вверх, Z -- вперед (левосторонняя).
 * Углы -- в градусах и записываются как (pitch, yaw, roll) = (вокруг X, вокруг Y, вокруг Z).
 */
#ifndef GRAFICRENDER_MATH3D_H
#define GRAFICRENDER_MATH3D_H

#include <cmath>

/** @brief Трехмерный вектор / точка / цвет (x, y, z) = (r, g, b). */
struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

/** @brief Двумерный вектор. */
struct Vec2 {
    float x = 0.0f, y = 0.0f;
};

/**
 * @brief Переводит градусы в радианы.
 * @param deg Угол в градусах.
 * @return Угол в радианах.
 */
inline float deg2rad(float deg) {
    return deg * 3.14159265358979323846f / 180.0f;
}

/**
 * @brief Ограничивает число диапазоном.
 * @param v  Исходное значение.
 * @param lo Нижняя граница.
 * @param hi Верхняя граница.
 * @return v, прижатое к отрезку [lo, hi].
 */
inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

/** @brief Сумма векторов. */
inline Vec3 add(const Vec3& a, const Vec3& b) {
    return { a.x + b.x, a.y + b.y, a.z + b.z };
}

/** @brief Разность векторов a - b. */
inline Vec3 sub(const Vec3& a, const Vec3& b) {
    return { a.x - b.x, a.y - b.y, a.z - b.z };
}

/** @brief Умножение вектора на число. */
inline Vec3 mul(const Vec3& a, float s) {
    return { a.x * s, a.y * s, a.z * s };
}

/** @brief Длина вектора. */
inline float length(const Vec3& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

/**
 * @brief Нормализует вектор.
 * @param v Исходный вектор.
 * @return Вектор единичной длины или нулевой вектор, если v почти нулевой.
 */
inline Vec3 normalize(const Vec3& v) {
    float len = length(v);
    return len > 1e-6f ? mul(v, 1.0f / len) : Vec3{};
}

/**
 * @brief Поворот вокруг оси X.
 * @param v   Вектор.
 * @param rad Угол в радианах.
 */
inline Vec3 rotateX(const Vec3& v, float rad) {
    float c = std::cos(rad), s = std::sin(rad);
    return { v.x, v.y * c - v.z * s, v.y * s + v.z * c };
}

/**
 * @brief Поворот вокруг оси Y.
 * @param v   Вектор.
 * @param rad Угол в радианах.
 */
inline Vec3 rotateY(const Vec3& v, float rad) {
    float c = std::cos(rad), s = std::sin(rad);
    return { v.x * c + v.z * s, v.y, -v.x * s + v.z * c };
}

/**
 * @brief Поворот вокруг оси Z.
 * @param v   Вектор.
 * @param rad Угол в радианах.
 */
inline Vec3 rotateZ(const Vec3& v, float rad) {
    float c = std::cos(rad), s = std::sin(rad);
    return { v.x * c - v.y * s, v.x * s + v.y * c, v.z };
}

/**
 * @brief Базис камеры в мире: три взаимно перпендикулярных единичных вектора.
 */
struct CameraBasis {
    Vec3 right;    ///< Куда направлена ось X камеры.
    Vec3 up;       ///< Куда направлена ось Y камеры.
    Vec3 forward;  ///< Куда смотрит камера.
};

/**
 * @brief Поворачивает вектор: крен вокруг Z, затем тангаж вокруг X, затем рысканье вокруг мировой Y.
 *
 * Такой порядок делает так, что вперед всегда идет туда, куда смотрит камера, а мышь
 * не ломается после поворота. Той же функцией поворачиваются и объекты сцены.
 *
 * @param v        Исходный вектор.
 * @param pitchDeg Тангаж (вокруг X), градусы; положительный -- вниз.
 * @param yawDeg   Рысканье (вокруг Y), градусы; положительный -- вправо.
 * @param rollDeg  Крен (вокруг Z), градусы.
 * @return Повернутый вектор.
 */
inline Vec3 rotateYawPitchRoll(const Vec3& v, float pitchDeg, float yawDeg, float rollDeg) {
    Vec3 r = rotateZ(v, deg2rad(rollDeg));
    r = rotateX(r, deg2rad(pitchDeg));
    return rotateY(r, deg2rad(yawDeg));
}

/**
 * @brief Считает базис камеры по ее углам.
 * @param pitchDeg Тангаж, градусы.
 * @param yawDeg   Рысканье, градусы.
 * @param rollDeg  Крен, градусы.
 * @return Векторы right/up/forward в мировых координатах.
 */
inline CameraBasis cameraBasis(float pitchDeg, float yawDeg, float rollDeg) {
    return {
        rotateYawPitchRoll({1.0f, 0.0f, 0.0f}, pitchDeg, yawDeg, rollDeg),
        rotateYawPitchRoll({0.0f, 1.0f, 0.0f}, pitchDeg, yawDeg, rollDeg),
        rotateYawPitchRoll({0.0f, 0.0f, 1.0f}, pitchDeg, yawDeg, rollDeg)
    };
}

/** @brief Скалярное произведение. */
inline float dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

/** @brief Векторное произведение a × b. */
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

#endif //GRAFICRENDER_MATH3D_H
