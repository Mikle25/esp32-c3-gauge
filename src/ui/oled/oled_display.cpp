#include "ui/oled/oled_display.h"
#include "ui/oled/icons.h"
#include "ui/menu_state.h"
#include "ui/ui_common.h"
#include "health/health_monitor.h"
#include "config/hardware_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "obd/dtc.h"
#include "obd/dtc_text.h"
#include "obd/pid_database.h"
#include "trip/trip_log.h"
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include <string.h>

static Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// Передача кадра по I2C занимает ~23 мс и блокирует loop, поэтому шлём только изменившийся кадр.
static void present()
{
    static uint8_t sent[SCREEN_WIDTH * SCREEN_HEIGHT / 8];
    static unsigned long sentMs = 0;
    unsigned long now = millis();
    // раз в секунду шлём и неизменный: экран восстановится после помехи по питанию или I2C
    if (now - sentMs < OLED_REFRESH_MS && memcmp(sent, display.getBuffer(), sizeof(sent)) == 0)
        return;
    memcpy(sent, display.getBuffer(), sizeof(sent));
    sentMs = now;
    display.display();
}

static uint8_t textWidth(const char *str, uint8_t size)
{
    uint8_t charW = (size == 1) ? 6 : (size == 2) ? 12
                                  : (size == 3)   ? 18
                                                  : 24;
    return strlen(str) * charW;
}

static void drawBootLogo()
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    display.setTextSize(3);
    const char *logo = "BMW";
    uint8_t lw = textWidth(logo, 3);
    display.setCursor((128 - lw) / 2, 18);
    display.print(logo);

    display.setTextSize(1);
    display.setCursor(0, 50);
    display.print("Performance");

    present();
    delay(2000);
}

static const unsigned char *getStatusIcon()
{
    switch (getLinkStatus())
    {
    case LINK_CONNECTED:
        return icon_check;
    case LINK_WAITING:
        return icon_sleep;
    default:
        return icon_search;
    }
}

// Идёт запись журнала: мигающая точка левее значка связи и тревоги
static void drawRecordDot()
{
    if (tripActive() && blinkPhaseOn())
        display.fillCircle(SCREEN_WIDTH - 24, 3, 3, SSD1306_WHITE);
}

// Индикатор связи — правый верхний угол (8x8)
static void drawLinkIcon()
{
    display.drawBitmap(SCREEN_WIDTH - 8, 0, getStatusIcon(), 8, 8, SSD1306_WHITE);
}

// Тревога: баннер внизу (инвертированная полоса) либо мигающий "!" слева от значка связи
static void drawAlert()
{
    AlertView v = getAlertView();
    if (v.banner)
    {
        display.fillRect(0, SCREEN_HEIGHT - 11, SCREEN_WIDTH, 11, SSD1306_WHITE);
        display.setTextColor(SSD1306_BLACK);
        display.setTextSize(1);
        display.setCursor(2, SCREEN_HEIGHT - 9);
        display.print(v.critical ? "!! " : "! ");
        display.print(v.text);
        display.setTextColor(SSD1306_WHITE);
    }
    else if (v.glyph && (v.critical ? blinkPhaseOn() : true))
    {
        display.setTextSize(1);
        display.setCursor(SCREEN_WIDTH - 16, 0);
        display.print('!');
    }
}

// ---------- переход между страницами ----------
// При смене страницы на OVERLAY_MS показываются название и точки-индикатор,
// затем страница «въезжает» справа за SLIDE_MS.
static constexpr uint32_t OVERLAY_MS = 1200;
static constexpr uint32_t SLIDE_MS   = 200;
static constexpr uint8_t  SLIDE_PX   = 48;
static constexpr uint8_t  MAX_DOTS   = 14;

static uint8_t shownProfile = 0xFF, shownPage = 0xFF;
static uint32_t overlayUntil = 0;   // millis(), до которого виден оверлей
static uint32_t slideUntil = 0;     // millis(), до которого идёт въезд страницы

