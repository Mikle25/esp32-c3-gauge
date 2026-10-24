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

// Ширина текста в пикселях (приблизительно, без getTextBounds)
static uint8_t textWidth(const char *str, uint8_t size)
{
    uint8_t charW = (size == 1) ? 6 : (size == 2) ? 12
                                  : (size == 3)   ? 18
                                                  : 24;
    return strlen(str) * charW;
}

// Разбивает подпись по пробелам на максимум две строки.
static uint8_t splitLabel(const char *label, const uint8_t size,
                          const uint8_t maxWidthPx,
                          char *line1, size_t sz1,
                          char *line2, size_t sz2)
{
    line1[0] = '\0';
    line2[0] = '\0';

    if (!label || label[0] == '\0')
        return 0;

    if (textWidth(label, size) <= maxWidthPx)
    {
        strncpy(line1, label, sz1 - 1);
        line1[sz1 - 1] = '\0';
        return 1;
    }

    size_t n = strlen(label);
    size_t split = 0;

    char prefix[32];
    size_t prefixMax = sizeof(prefix) - 1;
    for (size_t i = 0; i < n; i++)
    {
        if (label[i] != ' ')
            continue;

        size_t len = i < prefixMax ? i : prefixMax;
        strncpy(prefix, label, len);
        prefix[len] = '\0';

        if (textWidth(prefix, size) <= maxWidthPx)
            split = i;
    }

    if (split == 0)
    {
        strncpy(line1, label, sz1 - 1);
        line1[sz1 - 1] = '\0';
        return 1;
    }

    size_t line1Len = split < sz1 - 1 ? split : sz1 - 1;
    strncpy(line1, label, line1Len);
    line1[line1Len] = '\0';

    const char *rest = label + split;
    while (*rest == ' ')
        rest++;
    strncpy(line2, rest, sz2 - 1);
    line2[sz2 - 1] = '\0';

    return 2;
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

// МОДЕРНИЗИРОВАНО: Отрисовка стильного инверсного статус-бара (верхние 11 пикселей)
static void drawStatusBar()
{

    display.setTextSize(1);

    // Иконка 8x8 (рисуем инверсно — черным по белому)
    const unsigned char *icon = getStatusIcon();
    display.drawBitmap(0, 0, icon, 8, 8, SSD1306_WHITE);

    // Заголовок страницы
    display.setCursor(12, 0);
    display.print(displayPages[currentPage].label);

    // Номер страницы (справа)
    char pageBuf[8];
    snprintf(pageBuf, sizeof(pageBuf), "%d/%d", currentPage + 1, totalPages);
    uint8_t pw = textWidth(pageBuf, 1);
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

// Обрезает строку так, чтобы её ширина не превышала maxWidthPx.
static void truncateToWidth(char *str, uint8_t size, uint8_t maxWidthPx)
{
    uint8_t charW = (size == 1) ? 6 : (size == 2) ? 12
                                                  : 18;
    uint8_t maxChars = maxWidthPx / charW;
    if (strlen(str) > maxChars)
        str[maxChars] = '\0';
}

// Рисует одну строку параметра: подпись слева, значение справа.
static void drawRow(OBDParameter *p, uint8_t y, uint8_t rowH, uint8_t valueSize)
{
    char buf[16];
    formatValue(buf, sizeof(buf), p);

    uint8_t valueW = textWidth(buf, valueSize);
    uint8_t valueX = 126 - valueW;

    int available = (int)valueX - 2 - 4;
    if (available < 12)
        available = 12;

    char line1[32];
    char line2[32];
    uint8_t lines = splitLabel(p->label, 1, (uint8_t)available,
                               line1, sizeof(line1), line2, sizeof(line2));

    if (rowH < 18)
        lines = 1;

    truncateToWidth(line1, 1, (uint8_t)available);
    if (lines == 2)
        truncateToWidth(line2, 1, (uint8_t)available);

    display.setTextSize(1);
    uint8_t blockH = lines * 8;
    uint8_t labelY = y + (rowH - blockH) / 2;
    display.setCursor(2, labelY);
    display.print(line1);
    if (p->units && p->units[0] != '\0')
    {
        display.setCursor(2 + textWidth(line1, 1) + 1, labelY);
        display.print(p->units);
    }
    if (lines == 2)
    {
        display.setCursor(2, labelY + 8);
        display.print(line2);
    }

    display.setTextSize(valueSize);
    uint8_t valueH = (valueSize == 2) ? 16 : 8;
    uint8_t valueY = y + (rowH - valueH) / 2;
    display.setCursor(valueX, valueY);
    display.print(buf);
}

// МОДЕРНИЗИРОВАНО Layout 1: Максимальный фокус и идеальное выравнивание по центру
static void drawLayout1(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);
    OBDParameter *p = findParamByPid(page.paramPids[0]);
    if (!p)
        return;

    // Метка параметра — аккуратно сверху по центру
    display.setTextSize(1);
    uint8_t lw = textWidth(p->label, 1);
    uint8_t uw = (p->units && p->units[0] != '\0') ? textWidth(p->units, 1) + 1 : 0;
    uint8_t totalW = lw + uw;
    display.setCursor((128 - totalW) / 2, 15);
    display.print(p->label);
    if (p->units && p->units[0] != '\0')
    {
        display.setCursor((128 - totalW) / 2 + lw + 1, 15);
        display.print(p->units);
    }

    // Огромное значение ровно по центру оставшегося окна
    char buf[16];
    formatValue(buf, sizeof(buf), p);
    display.setTextSize(4);
    uint8_t vw = textWidth(buf, 4);
    display.setCursor((128 - vw) / 2, 28);
    display.print(buf);
}

// МОДЕРНИЗИРОВАНО Layout 2: Четкое разделение двух крупных строк
static void drawLayout2(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);
    const uint8_t rowH = 25;

    for (uint8_t i = 0; i < 2; i++)
    {
        uint8_t y = 12 + i * rowH;
        OBDParameter *p = findParamByPid(page.paramPids[i]);
        if (!p)
            continue;

        if (i > 0)
            display.drawLine(0, y, 128, y, SSD1306_WHITE);

        drawRow(p, y, rowH, 2); // Значение крупного размера (size 2)
    }
}

