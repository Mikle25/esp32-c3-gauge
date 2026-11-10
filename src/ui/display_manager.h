#pragma once
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

extern Adafruit_SSD1306 display;

void initDisplay();
void showBootLogo();
void updateDisplay();

// ---- состояние меню ----
enum MenuScreen
{
    MENU_MAIN,
    MENU_PROFILES,
    MENU_ERRORS,
    MENU_ERROR_RESULT
};

extern bool menuActive;
extern MenuScreen menuScreen;
extern uint8_t menuCursor;
extern uint8_t errorListCursor;
extern const uint8_t MAIN_MENU_COUNT;

void drawMenu();
