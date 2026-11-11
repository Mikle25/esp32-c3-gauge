#pragma once
#include "config/display_config.h"

#if defined(DISPLAY_TFT)
#include <lvgl.h>

// Экраны LVGL. Именно здесь меняется дизайн — драйвер железа (tft_display.cpp) не трогаем.
// Экраны читают состояние приложения (профили, PID, меню) и обновляют виджеты.

void screensCreate();      // создать все экраны (один раз, после lv_init)
void screensUpdate();      // обновить виджеты по текущему состоянию и переключить экран

lv_obj_t *screenBoot();    // заставка
void screensShowMessage(const char *text);
#endif