// Название: крупно (size 2) если помещается, иначе size 1 с переносом по словам на 2 строки
static void drawOverlay()
{
    String text = getCurrentPage().label;
    text.trim();

    const uint8_t cols1 = SCREEN_WIDTH / 6;   // символов в строке size 1
    String lines[2];
    uint8_t nLines = 1;
    uint8_t size = 1;

    if (text.length() * 12 <= SCREEN_WIDTH)
    {
        size = 2;
        lines[0] = text;
    }
    else if (text.length() <= cols1)
    {
        lines[0] = text;
    }
    else
    {
        // перенос по последнему пробелу, влезающему в строку
        int cut = text.lastIndexOf(' ', cols1);
        if (cut <= 0)
            cut = cols1;
        lines[0] = text.substring(0, cut);
        lines[1] = text.substring(cut);
        lines[1].trim();
        if (lines[1].length() > cols1)
            lines[1] = lines[1].substring(0, cols1);
        nLines = 2;
    }

    const uint8_t lineH = 8 * size;
    const uint8_t blockH = nLines * lineH + (nLines - 1) * 2;
    uint8_t y = 22 - blockH / 2;
    display.setTextSize(size);
    for (uint8_t i = 0; i < nLines; i++)
    {
        display.setCursor((SCREEN_WIDTH - textWidth(lines[i].c_str(), size)) / 2, y);
        display.print(lines[i]);
        y += lineH + 2;
    }

    // точки: текущая — залитая, остальные — маленькие кольца
    uint8_t total = min((uint8_t)MAX_DOTS, profiles[currentProfile].pageCount);
    const uint8_t step = 10;
    int16_t x = (SCREEN_WIDTH - (total - 1) * step) / 2;
    for (uint8_t i = 0; i < total; i++, x += step)
    {
        if (i == currentPage)
            display.fillCircle(x, 52, 3, SSD1306_WHITE);
        else
            display.drawCircle(x, 52, 2, SSD1306_WHITE);
    }
}

// Сдвиг уже нарисованного кадра вправо на dx пикселей (буфер SSD1306 — по 128 байт на страницу из 8 строк)
static void shiftFrameRight(uint8_t dx)
{
    if (dx == 0 || dx >= SCREEN_WIDTH)
        return;
    uint8_t *buf = display.getBuffer();
    for (uint8_t pg = 0; pg < SCREEN_HEIGHT / 8; pg++)
    {
        uint8_t *row = buf + pg * SCREEN_WIDTH;
        memmove(row + dx, row, SCREEN_WIDTH - dx);
        memset(row, 0, dx);
    }
}

// Подпись параметра (label из базы PID) и единицы мелким шрифтом (size 1, 6x8 — минимальный)
static bool hasLabel(const OBDParameter *p) { return p->label && p->label[0] != '\0'; }
static bool hasUnits(const OBDParameter *p) { return p->units && p->units[0] != '\0'; }

// Одна строка «LABEL units» с левого края x
static void drawHeader(const OBDParameter *p, bool showLabel, int16_t x, int16_t y)
{
    bool lbl = showLabel && hasLabel(p);
    display.setTextSize(1);
    display.setCursor(x, y);
    if (lbl)
        display.print(p->label);
    if (hasUnits(p))
    {
        if (lbl)
            display.print(' ');
        display.print(p->units);
    }
}

// Строка в layout 2: слева подпись и под ней единицы (две строки по 8 px = высота значения),
// справа значение; если нет ни подписи, ни единиц — значение по центру
static void drawRow(const OBDParameter *p, bool showLabel, uint8_t y, uint8_t rowH, uint8_t valueSize)
{
    char buf[16];
    formatValue(buf, sizeof(buf), p);

    uint8_t valueW = textWidth(buf, valueSize);
    uint8_t valueH = (valueSize == 2) ? 16 : 8;
    uint8_t valueY = y + (rowH - valueH) / 2;

    bool lbl = showLabel && hasLabel(p);
    if (lbl || hasUnits(p))
    {
        display.setTextSize(1);
        if (lbl && hasUnits(p))
        {
            display.setCursor(2, valueY);
            display.print(p->label);
            display.setCursor(2, valueY + 8);
            display.print(p->units);
        }
        else
        {
            display.setCursor(2, valueY + (valueH - 8) / 2);
            display.print(lbl ? p->label : p->units);
        }
        display.setTextSize(valueSize);
        display.setCursor(SCREEN_WIDTH - valueW - 2, valueY);
        display.print(buf);
    }
    else
    {
        display.setTextSize(valueSize);
        display.setCursor((SCREEN_WIDTH - valueW) / 2, valueY);
        display.print(buf);
    }
}

