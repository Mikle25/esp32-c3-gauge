#include "display_manager.h"
#include <Wire.h>
#include <string.h>

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

OBDParameter *findParamByPid(uint16_t pid);

// Внешние переменные из main.cpp и ble_manager — НЕ ТРОГАЕМ
extern DeviceState deviceState;
extern volatile uint8_t currentPage;
extern volatile boolean connected;

void initDisplay()
{
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(400000);
    if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS))
        for (;;)
            ;
}

// Ширина текста в пикселях для стандартного встроенного шрифта.
static uint8_t textWidth(const char *str, uint8_t size)
{
    uint8_t charW = (size == 1) ? 6 : (size == 2) ? 12
                                  : (size == 3)   ? 18
                                                  : 24;
    return strlen(str) * charW;
}

void showBootLogo()
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    // "BMW" крупно по центру
    display.setTextSize(3);
    const char *logo = "BMW";
    uint8_t lw = textWidth(logo, 3);
    display.setCursor((128 - lw) / 2, 18);
    display.print(logo);

    // Подпись снизу
    display.setTextSize(1);
    display.setCursor(0, 50);
    display.print("  GAUGE v2.0");

    display.display();
    delay(2000);
}

// Выбор иконки статус-бара в зависимости от состояния устройства
static const unsigned char *getStatusIcon()
{
    if (connected)
        return icon_check;

    switch (deviceState)
    {
    case STATE_WAIT_RESCAN:
        return icon_sleep;
    case STATE_SCANNING:
    case STATE_CONNECTING:
    case STATE_INIT:
    default:
        return icon_search;
    }
}

// --- состояние анимации заголовка ---
static uint32_t scrollLastMs   = 0;
static uint16_t scrollOffset   = 0;
static uint8_t  scrollPage     = 0xFF;
static const uint32_t SCROLL_PERIOD_MS = 30;   // 1 px за 30 мс ≈ 33 px/s

// Статус-бар (верхние 11 пикселей)
static void drawStatusBar()
{
    display.setTextSize(1);

    // Иконка 8x8
    const unsigned char *icon = getStatusIcon();
    display.drawBitmap(0, 0, icon, 8, 8, SSD1306_WHITE);

    // Номер страницы (справа) — считаем заранее, чтобы знать ширину
    char pageBuf[8];
    snprintf(pageBuf, sizeof(pageBuf), "%d/%d", currentPage + 1, totalPages);
    uint8_t pw = textWidth(pageBuf, 1);

    // Границы области заголовка
    const uint8_t titleX     = 12;               // после иконки
    const uint8_t titleRight = 128 - pw - 4;     // 2px отступ + запас
    const uint8_t titleW     = (titleRight > titleX) ? (titleRight - titleX) : 0;

    const String &label = displayPages[currentPage].label;
    const uint8_t charW = 6;                     // ширина символа при size 1
    const uint8_t labelW = label.length() * charW;

    if (titleW == 0 || labelW <= titleW)
    {
        // Помещается — статично
        display.setCursor(titleX, 0);
        display.print(label);
    }
    else
    {
        // Карусель: label + "  •  " + label + "  •  " ...
        const char *sep = "   ";            // '·' в кодировке дисплея
        const uint8_t sepLen = 5;
        const uint8_t sepW   = sepLen * charW;
        const uint16_t fullW = (uint16_t)labelW + sepW;

        // Скорость: 33 мс/пиксель ≈ 30 px/s
        const uint16_t offset = (uint16_t)((millis() / 33) % fullW);

        // Рисуем два периода, чтобы окно всегда было заполнено
        const int16_t x1 = (int16_t)titleX - (int16_t)offset;
        const int16_t x2 = x1 + fullW;

        // Клипованный вывод строки, начиная с пикселя x
        auto drawClipped = [&](const char *s, uint8_t len, int16_t x)
        {
            for (uint8_t i = 0; i < len; i++)
            {
                int16_t cx = x + (int16_t)i * charW;
                if (cx + charW <= titleX) continue;   // левее окна
                if (cx >= titleRight)     break;      // правее окна (дальше только хуже)
                if (cx < 0 || cx > 127)   continue;   // за границей экрана
                display.setCursor(cx, 0);
                display.write(s[i]);
            }
        };

        // То же для String
        auto drawClippedStr = [&](const String &s, int16_t x)
        {
            const uint8_t n = s.length();
            for (uint8_t i = 0; i < n; i++)
            {
                int16_t cx = x + (int16_t)i * charW;
                if (cx + charW <= titleX) continue;
                if (cx >= titleRight)     break;
                if (cx < 0 || cx > 127)   continue;
                display.setCursor(cx, 0);
                display.write(s.charAt(i));
            }
        };

        drawClippedStr(label, x1);
        drawClipped(sep,   sepLen, x1 + labelW);
        drawClippedStr(label, x2);
        drawClipped(sep,   sepLen, x2 + labelW);
    }

    // Номер страницы (справа)
    display.setCursor(128 - pw - 2, 0);
    display.print(pageBuf);

    // Линия-разделитель
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);
}

// Вспомогательная: форматирование значения в buf
static void formatValue(char *buf, size_t sz, OBDParameter *param)
{
    if (param->value < -200.0f)
        snprintf(buf, sz, "---");
    else if (param->decimals == 0)
        snprintf(buf, sz, "%.0f", param->value);
    else if (param->decimals == 1)
        snprintf(buf, sz, "%.1f", param->value);
    else
        snprintf(buf, sz, "%.2f", param->value);
}

