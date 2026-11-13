#pragma once
#include "config/display_config.h"

#if defined(DISPLAY_TFT)
#include <lvgl.h>
#include <stdint.h>

// Векторные иконки для TFT (рисуются примитивами LVGL, масштабируются под размер объекта,
// цвет берётся из style line_color). Без картинок во флеше и без шрифтов.

#include "ui/icon_map.h"

lv_obj_t *iconCreate(lv_obj_t *parent);
void iconSet(lv_obj_t *icon, IconType type, int16_t size, lv_color_t color);

#endif