static void drawLayout1(DisplayPage &page)
{
    OBDParameter *p = findParamByPid(pageOledPid(page, 0));
    if (!p)
        return;

    drawHeader(p, pageShowLabel(page, pageOledPid(page, 0)), 2, 0);

    char buf[16];
    formatValue(buf, sizeof(buf), p);
    display.setTextSize(4);
    uint8_t vw = textWidth(buf, 4);
    display.setCursor((SCREEN_WIDTH - vw) / 2, 16);
    display.print(buf);
}

static void drawLayout2(DisplayPage &page)
{
    const uint8_t rowH = 32;
    const uint8_t ROW2_SHIFT_Y = 3;   // параметры чуть ниже центра строки; разделитель на месте
    display.drawLine(0, rowH, SCREEN_WIDTH, rowH, SSD1306_WHITE);

    for (uint8_t i = 0; i < 2; i++)
    {
        OBDParameter *p = findParamByPid(pageOledPid(page, i));
        if (p)
            drawRow(p, pageShowLabel(page, pageOledPid(page, i)), i * rowH + ROW2_SHIFT_Y, rowH, 2);
    }
}

// Ячейка: подпись и единицы в левом верхнем углу, значение (size 2) по центру ячейки
static void drawCell(const OBDParameter *p, bool showLabel, int16_t x, int16_t y, int16_t w, int16_t h)
{
    char buf[16];
    formatValue(buf, sizeof(buf), p);
    drawHeader(p, showLabel, x + 2, y + 2);
    display.setTextSize(2);
    uint8_t vw = textWidth(buf, 2);
    display.setCursor(x + (w - vw) / 2, y + 12 + (h - 32) / 2 + 2);
    display.print(buf);
}

static void drawLayout3(DisplayPage &page)
{
    const uint8_t half = SCREEN_WIDTH / 2;
    display.drawLine(0, 32, SCREEN_WIDTH, 32, SSD1306_WHITE);
    display.drawLine(half, 32, half, SCREEN_HEIGHT - 1, SSD1306_WHITE);

    // верхний — на всю ширину; значение по центру
    OBDParameter *p1 = findParamByPid(pageOledPid(page, 0));
    if (p1)
    {
        char buf[16];
        formatValue(buf, sizeof(buf), p1);
        drawHeader(p1, pageShowLabel(page, pageOledPid(page, 0)), 2, 2);
        display.setTextSize(2);
        display.setCursor((SCREEN_WIDTH - textWidth(buf, 2)) / 2, 8);
        display.print(buf);
    }

    OBDParameter *p2 = findParamByPid(pageOledPid(page, 1));
    if (p2)
        drawCell(p2, pageShowLabel(page, pageOledPid(page, 1)), 0, 33, half, 31);
    OBDParameter *p3 = findParamByPid(pageOledPid(page, 2));
    if (p3)
        drawCell(p3, pageShowLabel(page, pageOledPid(page, 2)), half + 1, 33, half - 1, 31);
}

static void drawLayout4(DisplayPage &page)
{
    const uint8_t half = SCREEN_WIDTH / 2;
    display.drawLine(half, 0, half, SCREEN_HEIGHT - 1, SSD1306_WHITE);
    display.drawLine(0, 32, SCREEN_WIDTH, 32, SSD1306_WHITE);

    for (uint8_t i = 0; i < 4; i++)
    {
        OBDParameter *p = findParamByPid(pageOledPid(page, i));
        if (!p)
            continue;
        int16_t x = (i % 2) ? half + 1 : 0;
        int16_t y = (i / 2) ? 33 : 0;
        drawCell(p, pageShowLabel(page, pageOledPid(page, i)), x, y, (i % 2) ? half - 1 : half, 31);
    }
}

// Прокручиваемый список под заголовком: 4 строки, мигающий курсор
static void drawRows(const char *const *items, uint8_t count, uint8_t cursor)
{
    const uint8_t rows = 4, lineH = 12, y0 = 14;
    uint8_t first = (cursor >= rows) ? cursor - rows + 1 : 0;
    for (uint8_t i = 0; i < rows && first + i < count; i++)
    {
        uint8_t idx = first + i, y = y0 + i * lineH;
        if (idx == cursor && blinkPhaseOn())
        {
            display.setCursor(0, y);
            display.print(">");
        }
        display.setCursor(10, y);
        display.print(items[idx]);
    }
}

