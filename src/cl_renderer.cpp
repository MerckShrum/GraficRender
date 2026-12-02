/**
 * @file cl_renderer.cpp
 * @brief Рендерер OpenCL
 */
#include "GraficRender/cl_renderer.h"
#include "GraficRender/paths.h"

#include <algorithm>
#include <iostream>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <GL/gl.h>

namespace {

/**
 * @brief Создаёт буфер только для чтения с нулевым элементом вместо пустого вектора
 * @tparam T Тип элемента (структура в формате GPU)
 * @param context Контекст OpenCL
 * @param data    Данные для копирования
 * @return Буфер на устройстве
 */
template <typename T>
cl::Buffer makeReadBuffer(const cl::Context& context, const std::vector<T>& data) {
    std::vector<T> padded = data;
    if (padded.empty()) padded.push_back(T{});
    return cl::Buffer(context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
                      padded.size() * sizeof(T), padded.data());
}

/**
 * @brief Читает исходник ядра
 * @return Текст ядра или пустая строка, если файл не найден
 */
std::string readKernelSource() {
    const std::string path = findExistingFile({
        executableDirectory() + "/render_kernel.cl",
        "render_kernel.cl",
        "src/render_kernel.cl",
        "../src/render_kernel.cl"
    });
    if (path.empty())
        return {};
    std::cout << "Compiling kernel from: " << path << std::endl;
    return readTextFile(path);
}

} // namespace

CLRenderer::CLRenderer() = default;

CLRenderer::~CLRenderer() {
    cleanup();
}

// Инициализация

bool CLRenderer::init(int w, int h) {
    width = w;
    height = h;
    pixelCount = static_cast<size_t>(w) * static_cast<size_t>(h);

    if (!presenter.init(w, h))
        return false;
    try {
        if (!createClDevice(dev))
            return false;
        // Формат вывода ядра зависит от наличия общей текстуры
        createSharedImage();
        if (!compileKernels())
            return false;
        createFrameBuffers();

        // Пустая сцена задаёт начальные аргументы ядра
        cameraStaging = packCamera(CameraData{}, width, height);
        cameraBuffer = cl::Buffer(dev.context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
                                  sizeof(cameraStaging), &cameraStaging);
        const PackedGeometry emptyGeometry;
        uploadGeometry(emptyGeometry);
        uploadParams(packSceneParams(Scene{}, emptyGeometry));
        uploadTerrain(TerrainData{});
        bindKernelArgs();
    } catch (const cl::Error& e) {
        std::cerr << "OpenCL init failed: " << e.what() << " (" << e.err() << ")" << std::endl;
        return false;
    }
    kernelReady = true;
    return true;
}

void CLRenderer::createSharedImage() {
    sharedImage = cl::ImageGL();
    if (!dev.glSharing)
        return;
    // При включённых исключениях конструктор может выбросить cl::Error
    try {
        sharedImage = cl::ImageGL(dev.context, CL_MEM_WRITE_ONLY, GL_TEXTURE_2D, 0, presenter.texture());
    } catch (const cl::Error& e) {
        std::cerr << "cl::ImageGL failed (" << e.err() << "), falling back to readback" << std::endl;
        sharedImage = cl::ImageGL();
        dev.glSharing = false;
    }
}

void CLRenderer::createFrameBuffers() {
    pixelBuffer = cl::Buffer();
    pixelData.clear();
    if (dev.glSharing)
        return;
    pixelData.assign(pixelCount * 4, 0);
    pixelBuffer = cl::Buffer(dev.context, CL_MEM_WRITE_ONLY, pixelCount * 4);
}

bool CLRenderer::resize(int w, int h) {
    if (!kernelReady || w <= 0 || h <= 0)
        return false;
    if (w == width && h == height)
        return true;
    width = w;
    height = h;
    pixelCount = static_cast<size_t>(w) * static_cast<size_t>(h);

    try {
        sharedImage = cl::ImageGL();
        if (!presenter.resize(w, h))
            return false;
        createSharedImage();
        // Пересобираем ядро при смене формата вывода
        if (kernelWritesImage != dev.glSharing && !compileKernels())
            return false;
        createFrameBuffers();
        bindKernelArgs();
    } catch (const cl::Error& e) {
        std::cerr << "Resize failed: " << e.what() << " (" << e.err() << ")" << std::endl;
        return false;
    }
    std::cout << "Resized to " << width << "x" << height << std::endl;
    return true;
}

// Сцена и камера

