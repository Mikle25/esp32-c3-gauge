#pragma once
#include "ui/display.h"

// Драйвер круглого TFT GC9A01 240x240 (SPI) на LVGL. Компилируется только при DISPLAY_TFT.
// Железо и LVGL-glue: tft_display.cpp. Сами экраны (дизайн): tft_screens.cpp.
class TftDisplay : public IDisplay
{
public:
    void begin() override;
    void showBootLogo() override;
    void showMessage(const char *text) override;
    void render() override;
};
