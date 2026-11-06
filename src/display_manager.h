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