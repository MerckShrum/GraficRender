/**
 * @file gl_presenter.cpp
 * @brief Реализация вывода кадра через OpenGL (см. gl_presenter.h).
 */
#include "GraficRender/gl_presenter.h"

#include <SDL2/SDL.h>
#include <iostream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <GL/gl.h>
#include <GL/glext.h>

#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

namespace {

// Типы указателей на функции OpenGL выше версии 1.1: на Windows их нет в opengl32.lib,
// адреса получаем во время работы через SDL_GL_GetProcAddress.
using GlGenProc = void (APIENTRY*)(GLsizei, GLuint*);
using GlDeleteProc = void (APIENTRY*)(GLsizei, const GLuint*);
using GlBindProc = void (APIENTRY*)(GLenum, GLuint);
using GlBindVaoProc = void (APIENTRY*)(GLuint);
using GlBufferProc = void (APIENTRY*)(GLenum, GLsizeiptr, const void*, GLenum);
using GlEnableAttrib = void (APIENTRY*)(GLuint);
using GlAttribPtr = void (APIENTRY*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
using GlCreateShaderProc = GLuint (APIENTRY*)(GLenum);
using GlShaderSourceProc = void (APIENTRY*)(GLuint, GLsizei, const GLchar* const*, const GLint*);
using GlCompileProc = void (APIENTRY*)(GLuint);
using GlGetShaderivProc = void (APIENTRY*)(GLuint, GLenum, GLint*);
using GlGetInfoLogProc = void (APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);
using GlCreateProgramProc = GLuint (APIENTRY*)();
using GlAttachProc = void (APIENTRY*)(GLuint, GLuint);
using GlLinkProc = void (APIENTRY*)(GLuint);
using GlIdProc = void (APIENTRY*)(GLuint);
using GlDrawProc = void (APIENTRY*)(GLenum, GLint, GLsizei);
using GlActiveTexProc = void (APIENTRY*)(GLenum);
using GlViewportProc = void (APIENTRY*)(GLint, GLint, GLsizei, GLsizei);
using GlBindFbProc = void (APIENTRY*)(GLenum, GLuint);

GlGenProc pGenVertexArrays = nullptr;
GlDeleteProc pDeleteVertexArrays = nullptr;
GlBindVaoProc pBindVertexArray = nullptr;
GlGenProc pGenBuffers = nullptr;
GlDeleteProc pDeleteBuffers = nullptr;
GlBindProc pBindBuffer = nullptr;
GlBufferProc pBufferData = nullptr;
GlEnableAttrib pEnableVertexAttrib = nullptr;
GlAttribPtr pVertexAttribPointer = nullptr;
GlCreateShaderProc pCreateShader = nullptr;
GlShaderSourceProc pShaderSource = nullptr;
GlCompileProc pCompileShader = nullptr;
GlGetShaderivProc pGetShaderiv = nullptr;
GlGetInfoLogProc pGetShaderInfoLog = nullptr;
GlCreateProgramProc pCreateProgram = nullptr;
GlAttachProc pAttachShader = nullptr;
GlLinkProc pLinkProgram = nullptr;
GlGetShaderivProc pGetProgramiv = nullptr;
GlGetInfoLogProc pGetProgramInfoLog = nullptr;
GlIdProc pUseProgram = nullptr;
GlIdProc pDeleteShader = nullptr;
GlIdProc pDeleteProgram = nullptr;
GlDrawProc pDrawArrays = nullptr;
GlActiveTexProc pActiveTexture = nullptr;
GlViewportProc pViewport = nullptr;
GlBindFbProc pBindFramebuffer = nullptr;

/** @brief Вершинный шейдер: передаёт позицию и текстурные координаты. */
const char* kPresentVs = R"(#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

/** @brief Фрагментный шейдер: берёт цвет из текстуры кадра, переворачивая ось Y. */
const char* kPresentFs = R"(#version 330 core
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uFrame;
void main() {
    // Ядро пишет y=0 сверху, OpenGL хранит y=0 снизу.
    fragColor = texture(uFrame, vec2(vUv.x, 1.0 - vUv.y));
}
)";

/**
 * @brief Получает адрес функции OpenGL по имени.
 * @tparam T Тип указателя на функцию.
 * @param name Имя функции, например "glGenBuffers".
 * @return Указатель или `nullptr`, если драйвер её не поддерживает.
 */
template <typename T>
T loadGl(const char* name) {
    return reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
}

/**
 * @brief Загружает все функции OpenGL, нужные для вывода кадра.
 * @return `true`, если обязательные функции найдены.
 */
bool loadGlProcs() {
    pGenVertexArrays = loadGl<GlGenProc>("glGenVertexArrays");
    pDeleteVertexArrays = loadGl<GlDeleteProc>("glDeleteVertexArrays");
    pBindVertexArray = loadGl<GlBindVaoProc>("glBindVertexArray");
    pGenBuffers = loadGl<GlGenProc>("glGenBuffers");
    pDeleteBuffers = loadGl<GlDeleteProc>("glDeleteBuffers");
    pBindBuffer = loadGl<GlBindProc>("glBindBuffer");
    pBufferData = loadGl<GlBufferProc>("glBufferData");
    pEnableVertexAttrib = loadGl<GlEnableAttrib>("glEnableVertexAttribArray");
    pVertexAttribPointer = loadGl<GlAttribPtr>("glVertexAttribPointer");
    pCreateShader = loadGl<GlCreateShaderProc>("glCreateShader");
    pShaderSource = loadGl<GlShaderSourceProc>("glShaderSource");
    pCompileShader = loadGl<GlCompileProc>("glCompileShader");
    pGetShaderiv = loadGl<GlGetShaderivProc>("glGetShaderiv");
    pGetShaderInfoLog = loadGl<GlGetInfoLogProc>("glGetShaderInfoLog");
    pCreateProgram = loadGl<GlCreateProgramProc>("glCreateProgram");
    pAttachShader = loadGl<GlAttachProc>("glAttachShader");
    pLinkProgram = loadGl<GlLinkProc>("glLinkProgram");
    pGetProgramiv = loadGl<GlGetShaderivProc>("glGetProgramiv");
    pGetProgramInfoLog = loadGl<GlGetInfoLogProc>("glGetProgramInfoLog");
    pUseProgram = loadGl<GlIdProc>("glUseProgram");
    pDeleteShader = loadGl<GlIdProc>("glDeleteShader");
    pDeleteProgram = loadGl<GlIdProc>("glDeleteProgram");
    pDrawArrays = loadGl<GlDrawProc>("glDrawArrays");
    pActiveTexture = loadGl<GlActiveTexProc>("glActiveTexture");
    pViewport = loadGl<GlViewportProc>("glViewport");
    pBindFramebuffer = loadGl<GlBindFbProc>("glBindFramebuffer");
    return pGenVertexArrays && pDeleteVertexArrays && pGenBuffers && pDeleteBuffers &&
           pCreateShader && pDrawArrays && pUseProgram && pDeleteProgram;
}

/**
 * @brief Компилирует один шейдер и печатает лог при ошибке.
 * @param type   GL_VERTEX_SHADER или GL_FRAGMENT_SHADER.
 * @param source Исходный текст шейдера.
 * @param label  Имя для сообщения об ошибке.
 * @return Идентификатор шейдера или 0 при ошибке компиляции.
 */
GLuint compileShader(GLenum type, const char* source, const char* label) {
    const GLuint shader = pCreateShader(type);
    pShaderSource(shader, 1, &source, nullptr);
    pCompileShader(shader);
    GLint status = 0;
    pGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status) return shader;
    char log[1024];
    pGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    std::cerr << label << " compile failed:\n" << log << std::endl;
    pDeleteShader(shader);
    return 0;
}

} // namespace