bool CLRenderer::setScene(const Scene& scene) {
    if (!kernelReady)
        return false;
    try {
        PackedGeometry geometry = packGeometry(scene);
        uploadGeometry(geometry);
        uploadParams(packSceneParams(scene, geometry));
        uploadTerrain(scene.terrain);
        setCamera(scene.camera);
        bindKernelArgs();
        animatedGeometry = geometry.animatedObjects.empty() ? PackedGeometry{} : std::move(geometry);
    } catch (const cl::Error& e) {
        std::cerr << "Scene upload failed: " << e.what() << " (" << e.err() << ")" << std::endl;
        return false;
    }
    std::cout << "Scene uploaded: objects=" << objectCount << " faces=" << faceCount
              << (dev.glSharing ? " (GPU present)" : " (CPU readback)") << std::endl;
    return true;
}

bool CLRenderer::setAnimationTime(double elapsedSeconds) {
    if (!kernelReady)
        return false;
    if (animatedGeometry.animatedObjects.empty())
        return true;

    animateGeometry(animatedGeometry, elapsedSeconds);
    bool geometryMoved = false;
    try {
        for (const AnimatedObject& motion : animatedGeometry.animatedObjects) {
            if (!motion.relativeTriangles.empty()) {
                const size_t first = motion.firstTriangle;
                dev.queue.enqueueWriteBuffer(worldTriBuffer, CL_TRUE, first * sizeof(GpuWorldTri),
                                             motion.relativeTriangles.size() * sizeof(GpuWorldTri),
                                             animatedGeometry.triangles.data() + first);
                geometryMoved = true;
            }
            if (motion.lightIndex) {
                const size_t index = *motion.lightIndex;
                dev.queue.enqueueWriteBuffer(lightBuffer, CL_TRUE, index * sizeof(GpuLight),
                                             sizeof(GpuLight), &animatedGeometry.lights[index]);
            }
        }
        if (geometryMoved) {
            const auto& nodes = animatedGeometry.bvh.nodes;
            dev.queue.enqueueWriteBuffer(bvhNodeBuffer, CL_TRUE, 0, nodes.size() * sizeof(GpuBvhNode), nodes.data());
        }
    } catch (const cl::Error& e) {
        std::cerr << "Animation upload failed: " << e.what() << " (" << e.err() << ")" << std::endl;
        return false;
    }
    return true;
}

void CLRenderer::uploadGeometry(const PackedGeometry& geometry) {
    objectCount = static_cast<int>(geometry.materials.size());
    faceCount = static_cast<int>(geometry.triangles.size());
    triangleCount = 2 * faceCount;   // Обрезка даёт до двух треугольников на грань

    materialBuffer = makeReadBuffer(dev.context, geometry.materials);
    worldTriBuffer = makeReadBuffer(dev.context, geometry.triangles);
    bvhNodeBuffer = makeReadBuffer(dev.context, geometry.bvh.nodes);
    bvhOrderBuffer = makeReadBuffer(dev.context, geometry.bvh.order);
    lightBuffer = makeReadBuffer(dev.context, geometry.lights);
    triangleBuffer = cl::Buffer(dev.context, CL_MEM_READ_WRITE,
                                static_cast<size_t>(std::max(triangleCount, 2)) * sizeof(GpuTriangle));
}

void CLRenderer::uploadParams(const GpuSceneParams& params) {
    paramsBuffer = makeReadBuffer(dev.context, std::vector<GpuSceneParams>{params});
}

void CLRenderer::uploadTerrain(const TerrainData& terrain) {
    const PackedTerrain packed = packTerrain(terrain);
    terrainBuffer = makeReadBuffer(dev.context, std::vector<GpuTerrain>{packed.params});
    heightBuffer = makeReadBuffer(dev.context, packed.heights);

    const bool on = packed.params.cells.z != 0;
    std::cout << "Terrain: " << (on ? "on" : "off");
    if (on)
        std::cout << " " << terrain.resolution << "x" << terrain.resolution << " cells";
    std::cout << std::endl;
}

bool CLRenderer::setCamera(const CameraData& camera) {
    if (!kernelReady)
        return false;
    cameraStaging = packCamera(camera, width, height);
    try {
        dev.queue.enqueueWriteBuffer(cameraBuffer, CL_FALSE, 0, sizeof(cameraStaging), &cameraStaging);
    } catch (const cl::Error& e) {
        std::cerr << "Camera upload failed: " << e.what() << " (" << e.err() << ")" << std::endl;
        return false;
    }
    return true;
}

// Ядра и кадр

