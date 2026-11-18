/**
 * @file camera_controller.cpp
 * @brief Реализация управления камерой.
 */
#include "GraficRender/camera_controller.h"
#include "GraficRender/math3d.h"

void moveCamera(CameraData& camera, const Uint8* keys, float dt) {
    const float speed = (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) ? 12.0f : 4.0f;
    const float rollSpeed = 90.0f;
    if (keys[SDL_SCANCODE_Q])
        camera.rotationDeg.z -= rollSpeed * dt;
    if (keys[SDL_SCANCODE_E])
        camera.rotationDeg.z += rollSpeed * dt;

    const CameraBasis basis = cameraBasis(
        camera.rotationDeg.x,
        camera.rotationDeg.y,
        camera.rotationDeg.z);

    Vec3 move{};
    if (keys[SDL_SCANCODE_W])
        move = add(move, basis.forward);
    if (keys[SDL_SCANCODE_S])
        move = sub(move, basis.forward);
    if (keys[SDL_SCANCODE_D])
        move = add(move, basis.right);
    if (keys[SDL_SCANCODE_A])
        move = sub(move, basis.right);
    if (keys[SDL_SCANCODE_SPACE])
        move.y += 1.0f;
    if (keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL])
        move.y -= 1.0f;

    if (length(move) > 1e-6f) {
        camera.position = add(camera.position, mul(normalize(move), speed * dt));
    }
}

void lookCamera(CameraData& camera, bool leftHeld) {
    int dx = 0, dy = 0;
    SDL_GetRelativeMouseState(&dx, &dy);
    if (!leftHeld)
        return;
    const float sensitivity = 0.12f;
    camera.rotationDeg.y += static_cast<float>(dx) * sensitivity;
    camera.rotationDeg.x += static_cast<float>(dy) * sensitivity;
    camera.rotationDeg.x = clampf(camera.rotationDeg.x, -89.0f, 89.0f);
}