GlPresenter::~GlPresenter() {
    release();
}

bool GlPresenter::init(int w, int h) {
    width = w;
    height = h;
    if (!loadGlProcs()) {
        std::cerr << "Failed to load OpenGL entry points" << std::endl;
        return false;
    }
    return createTexture() && createQuad();
}

bool GlPresenter::resize(int w, int h) {
    width = w;
    height = h;
    return createTexture();
}

bool GlPresenter::createTexture() {
    if (textureId) {
        glDeleteTextures(1, &textureId);
        textureId = 0;
    }
    glGenTextures(1, &textureId);
    glBindTexture(GL_TEXTURE_2D, textureId);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

bool GlPresenter::createQuad() {
    const GLuint vs = compileShader(GL_VERTEX_SHADER, kPresentVs, "present vs");
    const GLuint fs = compileShader(GL_FRAGMENT_SHADER, kPresentFs, "present fs");
    if (!vs || !fs) return false;

    program = pCreateProgram();
    pAttachShader(program, vs);
    pAttachShader(program, fs);
    pLinkProgram(program);
    pDeleteShader(vs);
    pDeleteShader(fs);

    GLint linked = 0;
    pGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024];
        pGetProgramInfoLog(program, sizeof(log), nullptr, log);
        std::cerr << "present program link failed:\n" << log << std::endl;
        return false;
    }

    // Один большой треугольник покрывает весь экран (быстрее и проще, чем два). Каждая
    // вершина — (x, y, u, v). y=0 в UV — верх экрана после переворота в шейдере.
    const float triangle[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         3.0f, -1.0f, 2.0f, 0.0f,
        -1.0f,  3.0f, 0.0f, 2.0f
    };
    pGenVertexArrays(1, &vao);
    pGenBuffers(1, &vbo);
    pBindVertexArray(vao);
    pBindBuffer(GL_ARRAY_BUFFER, vbo);
    pBufferData(GL_ARRAY_BUFFER, sizeof(triangle), triangle, GL_STATIC_DRAW);
    pEnableVertexAttrib(0);
    pVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    pEnableVertexAttrib(1);
    pVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                         reinterpret_cast<void*>(2 * sizeof(float)));
    pBindVertexArray(0);
    return true;
}

void GlPresenter::uploadPixels(const std::uint8_t* rgba) const {
    glBindTexture(GL_TEXTURE_2D, textureId);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

void GlPresenter::draw() const {
    pBindFramebuffer(GL_FRAMEBUFFER, 0);
    pViewport(0, 0, width, height);
    pUseProgram(program);
    pActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textureId);
    pBindVertexArray(vao);
    pDrawArrays(GL_TRIANGLES, 0, 3);
    pBindVertexArray(0);
}

void GlPresenter::release() {
    if (textureId) {
        glDeleteTextures(1, &textureId);
        textureId = 0;
    }
    if (program && pDeleteProgram) {
        pDeleteProgram(program);
        program = 0;
    }
    if (vao && pDeleteVertexArrays) {
        pDeleteVertexArrays(1, &vao);
        vao = 0;
    }
    if (vbo && pDeleteBuffers) {
        pDeleteBuffers(1, &vbo);
        vbo = 0;
    }
}
