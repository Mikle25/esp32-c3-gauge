#pragma once
#include <Arduino.h>
#include "config/obd_config.h"

// Страница = набор из нескольких PID (до MAX_PIDS_PER_PAGE), показываемых на одном экране
struct DisplayPage
{
    String label;
    uint16_t paramPids[MAX_PIDS_PER_PAGE]; // 0x0000 = пусто
    // TFT: PID, который рисуется шкалой (lv_scale) с значением по центру; остальные PID — под ней.
    // Этот PID обязан быть и в paramPids (для опроса). 0 = обычная сетка без шкалы.
    uint16_t scalePid;
    // Необязательный порядок показа для OLED (опрос и TFT его не используют).
    // oledPids[0] == 0 — брать paramPids. Набор PID должен совпадать с paramPids.
    uint16_t oledPids[MAX_PIDS_PER_PAGE];
};

// Профиль (пресет) = именованный набор страниц
struct Profile
{
    const char *name;
    DisplayPage *pages;
    uint8_t pageCount;
};

extern Profile profiles[];
extern const uint8_t totalProfiles;
extern volatile uint8_t currentProfile;
extern volatile uint8_t currentPage;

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
