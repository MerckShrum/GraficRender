/**
 * @file scene_loader.h
 * @brief Чтение сцены из текстового файла .gscene.
 */
#ifndef GRAFICRENDER_SCENE_LOADER_H
#define GRAFICRENDER_SCENE_LOADER_H

#include "scene.h"
#include <string>

/**
 * @brief Загружает сцену из файла, генерирует рельеф и ставит объекты на землю.
 *
 * Последовательность: разбор файла -> проверка данных ->
 * buildTerrain() -> snapObjectsToTerrain().
 *
 * @param[in]  path  Путь к файлу сцены.
 * @param[out] scene Результат (должен быть пустой сценой).
 * @param[out] error Человекочитаемая причина при неудаче (с номером строки, если применимо).
 * @return true, если сцена загружена; иначе false и заполненный error.
 */
bool loadScene(const std::string& path, Scene& scene, std::string& error);

#endif //GRAFICRENDER_SCENE_LOADER_H
