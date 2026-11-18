/**
 * @file cl_device.h
 * @brief Выбор устройства OpenCL и создание контекста (по возможности общего с OpenGL).
 */
#ifndef GRAFICRENDER_CL_DEVICE_H
#define GRAFICRENDER_CL_DEVICE_H

#ifndef CL_HPP_ENABLE_EXCEPTIONS
#define CL_HPP_ENABLE_EXCEPTIONS
#endif
#ifndef CL_HPP_TARGET_OPENCL_VERSION
#define CL_HPP_TARGET_OPENCL_VERSION 200
#endif
#ifndef CL_TARGET_OPENCL_VERSION
#define CL_TARGET_OPENCL_VERSION 200
#endif

#include <CL/opencl.hpp>

/** @brief Всё, что нужно для работы с выбранным устройством OpenCL. */
struct ClDevice {
    cl::Platform platform;        ///< Выбранная платформа (драйвер).
    cl::Device device;            ///< Выбранное устройство (видеокарта).
    cl::Context context;          ///< Контекст на этом устройстве.
    cl::CommandQueue queue;       ///< Очередь команд (порядок выполнения -- как отправлено).
    bool glSharing = false;       ///< `true`, если контекст общий с OpenGL (CL-GL interop).
};

/**
 * @brief Выбирает устройство и создаёт контекст и очередь.
 *
 * Сначала перебирает все платформы и пытается получить контекст, общий с текущим контекстом
 * OpenGL (тогда кадр можно писать прямо в текстуру окна). Если не вышло -- берёт первое GPU,
 * а при его отсутствии любое устройство, и кадр придётся читать на CPU.
 *
 * @note OpenGL-контекст окна должен быть текущим.
 * @param[out] out Результат.
 * @return true, если устройство найдено.
 */
bool createClDevice(ClDevice& out);

#endif //GRAFICRENDER_CL_DEVICE_H
