#pragma once
#include <stdint.h>

// Состояние меню — общее для всех дисплеев (меняется из app/input_handler).
enum MenuScreen
{
    MENU_MAIN,
    MENU_PROFILES,
    MENU_ERRORS,
    MENU_ERROR_RESULT,
    MENU_HEALTH
};

extern bool menuActive;
extern MenuScreen menuScreen;
extern uint8_t menuCursor;
extern uint8_t errorListCursor;

constexpr uint8_t MAIN_MENU_COUNT = 8;
extern const char *const mainMenuItems[MAIN_MENU_COUNT]; // PROFILES, ERRORS, HEALTH, RECORD, SEND LOGS, SYNC, UPDATE, EXIT
constexpr uint8_t MENU_RECORD = 3; // его подпись рисуется по состоянию записи
