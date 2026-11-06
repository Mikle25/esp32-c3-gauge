#include "display_manager.h"
#include <Wire.h>
#include <string.h>

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

OBDParameter *findParamByPid(uint16_t pid);

extern DeviceState deviceState;
extern volatile uint8_t currentPage;
extern volatile boolean connected;

static uint32_t scrollLastMs = 0;
static uint16_t scrollOffset = 0;
static uint8_t scrollPage = 0xFF;
static const uint32_t SCROLL_PERIOD_MS = 30;

bool menuActive = false;
uint8_t menuCursor = 0;

void initDisplay()
{
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(400000);
    if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS))
        for (;;)
            ;
}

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

    display.setTextSize(3);
    const char *logo = "BMW";
    uint8_t lw = textWidth(logo, 3);
    display.setCursor((128 - lw) / 2, 18);
    display.print(logo);

    display.setTextSize(1);
    display.setCursor(0, 50);
    display.print("Performance");

    display.display();
    delay(2000);
}

static const unsigned char *getStatusIcon()
{
    if (connected) return icon_check;
    switch (deviceState)
    {
    case STATE_WAIT_RESCAN: return icon_sleep;
    default:                return icon_search;
    }
}

static void drawStatusBar()
{
    display.setTextSize(1);

    const unsigned char *icon = getStatusIcon();
    display.drawBitmap(0, 0, icon, 8, 8, SSD1306_WHITE);

    char pageBuf[8];
    snprintf(pageBuf, sizeof(pageBuf), "%d/%d",
             currentPage + 1,
             profiles[currentProfile].pageCount);
    uint8_t pw = textWidth(pageBuf, 1);

    const uint8_t titleX = 12;
    const uint8_t titleRight = 128 - pw - 4;
    const uint8_t titleW = (titleRight > titleX) ? (titleRight - titleX) : 0;

    const String &label = getCurrentPage().label;
    const uint8_t charW = 6;
    const uint8_t labelW = label.length() * charW;

    if (titleW == 0 || labelW <= titleW)
    {
        display.setCursor(titleX, 0);
        display.print(label);
        scrollPage = 0xFF;
        scrollOffset = 0;
    }
    else
    {
        const char *sep = "   ";
        const uint8_t sepLen = 5;
        const uint8_t sepW = sepLen * charW;
        const uint16_t fullW = (uint16_t)labelW + sepW;

        const uint32_t now = millis();
        if (scrollPage != currentPage)
        {
            scrollPage = currentPage;
            scrollOffset = 0;
            scrollLastMs = now;
        }
        if (now - scrollLastMs >= SCROLL_PERIOD_MS)
        {
            uint32_t steps = (now - scrollLastMs) / SCROLL_PERIOD_MS;
            scrollLastMs += steps * SCROLL_PERIOD_MS;
            scrollOffset = (uint16_t)((scrollOffset + steps) % fullW);
        }

        const int16_t x1 = (int16_t)titleX - (int16_t)scrollOffset;
        const int16_t x2 = x1 + fullW;

        auto drawClipped = [&](const char *s, uint8_t len, int16_t x)
        {
            for (uint8_t i = 0; i < len; i++)
            {
                int16_t cx = x + (int16_t)i * charW;
                if (cx + charW <= titleX) continue;
                if (cx >= titleRight)     break;
                if (cx < 0 || cx > 127)   continue;
                display.setCursor(cx, 0);
                display.write(s[i]);
            }
        };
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
        drawClipped(sep, sepLen, x1 + labelW);
        drawClippedStr(label, x2);
        drawClipped(sep, sepLen, x2 + labelW);
    }

    display.setCursor(128 - pw - 2, 0);
    display.print(pageBuf);
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);
}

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

static void drawRow(OBDParameter *p, uint8_t y, uint8_t rowH, uint8_t valueSize)
{
    char buf[16];
    formatValue(buf, sizeof(buf), p);

    uint8_t valueW = textWidth(buf, valueSize);
    bool hasUnits = (p->units && p->units[0] != '\0');

    display.setTextSize(valueSize);
    uint8_t valueH = (valueSize == 2) ? 16 : 8;
    uint8_t valueY = y + (rowH - valueH) / 2;

    if (!hasUnits)
    {
        display.setCursor((128 - valueW) / 2, valueY);
        display.print(buf);
    }
    else
    {
        const char *leftText = hasUnits ? p->units : p->label;
        if (leftText && leftText[0] != '\0')
        {
            display.setTextSize(1);
            display.setCursor(2, y + 9);
            display.print(leftText);
        }
        display.setTextSize(valueSize);
        display.setCursor(128 - valueW - 2, valueY);
        display.print(buf);
    }
}

