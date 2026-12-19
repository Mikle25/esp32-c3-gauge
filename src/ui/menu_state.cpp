#include "ui/menu_state.h"

bool menuActive = false;
MenuScreen menuScreen = MENU_MAIN;
uint8_t menuCursor = 0;
uint8_t errorListCursor = 0;

const char *const mainMenuItems[MAIN_MENU_COUNT] = {"PROFILES", "ERRORS", "HEALTH", "RECORD", "SEND LOGS", "SYNC", "UPDATE", "EXIT"};
