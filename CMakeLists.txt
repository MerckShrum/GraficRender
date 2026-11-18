cmake_minimum_required(VERSION 3.16)
project(GraficRender CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(OUT_DIR "${CMAKE_SOURCE_DIR}/build")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${OUT_DIR}")


if(WIN32)
    if(NOT MSYS2_ROOT)
        set(MSYS2_ROOT "$ENV{MSYSTEM_PREFIX}")
        if(NOT MSYS2_ROOT)
            set(MSYS2_ROOT "C:/msys64/clang64")
        endif()
    endif()
    file(TO_CMAKE_PATH "${MSYS2_ROOT}" MSYS2_ROOT)
    list(APPEND CMAKE_PREFIX_PATH "${MSYS2_ROOT}")
endif()

find_path(OPENCL_INCLUDE_DIR CL/opencl.hpp)
find_path(SDL2_INCLUDE_DIR SDL2/SDL.h)
find_library(OPENCL_LIBRARY OpenCL)
find_library(SDL2_LIBRARY SDL2)
find_library(SDL2MAIN_LIBRARY SDL2main)
find_library(OPENGL_LIBRARY NAMES opengl32 OpenGL GL)

foreach(var OPENCL_INCLUDE_DIR SDL2_INCLUDE_DIR OPENCL_LIBRARY SDL2_LIBRARY OPENGL_LIBRARY)
    if(NOT ${var})
        message(FATAL_ERROR "ERROR: Not found ${var}")
    endif()
endforeach()

file(GLOB SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_executable(${PROJECT_NAME} ${SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE include ${OPENCL_INCLUDE_DIR} ${SDL2_INCLUDE_DIR})
target_link_libraries(${PROJECT_NAME} PRIVATE ${OPENCL_LIBRARY} ${SDL2_LIBRARY} ${OPENGL_LIBRARY})
if(SDL2MAIN_LIBRARY)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${SDL2MAIN_LIBRARY})
endif()

add_custom_target(copy_assets ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/src/render_kernel.cl" "${OUT_DIR}/render_kernel.cl"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/assets/scene.gscene" "${OUT_DIR}/scene.gscene"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/requirements.txt" "${OUT_DIR}/requirements.txt")
add_dependencies(${PROJECT_NAME} copy_assets)

if(WIN32)
    foreach(dll SDL2.dll libc++.dll libunwind.dll libwinpthread-1.dll OpenCL.dll)
        if(EXISTS "${MSYS2_ROOT}/bin/${dll}")
            add_custom_command(TARGET copy_assets POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MSYS2_ROOT}/bin/${dll}" "${OUT_DIR}/${dll}")
        endif()
    endforeach()
endif()
