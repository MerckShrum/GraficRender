/**
 * @file window.h
 * @brief Окно SDL с контекстом OpenGL
 */
#ifndef GRAFICRENDER_WINDOW_H
#define GRAFICRENDER_WINDOW_H

#include <SDL2/SDL.h>

/**
 * @brief Окно SDL с контекстом OpenGL 3.3 core, который должен жить дольше рендерера
 */
class Window {
public:
    Window() = default;
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    /**
     * @brief Создаёт окно с контекстом OpenGL, ограничивая начальный размер размерами экрана
     * @param title         Заголовок окна
     * @param desiredWidth  Желаемая ширина
     * @param desiredHeight Желаемая высота
     * @return true при успехе (причина неудачи печатается в stderr)
     */
    bool create(const char* title, int desiredWidth, int desiredHeight);

    /**
     * @brief Размер области рисования в пикселях (учитывает масштаб экрана)
     * @param[out] w Ширина
     * @param[out] h Высота
     */
    void drawableSize(int& w, int& h) const;

    /** @brief Показывает кадр обменом буферов */
    void swap() const;

    /** @brief Освобождает ресурсы окна и SDL с поддержкой повторного вызова */
    void destroy();

    /** @brief Указатель SDL-окна */
    SDL_Window* handle() const { return window; }

private:
    SDL_Window* window = nullptr;
    SDL_GLContext glContext = nullptr;
    bool sdlStarted = false;
};

#endif // GRAFICRENDER_WINDOW_H