static void drawLayout1(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);
    OBDParameter *p = findParamByPid(page.paramPids[0]);
    if (!p) return;

    display.setTextSize(1);
    display.setCursor(2, 15);
    display.print(p->units);

    char buf[16];
    formatValue(buf, sizeof(buf), p);
    display.setTextSize(4);
    uint8_t vw = textWidth(buf, 4);
    display.setCursor((128 - vw) / 2, 28);
    display.print(buf);
}

static void drawLayout2(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);
    const uint8_t rowH = 30;

    for (uint8_t i = 0; i < 2; i++)
    {
        uint8_t y = 10 + i * rowH;
        OBDParameter *p = findParamByPid(page.paramPids[i]);
        if (!p) continue;

        if (i > 0)
        {
            y -= 3;
            display.drawLine(0, y, 128, y, SSD1306_WHITE);
        }
        drawRow(p, y, rowH, 2);
    }
}

static void drawLayout3(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);
    char buf[16];

    OBDParameter *p1 = findParamByPid(page.paramPids[0]);
    if (p1)
    {
        formatValue(buf, sizeof(buf), p1);
        display.setTextSize(1);
        if (p1->units && p1->units[0] != '\0')
        {
            display.setCursor(2, 12);
            display.print(p1->units);
        }
        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor((128 - vw) / 2, 20);
        display.print(buf);
    }

    display.drawLine(0, 37, 128, 37, SSD1306_WHITE);
    display.drawLine(64, 37, 64, 64, SSD1306_WHITE);

    OBDParameter *p2 = findParamByPid(page.paramPids[1]);
    if (p2)
    {
        formatValue(buf, sizeof(buf), p2);
        display.setTextSize(1);
        if (p2->units && p2->units[0] != '\0')
        {
            display.setCursor(2, 39);
            display.print(p2->units);
        }
        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor((66 - vw) / 2, 50);
        display.print(buf);
    }

    OBDParameter *p3 = findParamByPid(page.paramPids[2]);
    if (p3)
    {
        formatValue(buf, sizeof(buf), p3);
        display.setTextSize(1);
        if (p3->units && p3->units[0] != '\0')
        {
            display.setCursor(66, 39);
            display.print(p3->units);
        }
        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor(66 + (65 - vw) / 2, 50);
        display.print(buf);
    }
}

static void drawLayout4(DisplayPage &page)
{
    display.fillRect(0, 12, 128, 52, SSD1306_BLACK);

    display.drawLine(64, 12, 64, 64, SSD1306_WHITE);
    display.drawLine(0, 38, 128, 38, SSD1306_WHITE);

    char buf[16];

    for (uint8_t i = 0; i < 4; i++)
    {
        OBDParameter *p = findParamByPid(page.paramPids[i]);
        if (!p) continue;

        formatValue(buf, sizeof(buf), p);

        uint8_t col = i % 2;
        uint8_t row = i / 2;
        uint16_t xCell = col * 62;
        uint16_t yCell = (row == 0) ? 10 : 38;

        display.setTextSize(1);
        if (p->units && p->units[0] != '\0')
        {
            uint8_t unitsY = (row == 0) ? (yCell + 2) : (yCell + 3);
            display.setCursor(xCell == 0 ? 0 : xCell + 4, unitsY);
            display.print(p->units);
        }

        display.setTextSize(2);
        uint8_t vw = textWidth(buf, 2);
        display.setCursor(xCell == 0 ? (66 - vw) / 2 : xCell + (72 - vw) / 2, yCell + 12);
        display.print(buf);
    }
}

void drawMenu()
{
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("PROFILE");
    display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

    const uint8_t lineH = 11;
    const uint8_t y0 = 12;
    uint8_t visible = (64 - y0) / lineH;
    uint8_t total = totalProfiles;

    uint8_t first = 0;
    if (menuCursor >= visible)
        first = menuCursor - visible + 1;

    for (uint8_t i = 0; i < visible && (first + i) < total; i++)
    {
        uint8_t idx = first + i;
        uint8_t y = y0 + i * lineH;

        if (idx == menuCursor)
        {
            bool on = (millis() / MENU_BLINK_MS) % 2;
            if (on)
            {
                display.setCursor(0, y);
                display.print(">");
            }
        }

        display.setCursor(8, y);
        display.print(idx == currentProfile ? "*" : " ");

        display.setCursor(16, y);
        display.print(profiles[idx].name);
    }
}

void updateDisplay()
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    if (menuActive)
    {
        drawMenu();
        display.display();
        return;
    }

    drawStatusBar();

    DisplayPage &activePage = getCurrentPage();

    switch (pageParamCount(activePage))
    {
    case 1: drawLayout1(activePage); break;
    case 2: drawLayout2(activePage); break;
    case 3: drawLayout3(activePage); break;
    case 4: drawLayout4(activePage); break;
    default: break;
    }
    display.display();
}