// Модернизированная функция для идеального центрирования текста по вертикали и горизонтали
static void printCentered(const char *text, uint16_t xCell, uint16_t yCell, uint16_t wCell, uint16_t hCell, uint8_t textSize)
{
    // В стандартном шрифте Adafruit_GFX:
    // size 1 = 6x8px, size 2 = 12x16px
    uint8_t charW = (textSize == 1) ? 6 : 12;
    uint8_t charH = (textSize == 1) ? 8 : 16;

    uint16_t textW = strlen(text) * charW;

    // Вычисляем стартовые координаты для центра
    int16_t x = xCell + (wCell - textW) / 2;
    int16_t y = yCell + (hCell - charH) / 2;

    // Защита от выхода за левую границу ячейки
    if (x < xCell)
        x = xCell;

    display.setTextSize(textSize);
    display.setCursor(x, y);
    display.print(text);
}

// МОДЕРНИЗИРОВАНО Layout 3 (Асимметричный): Все значения крупным размером 2
static void drawLayout3(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);

    // 1-й параметр (Главный, верхняя половина экрана: 128x26 пикселей)
    OBDParameter *p1 = findParamByPid(page.paramPids[0]);
    if (p1)
    {
        char buf[16];
        formatValue(buf, sizeof(buf), p1);

        // Лейбл мелкий слева вверху
        display.setTextSize(1);
        display.setCursor(2, 14);
        display.print(p1->label);
        if (p1->units && p1->units[0] != '\0')
        {
            display.setCursor(2 + textWidth(p1->label, 1) + 1, 14);
            display.print(p1->units);
        }

        // Значение КРУПНОЕ (размер 2) по центру верхней зоны
        // Смещаем зону вниз на 8px (высота лейбла), чтобы значение не перекрывало текст
        printCentered(buf, 0, 12 + 6, 128, 20, 2);
    }

    display.drawLine(0, 38, 128, 38, SSD1306_WHITE); // Горизонтальный разделитель
    display.drawLine(64, 38, 64, 64, SSD1306_WHITE); // Вертикальный разделитель снизу

    char buf[16];

    // 2-й параметр (Слева внизу: зона 64x26 пикселей)
    OBDParameter *p2 = findParamByPid(page.paramPids[1]);
    if (p2)
    {
        formatValue(buf, sizeof(buf), p2);

        display.setTextSize(1);
        display.setCursor(2, 40);
        display.print(p2->label);
        if (p2->units && p2->units[0] != '\0')
        {
            display.setCursor(2 + textWidth(p2->label, 1) + 1, 40);
            display.print(p2->units);
        }

        // Крупное значение по центру нижнего левого квадрата
        printCentered(buf, 0, 38 + 6, 64, 20, 2);
    }

    // 3-й параметр (Справа внизу: зона 64x26 пикселей)
    OBDParameter *p3 = findParamByPid(page.paramPids[2]);
    if (p3)
    {
        formatValue(buf, sizeof(buf), p3);

        display.setTextSize(1);
        display.setCursor(66, 40);
        display.print(p3->label);
        if (p3->units && p3->units[0] != '\0')
        {
            display.setCursor(66 + textWidth(p3->label, 1) + 1, 40);
            display.print(p3->units);
        }

        // Крупное значение по центру нижнего правого квадрата
        printCentered(buf, 64, 38 + 6, 64, 20, 2);
    }
}