// Рисует одну строку параметра (Layout 2): units крайний слева, значение крайнее справа.
static void drawRow(OBDParameter *p, uint8_t y, uint8_t rowH, uint8_t valueSize)
{
    char buf[16];
    formatValue(buf, sizeof(buf), p);

    uint8_t valueW = textWidth(buf, valueSize);

    // Единицы измерения — по левому краю, стандартным шрифтом.
    if (p->units && p->units[0] != '\0')
    {
        display.setTextSize(1);
        display.setCursor(2, y + 8);
        display.print(p->units);
    }

    // Значение — по правому краю.
    display.setTextSize(valueSize);
    uint8_t valueH = (valueSize == 2) ? 16 : 8;
    uint8_t valueY = y + (rowH - valueH) / 2;
    display.setCursor(128 - valueW - 2, valueY);
    display.print(buf);
}

// Layout 1: один параметр с крупным значением
static void drawLayout1(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);
    OBDParameter *p = findParamByPid(page.paramPids[0]);
    if (!p)
        return;

    // Лейбл + units стандартным шрифтом сверху по центру
    display.setTextSize(1);
    uint8_t lw = textWidth(p->label, 1);
    uint8_t uw = (p->units && p->units[0] != '\0') ? textWidth(p->units, 1) + 1 : 0;
    uint8_t totalW = lw + uw;
    uint8_t x0 = (128 - totalW) / 2;
    if (x0 > 126)
        x0 = 2;

    display.setCursor(x0, 15);
    display.print(p->label);
    if (p->units && p->units[0] != '\0')
    {
        display.setCursor(x0 + lw + 1, 15);
        display.print(p->units);
    }

    // Крупное значение по центру
    char buf[16];
    formatValue(buf, sizeof(buf), p);
    display.setTextSize(4);
    uint8_t vw = textWidth(buf, 4);
    display.setCursor((128 - vw) / 2, 28);
    display.print(buf);
}

// Layout 2: две строки
static void drawLayout2(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);
    const uint8_t rowH = 28;

    for (uint8_t i = 0; i < 2; i++)
    {
        uint8_t y = 12 + i * rowH;
        OBDParameter *p = findParamByPid(page.paramPids[i]);
        if (!p)
            continue;

        if (i > 0) {
            y -= 2; // Поднимаем вторую строку на 2 пикселя, чтобы линия была между строками
            display.drawLine(0, y, 128, y, SSD1306_WHITE);
        }
            

        drawRow(p, y, rowH, 2);
    }
}

// Layout 3: один верхний параметр + два нижних
static void drawLayout3(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);

    char buf[16];

    // 1-й параметр (верхняя половина: 128x26)
    OBDParameter *p1 = findParamByPid(page.paramPids[0]);
    if (p1)
    {
        formatValue(buf, sizeof(buf), p1);

        display.setTextSize(1);
        if (p1->units && p1->units[0] != '\0')
        {
            display.setCursor(2, 15);
            display.print(p1->units);
        }

        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor((128 - vw) / 2, 18);
        display.print(buf);
    }

    display.drawLine(0, 38, 128, 38, SSD1306_WHITE); // Горизонтальный разделитель
    display.drawLine(64, 38, 64, 64, SSD1306_WHITE); // Вертикальный разделитель снизу

    // 2-й параметр (слева внизу: 64x26)
    OBDParameter *p2 = findParamByPid(page.paramPids[1]);
    if (p2)
    {
        formatValue(buf, sizeof(buf), p2);

        display.setTextSize(1);
        if (p2->units && p2->units[0] != '\0')
        {
            display.setCursor(2, 42);
            display.print(p2->units);
        }

        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor((64 - vw) / 2, 46);
        display.print(buf);
    }

    // 3-й параметр (справа внизу: 64x26)
    OBDParameter *p3 = findParamByPid(page.paramPids[2]);
    if (p3)
    {
        formatValue(buf, sizeof(buf), p3);

        display.setTextSize(1);
        if (p3->units && p3->units[0] != '\0')
        {
            display.setCursor(66, 42);
            display.print(p3->units);
        }

        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor(64 + (64 - vw) / 2, 46);
        display.print(buf);
    }
}

// Layout 4: сетка 2x2
static void drawLayout4(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);

    display.drawLine(64, 12, 64, 64, SSD1306_WHITE); // Вертикальная
    display.drawLine(0, 38, 128, 38, SSD1306_WHITE); // Горизонтальная

    char buf[16];

    for (uint8_t i = 0; i < 4; i++)
    {
        OBDParameter *p = findParamByPid(page.paramPids[i]);
        if (!p)
            continue;

        formatValue(buf, sizeof(buf), p);

        uint8_t col = i % 2;
        uint8_t row = i / 2;

        uint16_t xCell = col * 64;
        uint16_t yCell = (row == 0) ? 12 : 38;

        // Единицы измерения в левом верхнем углу ячейки.
        display.setTextSize(1);
        if (p->units && p->units[0] != '\0')
        {
            uint8_t unitsY = (row == 0) ? (yCell + 4) : (yCell + 5);
            display.setCursor(xCell + 2, unitsY);
            display.print(p->units);
        }

        // Значение: по горизонтали по центру ячейки, ниже центра по вертикали.
        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor(xCell + (64 - vw) / 2, yCell + 8);
        display.print(buf);
    }
}

void updateDisplay()
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    drawStatusBar();

    DisplayPage activePage = displayPages[currentPage];

    switch (activePage.paramCount)
    {
    case 1:
        drawLayout1(activePage);
        break;
    case 2:
        drawLayout2(activePage);
        break;
    case 3:
        drawLayout3(activePage);
        break;
    case 4:
        drawLayout4(activePage);
        break;
    default:
        break;
    }
    display.display();
}