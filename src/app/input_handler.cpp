#include "hal/log.h"
#include "app/input_handler.h"
#include <Arduino.h>
#include "app/device_state.h"
#include "config/hardware_config.h"
#include "config/obd_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "obd/dtc.h"
#include "health/health_monitor.h"
#include "obd/obd_poller.h"
#include "obd/pid_database.h"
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
static bool pageHeld = false;
static bool pageLongFired = false;
static unsigned long pageDownMs = 0;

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
// Короткое нажатие засчитывается при отпускании, долгое — по истечении PROFILE_LONG_PRESS_MS.
// Микрик дребезжит и при отпускании, поэтому отпускание принимаем после паузы в LOW.
static ButtonEvent pollPageButton(unsigned long now)
{
  bool pressed = pageButtonPressed;
  pageButtonPressed = false;

  if (!pageHeld)
  {
    if (pressed && pageArmed && now - lastPageDebounceMs > DEBOUNCE_DELAY_MS)
    {
      pageHeld = true;
      pageArmed = false;
      pageLongFired = false;
      pageDownMs = lastPageDebounceMs = now;
      pageReleasedSinceMs = 0;
    }
    return BUTTON_NONE;
  }

  if (digitalRead(PAGE_BUTTON_PIN) == HIGH)
  {
    pageReleasedSinceMs = 0;
    if (!pageLongFired && now - pageDownMs >= PROFILE_LONG_PRESS_MS)
    {
      pageLongFired = true;
      return BUTTON_PAGE_LONG;
    }
    return BUTTON_NONE;
  }
  if (pageReleasedSinceMs == 0)
    pageReleasedSinceMs = now;
  else if (now - pageReleasedSinceMs >= BUTTON_RELEASE_MS)
  {
    pageHeld = false;
    pageArmed = true;
    if (!pageLongFired)
      return BUTTON_PAGE;
  }
  return BUTTON_NONE;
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
  ButtonEvent e = pollPageButton(now);
  if (e == BUTTON_NONE)
    e = pollMenuButton(now);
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

// SYNC и UPDATE перезагружают прибор: на ходу не запускаем
static bool movingNow(unsigned long now)
{
  const OBDParameter *speed = findParamByPid(SPEED_PID);
  return deviceState == STATE_ACTIVE && speed && speed->hasValue && paramAgeMs(*speed, now) < SPEED_FRESH_MS &&
         paramDisplayValue(*speed) >= 1.0f;
}

static bool refuseWhileMoving(unsigned long now)
{
  if (!movingNow(now))
    return false;
  showDisplayMessage("STOP FIRST");
  delay(RECORD_MESSAGE_MS);
  return true;
}

// Нечего отправлять — остаёмся в меню, иначе перезагрузка ради пустого дела
static void sendLogsFromMenu()
{
  if (tripActive())
  {
    showDisplayMessage("STOP REC FIRST");
    delay(RECORD_MESSAGE_MS);
    return;
  }
  uint32_t ids[1];
  if (tripFinishedIds(ids, 1) == 0)
  {
    showDisplayMessage("NO LOGS");
    delay(RECORD_MESSAGE_MS);
    return;
  }
  runSendLogsMode();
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
    else if (menuCursor == 4) { if (!refuseWhileMoving(now)) sendLogsFromMenu(); }
    else if (menuCursor == 5) { if (!refuseWhileMoving(now)) runSyncMode(); } // SEND LOGS, SYNC и UPDATE не возвращаются:
    else if (menuCursor == 6) { if (!refuseWhileMoving(now)) runUpdateMode(); } // выход через перезагрузку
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

// Удержание кнопки страниц: на шаг назад, из главного меню — на страницы
static void menuBack()
{
  if (menuScreen == MENU_MAIN)
  {
    menuActive = false;
    return;
  }
  if (menuScreen == MENU_ERROR_RESULT)
  {
    dtcScanDone = false;
    resumePidPolling();
    goToMenu(MENU_ERRORS);
    errorListCursor = 0;
    return;
  }
  goToMenu(MENU_MAIN);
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

// К2 (кнопка страниц): вперёд/вниз, удержание — назад из меню.
// К1 (кнопка меню): короткое — назад/вверх, удержание — вход в меню и выбор.
void handleInput(unsigned long now)
{
  switch (pollButtons(now))
  {
  case BUTTON_PAGE:
    if (menuActive)
      menuStep(+1);
    else
    {
      currentPage = (currentPage + 1) % profiles[currentProfile].pageCount;
      pageChanged = true;
    }
    break;
  case BUTTON_MENU_SHORT:
    if (menuActive)
      menuStep(-1);
    else
    {
      const uint8_t count = profiles[currentProfile].pageCount;
      currentPage = (currentPage + count - 1) % count;
      pageChanged = true;
    }
    break;
  case BUTTON_MENU_LONG:
    handleLongPress(now);
    break;
  case BUTTON_PAGE_LONG: // вне меню ничего не делает
    if (menuActive)
      menuBack();
    break;
  case BUTTON_NONE:
    break;
  }
}
