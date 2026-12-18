#pragma once
#include <Arduino.h>
#include "config/obd_config.h"
#include "gauge_core/settings.h"

static_assert(MAX_PIDS_PER_PAGE == gc::PAGE_PIDS, "page size differs between firmware and settings parser");

using DisplayPage = gc::Page;
using Profile = gc::Profile;

extern Profile *const profiles;
extern uint8_t totalProfiles;
extern volatile uint8_t currentProfile;
extern volatile uint8_t currentPage;

// Настройки из /settings.json (или заводские), последний профиль и страницы профилей.
// Вызывать первым: остальные модули читают profiles[].
void initProfiles();
// Действующие настройки (правки параметров читает pid_database)
const gc::Settings &deviceSettings();

enum SaveResult
{
    SAVE_OK,
    SAVE_UNCHANGED, // такие уже лежат, во флеш не пишем
    SAVE_REJECTED,  // не прошли проверку, старые на месте
    SAVE_FAILED,    // не записались, старые на месте
};
// Проверяет и записывает /settings.json. Применяются после перезагрузки.
SaveResult saveSettings(const char *json, size_t len, uint32_t *revision);
// Переключает профиль и открывает страницу, на которой его оставили.
void switchProfile(uint8_t profile);
// Пишет профиль и страницы во флеш, когда они не менялись POSITION_SAVE_MS.
void profilesTick(uint32_t nowMs);

static inline DisplayPage &getCurrentPage()
{
    return profiles[currentProfile].pages[currentPage];
}

static inline uint8_t pageParamCount(const DisplayPage &p)
{
    uint8_t n = 0;
    while (n < MAX_PIDS_PER_PAGE && p.paramPids[n] != 0x0000)
        n++;
    return n;
}

// PID i-го значения для OLED: oledPids, если задан, иначе paramPids
static inline uint16_t pageOledPid(const DisplayPage &p, uint8_t i)
{
    return p.oledPids[0] != 0x0000 ? p.oledPids[i] : p.paramPids[i];
}

// Показывать ли подпись параметра pid на странице p
static inline bool pageShowLabel(const DisplayPage &p, uint16_t pid)
{
    for (uint8_t i = 0; i < MAX_PIDS_PER_PAGE; i++)
        if (p.hideLabels[i] == pid && pid != 0x0000)
            return false;
    return true;
}
