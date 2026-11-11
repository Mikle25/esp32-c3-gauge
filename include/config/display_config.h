#pragma once

// Выбор дисплея задаётся окружением PlatformIO (platformio.ini):
//   -D DISPLAY_OLED  — SSD1306 128x64 по I2C (по умолчанию)
//   -D DISPLAY_TFT   — круглый GC9A01 240x240 по SPI (1.28")
#if !defined(DISPLAY_OLED) && !defined(DISPLAY_TFT)
#define DISPLAY_OLED
#endif
#if defined(DISPLAY_OLED) && defined(DISPLAY_TFT)
#error "Выберите только один дисплей: DISPLAY_OLED или DISPLAY_TFT"
#endif
