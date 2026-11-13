#pragma once
#include <stdint.h>

// Общие для OLED и TFT: список иконок и соответствие PID -> иконка.
// TFT рисует их векторами (ui/tft/tft_icons.cpp), OLED — битмапами (ui/oled/icons_bitmap.h,
// генерируется tools/gen_oled_icons.py из тех же форм).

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
    ICON_RPM,       // тахометр — обороты
    ICON_THROTTLE,  // педаль газа
    ICON_LAMBDA,    // λ — лямбда-зонд / смесь
    ICON_CATALYST,  // катализатор
    ICON_MAF,       // поток воздуха (MAF)
    ICON_RAIL,      // топливная рейка / форсунка — давление топлива
    ICON_TEMP,      // универсальный термометр
    ICON_PRESSURE,  // манометр
    ICON_OIL_LEVEL, // масло с уровнем (щуп)
    ICON_ENGINE,    // двигатель
    ICON_TRIM,      // коррекция топлива (±)
    ICON_VOLTAGE,   // молния — напряжение
    ICON_LOAD,      // нагрузка двигателя
    ICON_AMBIENT,   // наружная температура / атм. давление
    ICON_COUNT,     // служебный: число иконок (должен быть последним)
};

// Какая иконка подходит параметру (ICON_NONE — без иконки)
IconType iconForPid(uint16_t pid);
