#pragma once
#include "config/display_config.h"

#if defined(DISPLAY_TFT)
#include <lvgl.h>
#include <stdint.h>

// Векторные иконки для TFT (рисуются примитивами LVGL, масштабируются под размер объекта,
// цвет берётся из style line_color). Без картинок во флеше и без шрифтов.

enum IconType : uint8_t
{
    ICON_NONE = 0,
    ICON_TURBO,     // турбина — давление наддува / MAP
    ICON_OIL,       // маслёнка с каплей — давление, температура, уровень масла
    ICON_COOLANT,   // термометр в жидкости — охлаждающая жидкость
    ICON_GEARBOX,   // шестерня — АКПП
    ICON_INTAKE,    // термометр и поток воздуха — впускной воздух
    ICON_FUEL,      // колонка — топливо
    ICON_BATTERY,   // аккумулятор
    ICON_SPEED,     // спидометр
};

lv_obj_t *iconCreate(lv_obj_t *parent);
void iconSet(lv_obj_t *icon, IconType type, int16_t size, lv_color_t color);

// Какая иконка подходит параметру (ICON_NONE — оставить текст единиц)
IconType iconForPid(uint16_t pid);
#endif
