/**
 * @file cl_renderer.h
 * @brief Рендерер на OpenCL: загрузка сцены в память GPU, запуск ядер, вывод кадра.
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
 * @brief Считает кадр на OpenCL и показывает его через GlPresenter.
 *
 * Жизненный цикл: init() -> setScene() -> в цикле {setCamera(), render(), present()} ->
 * cleanup() (или деструктор). Все методы вызываются из потока с текущим OpenGL-контекстом.
 *
 * За кадр запускаются два ядра из render_kernel.cl:
 * setup_triangles (проекция полигонов на экран) и render_kernel (видимость по плиткам, затем
 * освещение, тени, отражения и преломления трассировкой лучей по BVH).
 */
class CLRenderer {
public:
    CLRenderer();
    ~CLRenderer();
    CLRenderer(const CLRenderer&) = delete;
    CLRenderer& operator=(const CLRenderer&) = delete;

    /**
     * @brief Подготавливает всё для рисования: презентер, устройство OpenCL, ядра, буферы.
     * @param width  Ширина кадра в пикселях.
     * @param height Высота кадра в пикселях.
     * @return true при успехе.
     */
    bool init(int width, int height);

    /**
     * @brief Меняет размер кадра (например, после изменения размера окна).
     * @param width  Новая ширина (> 0).
     * @param height Новая высота (> 0).
     * @return true при успехе.
     */
    bool resize(int width, int height);

    /**
     * @brief Загружает сцену (объекты, террейн, камеру) в память устройства.
     * @param scene Сцена, уже прочитанная loadScene().
     * @return true при успехе.
     */
    bool setScene(const Scene& scene);

    /**
     * @brief Отправляет текущую камеру на устройство. Вызывается каждый кадр.
     * @param camera Камера.
     * @return true при успехе.
     */
    bool setCamera(const CameraData& camera);

    /**
     * @brief Считает кадр: подготовка треугольников, затем отрисовка пикселей.
     *
     * При CL-GL interop кадр сразу попадает в текстуру окна без копии через CPU, и вызов
     * возвращается, когда он готов. Без interop результат остаётся в буфере до present().
     */
    void render();

    /**
     * @brief Выводит готовый кадр на экран (в запасном режиме сначала читает его на CPU).
     */
    void present();

    /**
     * @brief Освобождает ресурсы OpenCL и OpenGL. Нужен живой GL-контекст; повторный вызов безопасен.
     */
    void cleanup();

private:
    /** @brief Создаёт OpenCL-изображение поверх текстуры презентера (только при interop). */
    void createSharedImage();

    /**
     * @brief Читает render_kernel.cl, подбирает размер плитки и компилирует оба ядра.
     * @return true, если сборка прошла (при ошибке лог печатается в stderr).
     */
    bool compileKernels();

    /** @brief Создаёт буфер кадра и буфер пикселей CPU -- нужны только без interop. */
    void createFrameBuffers();

    /** @brief Передаёт ядрам аргументы (буферы, размеры). Вызывать после пересоздания буферов. */
    void bindKernelArgs();

    /**
     * @brief Загружает мировые треугольники, BVH и материалы и создает буфер для экранных треугольников.
     * @param geometry Упакованная геометрия (может быть пустой).
     */
    void uploadGeometry(const PackedGeometry& geometry);

    /**
     * @brief Загружает свет, небо и настройки трассировки.
     * @param params Параметры сцены в формате GPU.
     */
    void uploadParams(const GpuSceneParams& params);

    /**
     * @brief Загружает параметры и карту высот террейна (или выключенную заглушку).
     * @param terrain Данные террейна.
     */
    void uploadTerrain(const TerrainData& terrain);

    ClDevice dev;                     ///< Устройство, контекст, очередь.
    GlPresenter presenter;            ///< Текстура кадра и вывод на экран.

    int width = 0;
    int height = 0;
    size_t pixelCount = 0;
    bool kernelReady = false;
    bool kernelWritesImage = false;   ///< С какой раскладкой вывода собрано ядро.
    int tileSize = 16;                ///< Сторона плитки экрана = сторона рабочей группы.

    cl::Program program;
    cl::Kernel setupKernel;           ///< setup_triangles.
    cl::Kernel kernel;                ///< render_kernel.

    cl::Buffer pixelBuffer;           ///< Кадр в запасном режиме (без interop).
    cl::Buffer cameraBuffer;
    cl::Buffer materialBuffer;        ///< Материал на каждый объект.
    cl::Buffer worldTriBuffer;        ///< Треугольники в мировых координатах.
    cl::Buffer bvhNodeBuffer;         ///< Узлы BVH.
    cl::Buffer lightBuffer;           ///< Точечные источники света (объекты-светильники).
    cl::Buffer bvhOrderBuffer;        ///< Порядок треугольников в листьях BVH.
    cl::Buffer paramsBuffer;          ///< Одна структура GpuSceneParams.
    cl::Buffer triangleBuffer;        ///< Экранные треугольники, 2 слота на грань; пишет setup_triangles.
    cl::Buffer terrainBuffer;         ///< Одна структура GpuTerrain.
    cl::Buffer heightBuffer;          ///< (resolution+1)^2 высот.
    cl::ImageGL sharedImage;          ///< Текстура окна глазами OpenCL (при interop).

    /// Камера, ушедшая в неблокирующую запись, должна жить до конца копирования.
    /// Локальная переменная тут невозможна, потому что исчезнет раньше, чем драйвер дочитает её.
    GpuCamera cameraStaging;

    int objectCount = 0;
    int faceCount = 0;                ///< Число мировых треугольников (граней).
    int triangleCount = 0;            ///< = 2 * faceCount.

    std::vector<std::uint8_t> pixelData; ///< Кадр на CPU в запасном режиме.
};

#endif //GRAFICRENDER_CL_RENDERER_H
