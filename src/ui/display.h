#pragma once
#include <stdint.h>

// Интерфейс дисплея. Драйвер: ui/oled (SSD1306).
// Драйвер читает состояние приложения (профили, значения PID, меню) и рисует его по-своему.
class IDisplay
{
public:
    virtual ~IDisplay() {}
    virtual void begin() = 0;                         // инициализация железа
    virtual void showBootLogo() = 0;                  // заставка (блокирующая, при старте)
    virtual void showMessage(const char *text) = 0;   // одиночное сообщение (например, сон)
    virtual void render() = 0;                        // отрисовать кадр (вызывается ~30 раз/с)
    virtual void showList(const char *title, const char *const *items, uint8_t count, uint8_t cursor) = 0;
    virtual void showProgress(const char *title, uint8_t percent) = 0; // percent 0..100
};

IDisplay &getDisplay();   // активный драйвер (display_factory.cpp)

// Короткие обёртки для приложения
inline void initDisplay()               { getDisplay().begin(); }
inline void showBootLogo()              { getDisplay().showBootLogo(); }
inline void showDisplayMessage(const char *t) { getDisplay().showMessage(t); }
inline void updateDisplay()             { getDisplay().render(); }
