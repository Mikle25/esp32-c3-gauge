#include "display_manager.h"
#include <Wire.h>

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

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
}

// Ширина текста в пикселях (приблизительно, без getTextBounds)
static uint8_t textWidth(const char *str, uint8_t size)
{
    uint8_t charW = (size == 1) ? 6 : (size == 2) ? 12 : (size == 3) ? 18 : 24;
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
    display.print("  GAUGE v1.0");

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

// Отрисовка одного параметра: label над значением, с очисткой области
static void drawParamBox(uint8_t x, uint8_t y, uint8_t w, uint8_t h,
                          const char *label, float value, uint8_t valueSize)
{
    // Очищаем область box'а
    display.fillRect(x, y, w, h, SSD1306_BLACK);

    // Label вверху, значение центрируется в оставшейся области
    uint8_t labelH = 8;               // size=1
    uint8_t gap = 2;                  // отступ между label и value
    uint8_t valueH = valueSize * 8;   // высота значения
    uint8_t valueAreaTop = y + labelH + gap;
    uint8_t valueAreaH = h - labelH - gap;
    uint8_t valueY = valueAreaTop + (valueAreaH - valueH) / 2;

    // Label (size=1, по центру горизонтально, вверху box'а)
    display.setTextSize(1);
    uint8_t lw = textWidth(label, 1);
    display.setCursor(x + (w - lw) / 2, y);
    display.print(label);

    // Значение (крупный шрифт, по центру горизонтально и вертикально в оставшейся области)
    display.setTextSize(valueSize);
    if (value < -200.0f)
    {
        uint8_t vw = textWidth("---", valueSize);
        display.setCursor(x + (w - vw) / 2, valueY);
        display.print("---");
    }
    else
    {
        char buf[16];
        if (valueSize >= 3)
            snprintf(buf, sizeof(buf), "%.0f", value);
        else
            snprintf(buf, sizeof(buf), "%.1f", value);
        uint8_t vw = textWidth(buf, valueSize);
        display.setCursor(x + (w - vw) / 2, valueY);
        display.print(buf);
    }
}

// Layout: 1 параметр на весь экран
static void drawLayout1(DisplayPage &page)
{
    // Очищаем область данных
    display.fillRect(0, 10, 128, 54, SSD1306_BLACK);

    // Label (size=1)
    display.setTextSize(1);
    display.setCursor(0, 12);
    display.print(page.params[0]->label);

    // Значение — крупно по центру
    if (page.params[0]->value < -200.0f)
    {
        display.setTextSize(4);
        uint8_t vw = textWidth("---", 4);
        display.setCursor((128 - vw) / 2, 28);
        display.print("---");
    }
    else
    {
        display.setTextSize(4);
        char buf[16];
        snprintf(buf, sizeof(buf), "%.0f", page.params[0]->value);
        uint8_t vw = textWidth(buf, 4);
        display.setCursor((128 - vw) / 2, 28);
        display.print(buf);
    }
}

// Layout: 2 параметра — 2 столбца
static void drawLayout2(DisplayPage &page)
{
    // Очищаем область данных
    display.fillRect(0, 10, 128, 54, SSD1306_BLACK);

    // Вертикальная линия по центру
    display.drawLine(64, 10, 64, 63, SSD1306_WHITE);

    // Левый столбец
    drawParamBox(0, 12, 63, 51,
                 page.params[0]->label.c_str(),
                 page.params[0]->value, 2);

    // Правый столбец
    drawParamBox(65, 12, 63, 51,
                 page.params[1]->label.c_str(),
                 page.params[1]->value, 2);
}

// Layout: 4 параметра — 4 квадранта
static void drawLayout4(DisplayPage &page)
{
    // Очищаем область данных
    display.fillRect(0, 10, 128, 54, SSD1306_BLACK);

    // Вертикальная и горизонтальная линии
    display.drawLine(64, 10, 64, 63, SSD1306_WHITE);
    display.drawLine(0, 37, 128, 37, SSD1306_WHITE);

    // Квадрант 1 (верх-лево)
    drawParamBox(0, 12, 63, 24,
                 page.params[0]->label.c_str(),
                 page.params[0]->value, 1);

    // Квадрант 2 (верх-право)
    drawParamBox(65, 12, 63, 24,
                 page.params[1]->label.c_str(),
                 page.params[1]->value, 1);

    // Квадрант 3 (низ-лево)
    drawParamBox(0, 39, 63, 24,
                 page.params[2]->label.c_str(),
                 page.params[2]->value, 1);

    // Квадрант 4 (низ-право) — только если 4 параметра
    if (page.paramCount == 4)
    {
        drawParamBox(65, 39, 63, 24,
                     page.params[3]->label.c_str(),
                     page.params[3]->value, 1);
    }
}

void updateDisplay()
{
    // Кэшируем последнее состояние, чтобы не перерисовывать без нужды
    static DeviceState lastDeviceState = (DeviceState)-1;
    static uint8_t lastPage = 255;
    static bool lastConnected = false;

    if (deviceState == lastDeviceState && currentPage == lastPage && connected == lastConnected)
        return; // ничего не изменилось — пропускаем

    lastDeviceState = deviceState;
    lastPage = currentPage;
    lastConnected = connected;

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