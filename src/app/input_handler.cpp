#include "hal/log.h"
#include "app/input_handler.h"
#include <Arduino.h>
#include "app/device_state.h"
#include "config/hardware_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "obd/dtc.h"
#include "health/health_monitor.h"
#include "obd/obd_poller.h"
#include "ui/display.h"
#include "ui/menu_state.h"

volatile bool pageChanged = false;
unsigned long lastUserActivityTime = 0;

static volatile bool pageButtonPressed = false;
static unsigned long lastPageDebounceMs = 0;

static unsigned long lastProfileDebounceMs = 0;
static bool profileBtnDown = false;
static unsigned long profileBtnDownMs = 0;
static bool profileLongFired = false;

static void IRAM_ATTR onPageButton() { pageButtonPressed = true; }

void initInput()
{
  pinMode(TOUCH_BUTTON_PIN, INPUT_PULLDOWN);
  attachInterrupt(digitalPinToInterrupt(TOUCH_BUTTON_PIN), onPageButton, RISING);
  pinMode(PROFILE_BUTTON_PIN, INPUT_PULLUP);
  lastUserActivityTime = millis();
}

// ---- страницы: переключение страниц (в меню игнорируется) ----
static void handlePageButton(unsigned long now)
{
  if (!pageButtonPressed)
    return;
  pageButtonPressed = false;

  if (menuActive || now - lastPageDebounceMs <= DEBOUNCE_DELAY_MS)
    return;

  lastPageDebounceMs = now;
  lastUserActivityTime = now;
  currentPage = (currentPage + 1) % profiles[currentProfile].pageCount;
  pageChanged = true;
}

// ---- профиль-кнопка: удержание в меню = выбор ----
static void selectProfile()
{
  currentProfile = menuCursor;
  currentPage = 0;
  menuActive = false;
  pageChanged = true;
  if (deviceState == STATE_ACTIVE)
  {
    clearPageValues(currentPage);
    pollerPageChanged();
  }
  LOGI("PROFILE", "-> %s", profiles[currentProfile].name);
}

static void goToMenu(MenuScreen screen)
{
  menuScreen = screen;
  menuCursor = 0;
}

static void menuSelect(unsigned long now)
{
  switch (menuScreen)
  {
  case MENU_MAIN:
    if (menuCursor == 0)      goToMenu(MENU_PROFILES);
    else if (menuCursor == 1) goToMenu(MENU_ERRORS);
    else if (menuCursor == 2) goToMenu(MENU_HEALTH);
    else                      menuActive = false; // EXIT
    break;

  case MENU_PROFILES:
    if (menuCursor < totalProfiles) selectProfile();
    else                            goToMenu(MENU_MAIN); // BACK
    break;

  case MENU_ERRORS:
    if (menuCursor == 0) requestDTCs(); // SCAN
    else                 goToMenu(MENU_MAIN); // BACK
    break;

  case MENU_HEALTH:
    goToMenu(MENU_MAIN); // любое удержание = назад
    break;

  case MENU_ERROR_RESULT:
    goToMenu(MENU_ERRORS);
    errorListCursor = 0;
    dtcScanDone = false;
    resumePidPolling();
    break;
  }
}

// ---- профиль-кнопка: короткий клик в меню = курсор вниз ----
static void menuNext()
{
  switch (menuScreen)
  {
  case MENU_MAIN:
    menuCursor = (menuCursor + 1) % MAIN_MENU_COUNT;
    break;
  case MENU_PROFILES:
    menuCursor = (menuCursor + 1) % (totalProfiles + 1); // +1 BACK
    break;
  case MENU_ERRORS:
    menuCursor = (menuCursor + 1) % 2;
    break;
  case MENU_HEALTH:
    menuCursor = (menuCursor + 1) % (healthListCount() + 1); // +1 BACK
    break;
  case MENU_ERROR_RESULT:
    if (dtcCount > 0)
      errorListCursor = (errorListCursor + 1) % dtcCount;
    break;
  }
}

static void handleLongPress(unsigned long now)
{
  profileLongFired = true;
  lastUserActivityTime = now;

  if (menuActive)
  {
    menuSelect(now);
    return;
  }

  menuActive = true;
  menuScreen = MENU_MAIN;
  menuCursor = 0;
  pageButtonPressed = false;
  lastPageDebounceMs = now;
  LOGI("MENU", "open");
}

static void handleShortClick(unsigned long now)
{
  if (now - lastProfileDebounceMs <= DEBOUNCE_DELAY_MS)
    return;
  lastProfileDebounceMs = now;
  lastUserActivityTime = now;
  if (menuActive) // вне меню короткий клик ничего не делает
    menuNext();
}

static void handleProfileButton(unsigned long now)
{
  bool isDown = (digitalRead(PROFILE_BUTTON_PIN) == LOW); // микрик на GND

  if (isDown && !profileBtnDown)
  {
    profileBtnDown = true;
    profileBtnDownMs = now;
    profileLongFired = false;
  }
  else if (isDown && profileBtnDown && !profileLongFired)
  {
    if (now - profileBtnDownMs >= PROFILE_LONG_PRESS_MS)
      handleLongPress(now);
  }
  else if (!isDown && profileBtnDown)
  {
    profileBtnDown = false;
    if (!profileLongFired)
      handleShortClick(now);
    profileLongFired = false;
  }
}

void handleInput(unsigned long now)
{
  handlePageButton(now);
  handleProfileButton(now);
}
