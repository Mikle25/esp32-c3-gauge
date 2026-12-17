#pragma once
#include "ui/display.h"

// Драйвер SSD1306 128x64 (I2C).
class OledDisplay : public IDisplay
{
public:
    void begin() override;
    void showBootLogo() override;
    void showMessage(const char *text) override;
    void render() override;
    void showList(const char *title, const char *const *items, uint8_t count, uint8_t cursor) override;
    void showProgress(const char *title, uint8_t percent) override;
};
