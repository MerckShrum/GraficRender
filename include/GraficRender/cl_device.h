/**
 * @file cl_device.h
 * @brief Выбор устройства OpenCL и создание контекста (по возможности общего с OpenGL)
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

/** @brief Устройство OpenCL и его контекст */
struct ClDevice {
    cl::Platform platform;        ///< Выбранная платформа
    cl::Device device;            ///< Выбранное устройство
    cl::Context context;
    cl::CommandQueue queue;       ///< Очередь команд в порядке отправки
    bool glSharing = false;       ///< Общий контекст OpenCL и OpenGL
};

/**
 * @brief Создаёт контекст и очередь, предпочитая устройство с CL-GL interop, затем GPU и затем любое устройство
 * @note OpenGL-контекст окна должен быть текущим
 * @param[out] out Результат
 * @return true, если устройство найдено
 */
bool createClDevice(ClDevice& out);

#endif // GRAFICRENDER_CL_DEVICE_H