bool CLRenderer::compileKernels() {
    const std::string sourceCode = readKernelSource();
    if (sourceCode.empty()) {
        std::cerr << "Could not open render_kernel.cl" << std::endl;
        return false;
    }
    cl::Program::Sources sources;
    sources.push_back({sourceCode.c_str(), sourceCode.length()});
    program = cl::Program(dev.context, sources);

    const size_t maxGroup = dev.device.getInfo<CL_DEVICE_MAX_WORK_GROUP_SIZE>();
    tileSize = 4;
    for (int candidate : {16, 8}) {
        if (static_cast<size_t>(candidate) * static_cast<size_t>(candidate) <= maxGroup) {
            tileSize = candidate;
            break;
        }
    }

    // При CL-GL interop ядро пишет в текстуру окна
    std::string options = "-DTILE_W=" + std::to_string(tileSize) + " -DTILE_H=" + std::to_string(tileSize);
    if (dev.glSharing) options += " -DOUTPUT_IMAGE";
    try {
        program.build({dev.device}, options.c_str());
    }
    catch (const cl::Error&) {
        std::cerr << "Build error:\n" << program.getBuildInfo<CL_PROGRAM_BUILD_LOG>(dev.device) << std::endl;
        return false;
    }
    setupKernel = cl::Kernel(program, "setup_triangles");
    kernel = cl::Kernel(program, "render_kernel");
    kernelWritesImage = dev.glSharing;
    return true;
}

void CLRenderer::bindKernelArgs() {
    setupKernel.setArg(0, cameraBuffer);
    setupKernel.setArg(1, worldTriBuffer);
    setupKernel.setArg(2, faceCount);
    setupKernel.setArg(3, width);
    setupKernel.setArg(4, height);
    setupKernel.setArg(5, triangleBuffer);

    if (dev.glSharing)
        kernel.setArg(0, sharedImage);
    else
        kernel.setArg(0, pixelBuffer);
    kernel.setArg(1, width);
    kernel.setArg(2, height);
    kernel.setArg(3, cameraBuffer);
    kernel.setArg(4, triangleBuffer);
    kernel.setArg(5, triangleCount);
    kernel.setArg(6, terrainBuffer);
    kernel.setArg(7, heightBuffer);
    kernel.setArg(8, worldTriBuffer);
    kernel.setArg(9, bvhNodeBuffer);
    kernel.setArg(10, bvhOrderBuffer);
    kernel.setArg(11, materialBuffer);
    kernel.setArg(12, paramsBuffer);
    kernel.setArg(13, lightBuffer);
}

void CLRenderer::render() {
    if (!kernelReady)
        return;

    std::vector<cl::Memory> shared{sharedImage};
    try {
        if (dev.glSharing) {
            // Ждём OpenGL перед передачей текстуры OpenCL
            glFinish();
            dev.queue.enqueueAcquireGLObjects(&shared);
        }

        // Один поток на грань при проекции
        if (faceCount > 0) {
            dev.queue.enqueueNDRangeKernel(setupKernel, cl::NullRange,
                                           cl::NDRange(static_cast<size_t>(faceCount)), cl::NullRange);
        }

        // Одна рабочая группа на плитку экрана
        const size_t tile = static_cast<size_t>(tileSize);
        const size_t globalX = (static_cast<size_t>(width) + tile - 1) / tile * tile;
        const size_t globalY = (static_cast<size_t>(height) + tile - 1) / tile * tile;
        dev.queue.enqueueNDRangeKernel(kernel, cl::NullRange,
                                       cl::NDRange(globalX, globalY), cl::NDRange(tile, tile));

        if (dev.glSharing) {
            dev.queue.enqueueReleaseGLObjects(&shared);
            // OpenGL ждёт освобождения текстуры OpenCL
            dev.queue.finish();
        }
    } catch (const cl::Error& e) {
        std::cerr << "Render failed: " << e.what() << " (" << e.err() << ")" << std::endl;
    }
}

void CLRenderer::present() {
    if (!kernelReady)
        return;

    if (!dev.glSharing) {
        try {
            dev.queue.enqueueReadBuffer(pixelBuffer, CL_TRUE, 0, pixelData.size(), pixelData.data());
        } catch (const cl::Error& e) {
            std::cerr << "Frame readback failed: " << e.what() << " (" << e.err() << ")" << std::endl;
            return;
        }
        presenter.uploadPixels(pixelData.data());
    }
    presenter.draw();
}

void CLRenderer::cleanup() {
    kernelReady = false;

    // CL
    sharedImage = cl::ImageGL();
    pixelBuffer = cl::Buffer();
    cameraBuffer = cl::Buffer();
    materialBuffer = cl::Buffer();
    worldTriBuffer = cl::Buffer();
    bvhNodeBuffer = cl::Buffer();
    bvhOrderBuffer = cl::Buffer();
    lightBuffer = cl::Buffer();
    paramsBuffer = cl::Buffer();
    triangleBuffer = cl::Buffer();
    terrainBuffer = cl::Buffer();
    heightBuffer = cl::Buffer();
    setupKernel = cl::Kernel();
    kernel = cl::Kernel();
    program = cl::Program();
    dev.queue = cl::CommandQueue();
    dev.context = cl::Context();

    // GL
    presenter.release();
}
