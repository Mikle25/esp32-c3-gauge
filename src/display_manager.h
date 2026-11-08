#pragma once
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "config.h"
#include "obd_parameters.h"
#include "ble_manager.h"

extern Adafruit_SSD1306 display;

void initDisplay();
void showBootLogo();
void updateDisplay();

extern bool menuActive;
extern uint8_t menuCursor;
void drawMenu();

// === ДОБАВЛЕНО: экраны меню ===
enum MenuScreen
{
    MENU_MAIN,
    MENU_PROFILES,
    MENU_ERRORS,
    MENU_ERROR_RESULT
};

extern MenuScreen menuScreen;
extern uint8_t    errorListCursor;   // курсор в списке ошибок
extern const uint8_t MAIN_MENU_COUNT;

void drawMenuMain();
void drawMenuProfiles();
void drawMenuErrors();
void drawMenuErrorResult();