// МОДЕРНИЗИРОВАНО Layout 4: Сетка 2х2, лейблы размер 1, значения КРУПНЫЕ размер 2
static void drawLayout4(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);

    // Сетка разделителей (Каждая ячейка строго 64х26 пикселей)
    display.drawLine(64, 12, 64, 64, SSD1306_WHITE); // Вертикальная
    display.drawLine(0, 38, 128, 38, SSD1306_WHITE); // Горизонтальная

    char buf[16];

    for (uint8_t i = 0; i < 4; i++)
    {
        OBDParameter *p = findParamByPid(page.paramPids[i]);
        if (!p)
            continue;

        formatValue(buf, sizeof(buf), p);

        // Расчет геометрии квадрантов
        uint8_t col = i % 2;
        uint8_t row = i / 2;

        uint16_t xCell = col * 64;
        uint16_t yCell = 12 + (row * 26);

        // 1. Отрисовка названия параметра (Размер 1) вверху ячейки
        display.setTextSize(1);
        display.setCursor(xCell + 2, yCell + 2);

        char labelTmp[16];
        strncpy(labelTmp, p->label, sizeof(labelTmp) - 1);
        labelTmp[sizeof(labelTmp) - 1] = '\0';
        truncateToWidth(labelTmp, 1, 60); // Обрезаем по ширине ячейки
        display.print(labelTmp);

        if (p->units && p->units[0] != '\0')
        {
            display.setCursor(xCell + 2 + textWidth(labelTmp, 1) + 1, yCell + 2);
            display.print(p->units);
        }

        // 2. Отрисовка КРУПНОГО значения (Размер 2).
        // Смещаем расчетную зону для центрирования на 8 пикселей вниз (yCell + 8)
        // и уменьшаем доступную высоту до 18 пикселей, чтобы цифры
        // встали идеально ровно под текстовым лейблом и отцентрировались по горизонтали.
        printCentered(buf, xCell, yCell + 8, 64, 18, 2);
    }
}

void updateDisplay()
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    // Рисуем наш обновленный инверсный статус-бар
    drawStatusBar();

    DisplayPage activePage = displayPages[currentPage];

    // Динамическое распределение шаблонов в зависимости от числа параметров
    switch (activePage.paramCount)
    {
    case 1:
        drawLayout1(activePage);
        break;
    case 2:
        drawLayout2(activePage);
        break;
    case 3:
        drawLayout3(activePage); // Теперь у 3-х параметров свой уникальный макет
        break;
    case 4:
        drawLayout4(activePage); // Четыре параметра выводятся аккуратной матрицей
        break;
    default:
        break;
    }
    display.display();
}