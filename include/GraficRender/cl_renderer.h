/**
 * @file cl_renderer.h
 * @brief Рендерер OpenCL
 */
#ifndef GRAFICRENDER_CL_RENDERER_H
#define GRAFICRENDER_CL_RENDERER_H

#include "cl_device.h"
#include "gl_presenter.h"
#include "gpu_pack.h"
#include "gpu_types.h"
#include "scene.h"

#include <cstdint>
#include <string>
#include <vector>

/**
 * @brief Готовит геометрию, рендерит кадр в OpenCL и выводит его через GlPresenter
 * @note Вызывать из потока с текущим контекстом OpenGL
 */
class CLRenderer {
public:
    CLRenderer();
    ~CLRenderer();
    CLRenderer(const CLRenderer&) = delete;
    CLRenderer& operator=(const CLRenderer&) = delete;

    /**
     * @brief Инициализирует презентер, устройство, ядра и буферы
     * @param width  Ширина кадра в пикселях
     * @param height Высота кадра в пикселях
     * @return true при успехе
     */
    bool init(int width, int height);

    /**
     * @brief Меняет размер кадра
     * @param width  Новая ширина (> 0)
     * @param height Новая высота (> 0)
     * @return true при успехе
     */
    bool resize(int width, int height);

    /**
     * @brief Загружает сцену на устройство
     * @param scene Сцена, уже прочитанная loadScene()
     * @return true при успехе
     */
    bool setScene(const Scene& scene);

    /** @brief Обновляет подвижные объекты и источники света */
    bool setAnimationTime(double elapsedSeconds);

    /**
     * @brief Передаёт камеру на устройство перед каждым кадром
     * @param camera Камера
     * @return true при успехе
     */
    bool setCamera(const CameraData& camera);

    /**
     * @brief Запускает подготовку треугольников и отрисовку в общую текстуру или буфер
     */
    void render();

    /**
     * @brief Выводит кадр, при необходимости читая его на CPU
     */
    void present();

    /**
     * @brief Безопасно освобождает ресурсы при повторных вызовах с текущим контекстом OpenGL
     */
    void cleanup();

private:
    /** @brief Создаёт общее изображение OpenCL из текстуры */
    void createSharedImage();

    /**
     * @brief Читает render_kernel.cl, подбирает размер плитки и компилирует оба ядра
     * @return true, если сборка прошла (при ошибке лог печатается в stderr)
     */
    bool compileKernels();

    /** @brief Создаёт буферы кадра для режима без interop */
    void createFrameBuffers();

    /** @brief Обновляет аргументы ядер после пересоздания буферов */
    void bindKernelArgs();

    /**
     * @brief Загружает геометрию и выделяет буфер экранных треугольников
     * @param geometry Упакованная геометрия (может быть пустой)
     */
    void uploadGeometry(const PackedGeometry& geometry);

    /**
     * @brief Загружает свет, небо и настройки трассировки
     * @param params Параметры сцены в формате GPU
     */
    void uploadParams(const GpuSceneParams& params);

    /**
     * @brief Загружает параметры и карту высот террейна (или выключенную заглушку)
     * @param terrain Данные террейна
     */
    void uploadTerrain(const TerrainData& terrain);

    ClDevice dev;
    GlPresenter presenter;

    int width = 0;
    int height = 0;
    size_t pixelCount = 0;
    bool kernelReady = false;
    bool kernelWritesImage = false;   ///< Формат вывода скомпилированного ядра
    int tileSize = 16;                ///< Сторона плитки и рабочей группы

    cl::Program program;
    cl::Kernel setupKernel;
    cl::Kernel kernel;

    cl::Buffer pixelBuffer;           ///< Кадр без interop
    cl::Buffer cameraBuffer;
    cl::Buffer materialBuffer;        ///< Материалы объектов
    cl::Buffer worldTriBuffer;        ///< Треугольники в мировых координатах
    cl::Buffer bvhNodeBuffer;         ///< Узлы BVH
    cl::Buffer lightBuffer;           ///< Точечные источники света
    cl::Buffer bvhOrderBuffer;        ///< Порядок треугольников в листьях BVH
    cl::Buffer paramsBuffer;
    cl::Buffer triangleBuffer;        ///< Выход setup_triangles, 2 слота на грань
    cl::Buffer terrainBuffer;
    cl::Buffer heightBuffer;          ///< (resolution+1)^2 высот
    cl::ImageGL sharedImage;          ///< Общая текстура OpenCL и OpenGL
    PackedGeometry animatedGeometry;  ///< Копия геометрии подвижной сцены на CPU

    /// Камера должна оставаться доступной до конца асинхронного копирования
    GpuCamera cameraStaging;

    int objectCount = 0;
    int faceCount = 0;
    int triangleCount = 0;

    std::vector<std::uint8_t> pixelData; ///< Кадр на CPU без interop
};

#endif // GRAFICRENDER_CL_RENDERER_H
