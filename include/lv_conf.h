// Конфигурация LVGL 9.x (используется только в окружении tft).
// Всё, что не указано, берётся из значений по умолчанию (lv_conf_internal.h).
#if 1 /* включить конфиг */

#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

// Память — обычная куча (ESP32 heap), draw-буфер задаётся в коде драйвера
#define LV_USE_STDLIB_MALLOC  LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING  LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_OS             LV_OS_NONE

#define LV_USE_LOG 0

// Тик задаётся через lv_tick_set_cb(millis) в драйвере
#define LV_DEF_REFR_PERIOD 33

// Шрифты (каждый добавляет размер прошивки — включайте только нужные)
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_22 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_30 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_FONT_DEFAULT       &lv_font_montserrat_14

// Виджеты: по умолчанию включены все; отключаем тяжёлое ненужное
#define LV_USE_DEMO_WIDGETS 0

#endif /*LV_CONF_H*/
#endif
