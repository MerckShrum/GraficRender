/**
 * @file window.h
 * @brief Окно SDL с контекстом OpenGL.
 */
#ifndef GRAFICRENDER_WINDOW_H
#define GRAFICRENDER_WINDOW_H

#include <SDL2/SDL.h>

/**
 * @brief Окно приложения: инициализация SDL, окно и контекст OpenGL 3.3 core.
 *
 * Окно нужно только как холст для OpenGL: кадр считает OpenCL, а окно показывает его.
 * Объект надо создавать раньше рендерера и уничтожать позже (рендереру для очистки нужен живой GL-контекст).
 */
class Window {
public:
    Window() = default;
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    /**
     * @brief Инициализирует SDL, создаёт изменяемое по размеру окно и контекст OpenGL.
     *
     * Желаемый размер уменьшается, если он не помещается на экран.
     *
     * @param title         Заголовок окна.
     * @param desiredWidth  Желаемая ширина.
     * @param desiredHeight Желаемая высота.
     * @return true при успехе (причина неудачи печатается в stderr).
     */
    bool create(const char* title, int desiredWidth, int desiredHeight);

    /**
     * @brief Размер области рисования в пикселях (учитывает масштаб экрана).
     * @param[out] w Ширина.
     * @param[out] h Высота.
     */
    void drawableSize(int& w, int& h) const;

    /** @brief Показывает нарисованный кадр (обмен буферов). */
    void swap() const;

    /** @brief Уничтожает контекст, окно и SDL. Повторный вызов безопасен. */
    void destroy();

    /** @brief Внутренний указатель SDL-окна. */
    SDL_Window* handle() const { return window; }

private:
    SDL_Window* window = nullptr;
    SDL_GLContext glContext = nullptr;
    bool sdlStarted = false;
};

#endif //GRAFICRENDER_WINDOW_H
