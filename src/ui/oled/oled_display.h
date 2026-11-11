#pragma once
#include "ui/display.h"

// Драйвер SSD1306 128x64 (I2C). Компилируется только при DISPLAY_OLED.
class OledDisplay : public IDisplay
{
public:
    void begin() override;
    void showBootLogo() override;
    void showMessage(const char *text) override;
    void render() override;
};
