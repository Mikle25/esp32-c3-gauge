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
#include "trip/trip_log.h"
#include "ui/display.h"
#include "ui/menu_state.h"
#include "update/update_mode.h"

volatile bool pageChanged = false;
unsigned long lastUserActivityTime = 0;

static volatile bool pageButtonPressed = false;
static unsigned long lastPageDebounceMs = 0;
static unsigned long pageReleasedSinceMs = 0;
static bool pageArmed = true; // следующее нажатие примем только после устойчивого отпускания

static unsigned long lastMenuDebounceMs = 0;
static bool menuBtnDown = false;
static unsigned long menuBtnDownMs = 0;
static bool menuLongFired = false;
static unsigned long menuReleasedSinceMs = 0;

static void IRAM_ATTR onPageButton() { pageButtonPressed = true; }

void initInput()
{
  pinMode(PAGE_BUTTON_PIN, INPUT_PULLDOWN); // активный уровень HIGH: сенсор или микрик на 3V3
  attachInterrupt(digitalPinToInterrupt(PAGE_BUTTON_PIN), onPageButton, RISING);
  pinMode(MENU_BUTTON_PIN, INPUT_PULLUP);
  lastUserActivityTime = millis();
}

// Нажатие ловится прерыванием (не теряется, пока loop занят подключением).
// Микрик дребезжит и при отпускании, поэтому перевзводимся только после паузы в LOW.
static bool pollPageButton(unsigned long now)
{
  bool pressed = pageButtonPressed;
  pageButtonPressed = false;

  if (pressed && pageArmed && now - lastPageDebounceMs > DEBOUNCE_DELAY_MS)
  {
    pageArmed = false;
    pageReleasedSinceMs = 0;
    lastPageDebounceMs = now;
    return true;
  }

  if (!pageArmed)
  {
    if (digitalRead(PAGE_BUTTON_PIN) == HIGH)
      pageReleasedSinceMs = 0;
    else if (pageReleasedSinceMs == 0)
      pageReleasedSinceMs = now;
    else if (now - pageReleasedSinceMs >= BUTTON_RELEASE_MS)
      pageArmed = true;
  }
  return false;
}

static ButtonEvent pollMenuButton(unsigned long now)
{
  bool isDown = (digitalRead(MENU_BUTTON_PIN) == LOW); // микрик на GND

  // Отпускание засчитываем только после устойчивой паузы: дребезг микрика иначе даёт лишний клик
  if (isDown)
    menuReleasedSinceMs = 0;
  else if (menuBtnDown)
  {
    if (menuReleasedSinceMs == 0)
      menuReleasedSinceMs = now;
    if (now - menuReleasedSinceMs < BUTTON_RELEASE_MS)
      return BUTTON_NONE;
  }

  if (isDown && !menuBtnDown)
  {
    menuBtnDown = true;
    menuBtnDownMs = now;
    menuLongFired = false;
  }
  else if (isDown && !menuLongFired)
  {
    if (now - menuBtnDownMs >= PROFILE_LONG_PRESS_MS)
    {
      menuLongFired = true;
      return BUTTON_MENU_LONG;
    }
  }
  else if (!isDown && menuBtnDown)
  {
    menuBtnDown = false;
    if (!menuLongFired && now - lastMenuDebounceMs > DEBOUNCE_DELAY_MS)
    {
      lastMenuDebounceMs = now;
      return BUTTON_MENU_SHORT;
    }
  }
  return BUTTON_NONE;
}

void clearPendingButtons() { pageButtonPressed = false; }

ButtonEvent pollButtons(unsigned long now)
{
  ButtonEvent e = pollPageButton(now) ? BUTTON_PAGE : pollMenuButton(now);
  if (e != BUTTON_NONE)
    lastUserActivityTime = now;
  return e;
}

// ---- профиль-кнопка: удержание в меню = выбор ----
static void selectProfile()
{
  switchProfile(menuCursor);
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

// RECORD: начать запись или остановить; при отказе показать причину
static void toggleRecord(unsigned long now)
{
  if (tripActive())
    tripEnd("stopped by user");
  else if (const char *refused = tripStart(now))
  {
    showDisplayMessage(refused);
    delay(RECORD_MESSAGE_MS);
    return; // меню остаётся
  }
  menuActive = false;
}

static void menuSelect(unsigned long now)
{
  switch (menuScreen)
  {
  case MENU_MAIN:
    if (menuCursor == 0)      goToMenu(MENU_PROFILES);
    else if (menuCursor == 1) goToMenu(MENU_ERRORS);
    else if (menuCursor == 2) goToMenu(MENU_HEALTH);
    else if (menuCursor == MENU_RECORD) toggleRecord(now);
    else if (menuCursor == 4) runSyncMode();      // SYNC и UPDATE не возвращаются: выход через перезагрузку
    else if (menuCursor == 5) runUpdateMode();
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

// Шаг курсора по кругу: dir = +1 вниз, -1 вверх
static uint8_t wrapStep(uint8_t cursor, uint8_t count, int dir)
{
  return (uint8_t)((cursor + count + dir) % count);
}

static void menuStep(int dir)
{
  switch (menuScreen)
  {
  case MENU_MAIN:
    menuCursor = wrapStep(menuCursor, MAIN_MENU_COUNT, dir);
    break;
  case MENU_PROFILES:
    menuCursor = wrapStep(menuCursor, totalProfiles + 1, dir); // +1 BACK
    break;
  case MENU_ERRORS:
    menuCursor = wrapStep(menuCursor, 2, dir);
    break;
  case MENU_HEALTH:
    menuCursor = wrapStep(menuCursor, healthListCount() + 1, dir); // +1 BACK
    break;
  case MENU_ERROR_RESULT:
    if (dtcCount > 0)
      errorListCursor = wrapStep(errorListCursor, dtcCount, dir);
    break;
  }
}

static void handleLongPress(unsigned long now)
{
  if (menuActive)
  {
    menuSelect(now);
    return;
  }

  menuActive = true;
  menuScreen = MENU_MAIN;
  menuCursor = 0;
  LOGI("MENU", "open");
}

void handleInput(unsigned long now)
{
  switch (pollButtons(now))
  {
  case BUTTON_PAGE: // в меню: курсор вверх
    if (menuActive)
    {
      menuStep(-1);
      break;
    }
    currentPage = (currentPage + 1) % profiles[currentProfile].pageCount;
    pageChanged = true;
    break;
  case BUTTON_MENU_SHORT: // вне меню короткий клик ничего не делает
    if (menuActive)
      menuStep(+1);
    break;
  case BUTTON_MENU_LONG:
    handleLongPress(now);
    break;
  case BUTTON_NONE:
    break;
  }
}
