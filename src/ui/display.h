#pragma once

// Интерфейс дисплея. Драйверы: ui/oled (SSD1306) и ui/tft (GC9A01).
// Какой собирается — решает config/display_config.h (флаг окружения PlatformIO).
// Драйвер читает состояние приложения (профили, значения PID, меню) и рисует его по-своему.
class IDisplay
{
public:
    virtual ~IDisplay() {}
    virtual void begin() = 0;                         // инициализация железа
    virtual void showBootLogo() = 0;                  // заставка (блокирующая, при старте)
    virtual void showMessage(const char *text) = 0;   // одиночное сообщение (например, сон)
    virtual void render() = 0;                        // отрисовать кадр (вызывается ~30 раз/с)
};

IDisplay &getDisplay();   // активный драйвер (display_factory.cpp)

// Короткие обёртки для приложения
inline void initDisplay()               { getDisplay().begin(); }
inline void showBootLogo()              { getDisplay().showBootLogo(); }
inline void showDisplayMessage(const char *t) { getDisplay().showMessage(t); }
inline void updateDisplay()             { getDisplay().render(); }
