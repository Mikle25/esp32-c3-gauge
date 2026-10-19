#include "display_manager.h"
#include <Wire.h>

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

OBDParameter* findParamByPid(uint16_t pid);

// Внешние переменные из main.cpp и ble_manager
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
    display.setRotation(2);
}

// Ширина текста в пикселях (приблизительно, без getTextBounds)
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

// Отрисовка статус-бара (верхние 9 пикселей)
static void drawStatusBar()
{
    display.setTextSize(1); // ВАЖНО: сбрасываем размер шрифта!

    // Иконка 8x8
    const unsigned char *icon = getStatusIcon();
    display.drawBitmap(0, 0, icon, 8, 8, SSD1306_WHITE);

    // Заголовок страницы
    display.setCursor(12, 0);
    display.print(displayPages[currentPage].label);

    // Номер страницы (справа)
    display.setCursor(104, 0);
    display.printf("%d/%d", currentPage + 1, totalPages);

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

// Исправленный Layout 1
static void drawLayout1(DisplayPage &page)
{
    display.fillRect(0, 10, 128, 54, SSD1306_BLACK);
    OBDParameter *p = findParamByPid(page.paramPids[0]);
    if (!p) return;

    display.setTextSize(1);
    display.setCursor(0, 12);
    display.print(p->label);

    char buf[16];
    formatValue(buf, sizeof(buf), p);
    display.setTextSize(4);
    uint8_t vw = textWidth(buf, 4);
    display.setCursor((128 - vw) / 2, 28);
    display.print(buf);
}

// Исправленный Layout 2
static void drawLayout2(DisplayPage &page)
{
    display.fillRect(0, 10, 128, 54, SSD1306_BLACK);
    const uint8_t rowH = 27; 
    
    for (uint8_t i = 0; i < 2; i++)
    {
        uint8_t y = 10 + i * rowH;
        OBDParameter *p = findParamByPid(page.paramPids[i]);
        if (!p) continue;

        if (i > 0) display.drawLine(0, y, 128, y, SSD1306_WHITE);

        display.setTextSize(1);
        display.setCursor(2, y + 10);
        display.print(p->label);

        char buf[16];
        formatValue(buf, sizeof(buf), p);
        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor(126 - vw, y + 6);
        display.print(buf);
    }
}

// Исправленный Layout 4
static void drawLayout4(DisplayPage &page)
{
    display.fillRect(0, 10, 128, 54, SSD1306_BLACK);
    uint8_t rowH = (page.paramCount == 3) ? 18 : 13; 
    
    for (uint8_t i = 0; i < page.paramCount; i++)
    {
        uint8_t y = 10 + i * rowH;
        OBDParameter *p = findParamByPid(page.paramPids[i]);
        if (!p) continue;

        if (i > 0) display.drawLine(0, y, 128, y, SSD1306_WHITE);

        display.setTextSize(1);
        display.setCursor(2, y + (rowH - 8) / 2);
        display.print(p->label);

        char buf[16];
        formatValue(buf, sizeof(buf), p);
        uint8_t vw = textWidth(buf, 1);
        display.setCursor(126 - vw, y + (rowH - 8) / 2);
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
    case 4:
        drawLayout4(activePage);
        break;
    default:
        break;
    }

    display.display();
}