static void drawMenuMain()
{
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("MENU");
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

    // RECORD по состоянию: идёт запись — "STOP" и время, кончилось место — пометка
    char record[16];
    if (tripActive())
        snprintf(record, sizeof(record), "STOP %02lu:%02lu", (unsigned long)(tripElapsedS() / 60 % 100), (unsigned long)(tripElapsedS() % 60));
    else
        snprintf(record, sizeof(record), tripStorageFull() ? "RECORD (FULL)" : "RECORD");
    const char *items[MAIN_MENU_COUNT];
    for (uint8_t i = 0; i < MAIN_MENU_COUNT; i++)
        items[i] = (i == MENU_RECORD) ? record : mainMenuItems[i];
    drawRows(items, MAIN_MENU_COUNT, menuCursor);
}

static void drawMenuProfiles()
{
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("PROFILES");
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

    const uint8_t lineH = 11;
    const uint8_t y0 = 12;
    uint8_t visible = (64 - y0) / lineH;
    uint8_t total = totalProfiles + 1; // +1 для BACK

    uint8_t first = 0;
    if (menuCursor >= visible)
        first = menuCursor - visible + 1;

    for (uint8_t i = 0; i < visible && (first + i) < total; i++)
    {
        uint8_t idx = first + i;
        uint8_t y = y0 + i * lineH;

        if (idx == menuCursor)
        {
            bool on = blinkPhaseOn();
            if (on)
            {
                display.setCursor(0, y);
                display.print(">");
            }
        }

        if (idx < totalProfiles)
        {
            // Профиль
            display.setCursor(8, y);
            display.print(idx == currentProfile ? "*" : " ");
            display.setCursor(16, y);
            display.print(profiles[idx].name);
        }
        else
        {
            // BACK
            display.setCursor(10, y);
            display.print("BACK");
        }
    }
}

static void drawMenuErrors()
{
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("DME ERRORS");
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

    if (dtcScanActive)
    {
        // Анимация сканирования
        display.setCursor(0, 20);
        display.print("Scanning");
        uint8_t dots = (millis() / 300) % 4;
        for (uint8_t i = 0; i < dots; i++)
            display.print(".");

        // Простой прогресс-бар (анимация, не реальный прогресс)
        uint8_t w = (millis() / 20) % 100;
        display.drawRect(10, 40, 108, 10, SSD1306_WHITE);
        display.fillRect(12, 42, w, 6, SSD1306_WHITE);
        return;
    }

    // Кнопки SCAN / BACK
    const uint8_t lineH = 14;
    uint8_t y = 20;

    // SCAN
    if (menuCursor == 0)
    {
        bool on = blinkPhaseOn();
        if (on)
        {
            display.setCursor(0, y);
            display.print(">");
        }
    }
    display.setCursor(10, y);
    display.print("SCAN");

    // BACK
    y += lineH;
    if (menuCursor == 1)
    {
        bool on = blinkPhaseOn();
        if (on)
        {
            display.setCursor(0, y);
            display.print(">");
        }
    }
    display.setCursor(10, y);
    display.print("BACK");
}

// Строка длиннее экрана едет справа налево по кругу
static void drawScrolling(const char *text, int16_t y)
{
    const int16_t width = (int16_t)(strlen(text) * 6); // шрифт 6 пикселей на знак
    display.setTextWrap(false);
    if (width <= SCREEN_WIDTH)
    {
        display.setCursor(0, y);
        display.print(text);
    }
    else
    {
        const int16_t gap = 32;
        const int16_t x = -(int16_t)((millis() / SCROLL_PERIOD_MS) % (uint32_t)(width + gap));
        display.setCursor(x, y);
        display.print(text);
        display.setCursor(x + width + gap, y);
        display.print(text);
    }
    display.setTextWrap(true);
}

