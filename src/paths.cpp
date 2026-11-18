/**
 * @file paths.cpp
 * @brief Реализация поиска файлов.
 */
#include "GraficRender/paths.h"

#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

std::string executableDirectory() {
#ifdef _WIN32
    char buffer[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    const std::string path(buffer, buffer + n);
    const auto slash = path.find_last_of("\\/");
    return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
#elif defined(__linux__)
    char buffer[4096];
    const ssize_t n = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (n <= 0) return ".";
    const std::string path(buffer, buffer + n);
    const auto slash = path.find_last_of('/');
    return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
#else
    return ".";
#endif
}

std::string findExistingFile(const std::vector<std::string>& candidates) {
    for (const std::string& path : candidates) {
        if (path.empty())
            continue;
        std::ifstream probe(path);
        if (probe.is_open())
            return path;
    }
    return {};
}

std::string readTextFile(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open())
        return {};
    std::stringstream ss;
    ss << file.rdbuf();
    return ss.str();
}
