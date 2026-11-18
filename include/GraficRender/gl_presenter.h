/**
 * @file gl_presenter.h
 * @brief Вывод готового кадра на экран средствами OpenGL.
 *
 * Это единственное место, где программа рисует через OpenGL: кадр лежит в текстуре,
 * а презентер выводит ее одним полноэкранным треугольником. Сам кадр считает OpenCL.
 */
#ifndef GRAFICRENDER_GL_PRESENTER_H
#define GRAFICRENDER_GL_PRESENTER_H

#include <cstdint>

/**
 * @brief Владеет текстурой кадра и шейдером, которым она выводится на экран.
 *
 * Все методы требуют, чтобы OpenGL-контекст окна был текущим.
 */
class GlPresenter {
public:
    GlPresenter() = default;
    ~GlPresenter();
    GlPresenter(const GlPresenter&) = delete;
    GlPresenter& operator=(const GlPresenter&) = delete;

    /**
     * @brief Загружает функции OpenGL, создает текстуру кадра и полноэкранный треугольник.
     * @param width  Ширина кадра в пикселях.
     * @param height Высота кадра в пикселях.
     * @return true при успехе.
     */
    bool init(int width, int height);

    /**
     * @brief Пересоздает текстуру под новый размер кадра.
     * @note После вызова идентификатор текстуры меняется -- все, что на нее ссылалось
     *       (например, общее с OpenCL изображение), нужно создать заново.
     * @param width  Новая ширина.
     * @param height Новая высота.
     * @return true при успехе.
     */
    bool resize(int width, int height);

    /** @brief Идентификатор текстуры кадра (для создания общего с OpenCL изображения). */
    unsigned int texture() const { return textureId; }

    /**
     * @brief Копирует кадр с CPU в текстуру (запасной путь без CL-GL interop).
     * @param rgba Пиксели RGBA8, width * height * 4 байт, строка 0 -- верх кадра.
     */
    void uploadPixels(const std::uint8_t* rgba) const;

    /** @brief Выводит текстуру на весь экран (окно размером с кадр). */
    void draw() const;

    /** @brief Удаляет все объекты OpenGL. Повторный вызов безопасен. */
    void release();

private:
    /** @brief Создает (или пересоздает) пустую текстуру RGBA8 нужного размера. */
    bool createTexture();
    /** @brief Компилирует шейдеры вывода и создает треугольник на весь кадр. */
    bool createQuad();

    int width = 0;
    int height = 0;
    unsigned int textureId = 0;
    unsigned int program = 0;
    unsigned int vao = 0;
    unsigned int vbo = 0;
};

#endif //GRAFICRENDER_GL_PRESENTER_H
