/**
 * @file camera_controller.h
 * @brief Управление камерой с клавиатуры и мыши.
 */
#ifndef GRAFICRENDER_CAMERA_CONTROLLER_H
#define GRAFICRENDER_CAMERA_CONTROLLER_H

#include "scene.h"

#include <SDL2/SDL.h>

/**
 * @brief Двигает камеру по клавишам.
 *
 * W/S -- вдоль взгляда, A/D -- вправо/влево от камеры, Пробел/Ctrl -- по мировой вертикали,
 * Q/E -- крен, Shift -- ускорение.
 *
 * @param[in,out] camera Камера (меняются положение и крен).
 * @param keys Состояние клавиатуры (SDL_GetKeyboardState).
 * @param dt   Время кадра в секундах.
 */
void moveCamera(CameraData& camera, const Uint8* keys, float dt);

/**
 * @brief Поворачивает камеру мышью.
 *
 * Мышь вправо -- рысканье вправо, мышь вниз -- тангаж вниз (угол ограничен ±89°). Крен мышь
 * не трогает. Смещение мыши читается всегда, чтобы не накапливалось, пока кнопка не нажата.
 *
 * @param[in,out] camera Камера (меняются рысканье и тангаж).
 * @param leftHeld Зажата ли левая кнопка мыши; без неё камера не вращается.
 */
void lookCamera(CameraData& camera, bool leftHeld);

#endif //GRAFICRENDER_CAMERA_CONTROLLER_H
