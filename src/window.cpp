/**
 * @file window.cpp
 * @brief Реализация окна SDL + OpenGL.
 */
#include "GraficRender/window.h"

#include <algorithm>
#include <iostream>

Window::~Window() {
    destroy();
}

bool Window::create(const char* title, int desiredWidth, int desiredHeight) {
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "0");
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        std::cerr << "SDL init failed: " << SDL_GetError() << std::endl;
        return false;
    }
    sdlStarted = true;

    // OpenGL окно
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    // Уменьшение экрана, если размер монитора меньше
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.w > 0 && usable.h > 0) {
        desiredWidth = std::min(desiredWidth, usable.w);
        desiredHeight = std::min(desiredHeight, usable.h);
    }

    window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              desiredWidth, desiredHeight,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!window) {
        std::cerr << "Window creation failed: " << SDL_GetError() << std::endl;
        destroy();
        return false;
    }

    glContext = SDL_GL_CreateContext(window);
    if (!glContext) {
        std::cerr << "GL context failed: " << SDL_GetError() << std::endl;
        destroy();
        return false;
    }
    SDL_GL_SetSwapInterval(0);   // без вертикальной синхронизации: FPS ограничивает только GPU
    SDL_GL_MakeCurrent(window, glContext);
    return true;
}

void Window::drawableSize(int& w, int& h) const {
    SDL_GL_GetDrawableSize(window, &w, &h);
}

void Window::swap() const {
    SDL_GL_SwapWindow(window);
}

void Window::destroy() {
    if (glContext) {
        SDL_GL_DeleteContext(glContext);
        glContext = nullptr;
    }
    if (window) {
        SDL_DestroyWindow(window);
        window = nullptr;
    }
    if (sdlStarted) {
        SDL_Quit();
        sdlStarted = false;
    }
}
