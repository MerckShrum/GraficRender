/**
 * @file paths.h
 * @brief Поиск файлов рядом с программой (ядро OpenCL, сцена).
 */
#ifndef GRAFICRENDER_PATHS_H
#define GRAFICRENDER_PATHS_H

#include <string>
#include <vector>

/**
 * @brief Папка, в которой лежит исполняемый файл.
 *
 * Рядом с ним CMake кладет render_kernel.cl и scene.gscene, поэтому поиск ресурсов не
 * зависит от рабочей папки запуска.
 *
 * @return Путь к папке без завершающего разделителя или "." если определить не удалось.
 */
std::string executableDirectory();

/**
 * @brief Возвращает первый существующий и читаемый путь из списка.
 * @param candidates Пути в порядке приоритета.
 * @return Найденный путь или пустая строка, если подходящих нет.
 */
std::string findExistingFile(const std::vector<std::string>& candidates);

/**
 * @brief Читает файл целиком как текст.
 * @param path Путь к файлу.
 * @return Содержимое файла или пустая строка, если открыть не удалось.
 */
std::string readTextFile(const std::string& path);

#endif //GRAFICRENDER_PATHS_H
