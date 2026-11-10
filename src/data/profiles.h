#pragma once
#include <Arduino.h>
#include "config/obd_config.h"

// Страница = набор из до 4 PID, показываемых на одном экране
struct DisplayPage
{
    String label;
    uint16_t paramPids[MAX_PIDS_PER_PAGE]; // 0x0000 = пусто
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
