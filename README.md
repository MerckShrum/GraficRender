# GraficRender

Кадр рендерится **OpenCL**, на экран он выводится через **OpenGL** из видеопамяти.

## Документация

WIP

[//]: # (- [docs/ARCHITECTURE.md]&#40;docs/ARCHITECTURE.md&#41; -- архитектура)

[//]: # (- [docs/SCENE_FORMAT.md]&#40;docs/SCENE_FORMAT.md&#41; -- формат .gscene)

## Структура

| Путь | Назначение |
|---|---|
| `src/main.cpp` | точка входа и главный цикл |
| `window`, `camera_controller` | окно SDL/OpenGL, управление камерой |
| `scene.h`, `scene_loader`, `terrain` | данные сцены, чтение `.gscene`, рельеф |
| `gpu_types.h`, `gpu_pack` | упаковка сцены в структуры для GPU |
| `cl_device`, `cl_renderer`, `src/render_kernel.cl` | OpenCL: устройство, буферы, ядра |
| `gl_presenter` | вывод готового кадра через OpenGL |
| `paths` | поиск файлов |

## Управление

| Клавиши / мышь | Действие |
|---|---|
| W / S | вперёд / назад вдоль взгляда |
| A / D | влево / вправо |
| Пробел / Ctrl | вверх / вниз по мировой вертикали |
| Shift | ускорение |
| Q / E | крен |
| Левая кнопка мыши + движение | поворот камеры |
| Esc | выход |

## Сборка и запуск

WIP
