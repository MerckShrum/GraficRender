/**
 * @file cl_device.cpp
 * @brief Реализация выбора устройства OpenCL.
 */
#include "GraficRender/cl_device.h"

#include <iostream>
#include <vector>
#include <windows.h>
#include <CL/cl_gl.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif


#elif defined(__linux__)
#if defined(__has_include)
#if __has_include(<GL/glx.h>)
#include <GL/glx.h>
#define GRAFIC_GLX_SHARING 1
#endif
#endif
#endif



namespace {

/**
 * @brief Список устройств платформы заданного типа.
 *
 * @param candidate Платформа.
 * @param type      Тип устройств (CL_DEVICE_TYPE_GPU, CL_DEVICE_TYPE_ALL…).
 * @return Найденные устройства.
 */
std::vector<cl::Device> devicesOfType(const cl::Platform& candidate, cl_device_type type) {
    std::vector<cl::Device> devices;
    try {
        candidate.getDevices(type, &devices);
    } catch (const cl::Error&) {
        devices.clear();
    }
    return devices;
}

/**
 * @brief Попытка создать контекст OpenCL, общий с текущим контекстом OpenGL.
 *
 * Если контекст создан -- кадр можно писать прямо в текстуру окна, без копии через CPU.
 * Windows (WGL) и Linux/X11 (GLX).
 *
 * @param candidate Проверяемая платформа.
 * @param[out] out  При успехе заполняются platform/device/context.
 * @return true, если общий контекст создан.
 */
bool trySharedContext(const cl::Platform& candidate, ClDevice& out) {
#if defined(_WIN32) || defined(GRAFIC_GLX_SHARING)
    const cl_platform_id platformId = candidate();
#ifdef _WIN32
    cl_context_properties props[] = {
        CL_CONTEXT_PLATFORM, (cl_context_properties)platformId,
        CL_GL_CONTEXT_KHR, (cl_context_properties)wglGetCurrentContext(),
        CL_WGL_HDC_KHR, (cl_context_properties)wglGetCurrentDC(),
        0
    };
#else
    cl_context_properties props[] = {
        CL_CONTEXT_PLATFORM, (cl_context_properties)platformId,
        CL_GL_CONTEXT_KHR, (cl_context_properties)glXGetCurrentContext(),
        CL_GLX_DISPLAY_KHR, (cl_context_properties)glXGetCurrentDisplay(),
        0
    };
#endif
    auto getDevices = reinterpret_cast<clGetGLContextInfoKHR_fn>(
        clGetExtensionFunctionAddressForPlatform(platformId, "clGetGLContextInfoKHR"));
    if (!getDevices)
        return false;

    // Устройство, на котором живёт текущий GL-контекст
    cl_device_id glDevice = nullptr;
    const cl_int err = getDevices(props, CL_CURRENT_DEVICE_FOR_GL_CONTEXT_KHR,
                                  sizeof(glDevice), &glDevice, nullptr);
    if (err != CL_SUCCESS || !glDevice)
        return false;

    try {
        cl::Device candidateDevice(glDevice);
        cl::Context candidateContext(candidateDevice, props);
        out.platform = candidate;
        out.device = candidateDevice;
        out.context = candidateContext;
        return true;
    } catch (const cl::Error&) {
        return false;
    }
#else
    (void)candidate;
    (void)out;
    return false;
#endif
}

} // namespace

bool createClDevice(ClDevice& out) {
    std::vector<cl::Platform> platforms;
    cl::Platform::get(&platforms);
    if (platforms.empty()) {
        std::cerr << "No OpenCL platforms found" << std::endl;
        return false;
    }

    // Поиск девайса, которай умеет делиться контекстом с OpenGL
    for (const cl::Platform& candidate : platforms) {
        if (trySharedContext(candidate, out)) {
            out.glSharing = true;
            std::cout << "CL-GL sharing: " << out.device.getInfo<CL_DEVICE_NAME>() << std::endl;
            break;
        }
    }

    // Если не нашлось, первая видюха, далее встройка
    if (!out.glSharing) {
        for (const cl_device_type type : {static_cast<cl_device_type>(CL_DEVICE_TYPE_GPU),
                                          static_cast<cl_device_type>(CL_DEVICE_TYPE_ALL)}) {
            for (const cl::Platform& candidate : platforms) {
                std::vector<cl::Device> devices = devicesOfType(candidate, type);
                if (devices.empty())
                    continue;
                out.platform = candidate;
                out.device = devices.front();
                break;
            }
            if (out.device())
                break;
        }
        if (!out.device()) {
            std::cerr << "No OpenCL devices found" << std::endl;
            return false;
        }
        out.context = cl::Context(out.device);
        std::cout << "No CL-GL sharing, fallback readback on "
                  << out.device.getInfo<CL_DEVICE_NAME>() << std::endl;
    }

    out.queue = cl::CommandQueue(out.context, out.device);
    return true;
}
