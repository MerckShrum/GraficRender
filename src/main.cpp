/**
 * @file main.cpp
 * @brief Точка входа: окно, загрузка сцены, рендерер и главный цикл.
 */
#include <SDL2/SDL.h>

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#include "GraficRender/camera_controller.h"
#include "GraficRender/cl_renderer.h"
#include "GraficRender/paths.h"
#include "GraficRender/scene_loader.h"
#include "GraficRender/window.h"

namespace {

/**
 * @brief Поиск файла сцены.
 *
 * @param argc Число аргументов командной строки.
 * @param argv Аргументы командной строки.
 *
 * @return Найденный путь или первый кандидат.
 */
std::string findSceneFile(int argc, char* argv[]) {
    std::vector<std::string> candidates;

    if (argc > 1 && argv[1] && argv[1][0] != '\0')
        candidates.emplace_back(argv[1]);

    candidates.push_back(executableDirectory() + "/scene.gscene");
    candidates.emplace_back("scene.gscene");
    candidates.emplace_back("assets/scene.gscene");
    candidates.emplace_back("../assets/scene.gscene");
    const std::string found = findExistingFile(candidates);

    return found.empty() ? candidates.front() : found;
}

/**
 * @brief Обрабатывает все накопившиеся события окна.
 *
 * Esc -- закрытие;
 * Изменение размера окна -- пересоздание кадра;
 * ЛКМ -- поворот камеры.
 *
 * @param window Окно (размеры окна).
 * @param renderer Рендерер (новые размеры окна).
 * @param[in,out] running false, когда нужно выходить.
 * @param[in,out] looking Зажат ли ЛКМ.
 */
void processEvents(const Window& window, CLRenderer& renderer, bool& running, bool& looking) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT)
            running = false;
        if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)
            running = false;

        // Пересоздангие кадра при изменении размеров
        if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
            int w = 0, h = 0;
            window.drawableSize(w, h);
            if (w > 0 && h > 0 && !renderer.resize(w, h))
                running = false;
        }

        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
            looking = true;
            SDL_SetRelativeMouseMode(SDL_TRUE);
        }
        if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
            looking = false;
            SDL_SetRelativeMouseMode(SDL_FALSE);
        }
    }
}

/**
 * @brief Главный цикл: события -> камера -> кадр -> показ.
 *
 * Каждая итерация:
 * processEvents()
 * moveCamera()/lookCamera()
 * CLRenderer::setCamera(),
 * CLRenderer::render()
 * CLRenderer::present()
 * Window::swap()
 * FPS.
 *
 * @param window Окно.
 * @param renderer Готовый рендерер со загруженной сценой.
 * @param camera Начальные параметры камеры.
 */
void runMainLoop(Window& window, CLRenderer& renderer, CameraData camera) {
    bool running = true;
    bool looking = false;
    Uint32 lastTicks = SDL_GetTicks();
    Uint32 fpsStamp = lastTicks;
    int frameCount = 0;

    while (running) {
        processEvents(window, renderer, running, looking);

        const Uint32 now = SDL_GetTicks();
        // Ограничиваем шаг
        const float dt = std::min(static_cast<float>(now - lastTicks) / 1000.0f, 0.1f);
        lastTicks = now;

        moveCamera(camera, SDL_GetKeyboardState(nullptr), dt);
        lookCamera(camera, looking);
        renderer.setCamera(camera);
        renderer.render();
        renderer.present();
        window.swap();

        frameCount++;
        if (now - fpsStamp >= 1000) {
            std::cout << "FPS: " << frameCount << std::endl;
            frameCount = 0;
            fpsStamp = now;
        }
    }
}

} // namespace

/**
 * @brief Точка входа программы.
 *
 * Создаёт окно -> загружает сцену -> создаёт рендерер и загружает в него сцену -> запускает
 * главный цикл. Объекты объявлены в порядке «окно, затем рендерер», поэтому при выходе
 * рендерер уничтожается первым, пока GL-контекст ещё жив.
 *
 * @param argc Число аргументов.
 * @param argv Аргументы; первый необязательный -- путь к файлу сцены.
 * @return EXIT_SUCCESS или EXIT_FAILURE.
 */
int main(int argc, char* argv[]) {
    Window window;
    if (!window.create("GPU Renderer", 1920, 1080))
        return EXIT_FAILURE;

    Scene scene;
    std::string sceneError;
    if (!loadScene(findSceneFile(argc, argv), scene, sceneError)) {
        std::cerr << "Scene load failed: " << sceneError << std::endl;
        return EXIT_FAILURE;
    }

    // Размер кадра берём из реального размера области рисования
    int drawW = 0, drawH = 0;
    window.drawableSize(drawW, drawH);

    CLRenderer renderer;
    if (!renderer.init(drawW, drawH) || !renderer.setScene(scene)) {
        std::cerr << "Renderer init failed" << std::endl;
        return EXIT_FAILURE;
    }

    runMainLoop(window, renderer, scene.camera);
    return EXIT_SUCCESS;
}