static void drawMenuErrorResult()
{
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("ERRORS");
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

    if (dtcCount == 0)
    {
        display.setCursor(0, 24);
        display.print("NO ERRORS");
        display.setCursor(0, 44);
        display.print("[BACK]");
        return;
    }

    // Список кодов; нижняя строка — описание выбранного
    const uint8_t lineH = 10;
    const uint8_t y0 = 12;
    const uint8_t textY = 56;
    uint8_t visible = (textY - y0) / lineH;

    uint8_t first = 0;
    if (errorListCursor >= visible)
        first = errorListCursor - visible + 1;

    for (uint8_t i = 0; i < visible && (first + i) < dtcCount; i++)
    {
        uint8_t idx = first + i;
        uint8_t y = y0 + i * lineH;

        if (idx == errorListCursor)
        {
            bool on = blinkPhaseOn();
            if (on)
            {
                display.setCursor(0, y);
                display.print(">");
            }
        }

        char buf[8];
        snprintf(buf, sizeof(buf), "%06lX", (unsigned long)dtcCode(idx));
        display.setCursor(10, y);
        display.print(buf);

        // Статус: C = confirmed (bit3), P = pending (bit2)
        display.setCursor(50, y);
        display.print(dtcStatusChar(idx));
    }

    if (errorListCursor < dtcCount)
        drawScrolling(dtcText(dtcCode(errorListCursor)), textY);
}

static void drawMenuHealth()
{
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("HEALTH");
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

    const uint8_t rows = 4, lineH = 12, y0 = 14;
    uint8_t total = (uint8_t)healthListCount() + 1; // + BACK
    uint8_t first = (menuCursor >= rows) ? menuCursor - rows + 1 : 0;
    char buf[24];
    for (uint8_t i = 0; i < rows && first + i < total; i++)
    {
        uint8_t idx = first + i, y = y0 + i * lineH;
        if (idx == menuCursor && blinkPhaseOn())
        {
            display.setCursor(0, y);
            display.print(">");
        }
        healthItemText(idx, buf, sizeof(buf));
        display.setCursor(10, y);
        display.print(buf);
    }
}

static void drawMenu()
{
    switch (menuScreen)
    {
    case MENU_MAIN:
        drawMenuMain();
        break;
    case MENU_PROFILES:
        drawMenuProfiles();
        break;
    case MENU_ERRORS:
        drawMenuErrors();
        break;
    case MENU_ERROR_RESULT:
        drawMenuErrorResult();
        break;
    case MENU_HEALTH:
        drawMenuHealth();
        break;
    }
}

static void drawFrame()
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    if (menuActive)
    {
        drawMenu();
        present();
        return;
    }

    uint32_t now = millis();
    if (shownProfile != currentProfile || shownPage != currentPage)
    {
        bool first = (shownProfile == 0xFF);
        shownProfile = currentProfile;
        shownPage = currentPage;
        if (!first)
        {
            overlayUntil = now + OVERLAY_MS;
            slideUntil = overlayUntil + SLIDE_MS;
        }
    }

    if ((int32_t)(overlayUntil - now) > 0)
    {
        drawOverlay();
        drawLinkIcon();
        drawRecordDot();
        drawAlert();
        present();
        return;
    }

    DisplayPage &activePage = getCurrentPage();

    switch (pageParamCount(activePage))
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

    // въезд страницы справа (ease-out)
    if ((int32_t)(slideUntil - now) > 0)
    {
        uint32_t left = slideUntil - now;                      // SLIDE_MS → 0
        uint32_t t = SLIDE_MS - left;                          // 0 → SLIDE_MS
        uint32_t inv = SLIDE_MS - t;
        uint32_t dx = (uint32_t)SLIDE_PX * inv * inv / ((uint32_t)SLIDE_MS * SLIDE_MS);
        shiftFrameRight((uint8_t)dx);
    }

    drawLinkIcon();
    drawRecordDot();
    drawAlert();
    present();
}
// ============================================================
//  IDisplay
// ============================================================
void OledDisplay::begin()
{
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(400000);
    if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS))
        for (;;)
            ;
}

void OledDisplay::showBootLogo()
{
    drawBootLogo();
}

void OledDisplay::showMessage(const char *text)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 20);
    display.print(text);
    present();
}

void OledDisplay::render()
{
    drawFrame();
}

void OledDisplay::showList(const char *title, const char *const *items, uint8_t count, uint8_t cursor)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print(title);
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);
    drawRows(items, count, cursor);
    present();
}

void OledDisplay::showProgress(const char *title, uint8_t percent)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 8);
    display.print(title);
    display.drawRect(10, 30, 108, 12, SSD1306_WHITE);
    display.fillRect(14, 32, percent, 8, SSD1306_WHITE);
    display.setCursor(52, 50);
    display.print(percent);
    display.print('%');
    present();
}
