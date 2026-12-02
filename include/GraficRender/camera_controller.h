/**
 * @file camera_controller.h
 * @brief Управление камерой с клавиатуры и мыши
 */
#ifndef GRAFICRENDER_CAMERA_CONTROLLER_H
#define GRAFICRENDER_CAMERA_CONTROLLER_H

#include "scene.h"

#include <SDL2/SDL.h>

/**
 * @brief Двигает камеру клавишами W/S и A/D, меняет высоту через Space/Ctrl и крен через Q/E, ускоряется с Shift
 * @param[in,out] camera Камера (меняются положение и крен)
 * @param keys Состояние клавиатуры (SDL_GetKeyboardState)
 * @param dt   Время кадра в секундах
 */
void moveCamera(CameraData& camera, const Uint8* keys, float dt);

/**
 * @brief Читает мышь каждый кадр и при ЛКМ поворачивает камеру с ограничением тангажа до +/-89 градусов
 * @param[in,out] camera Камера (меняются рысканье и тангаж)
 * @param leftHeld Зажата ли левая кнопка мыши
 */
void lookCamera(CameraData& camera, bool leftHeld);

#endif // GRAFICRENDER_CAMERA_CONTROLLER_H
