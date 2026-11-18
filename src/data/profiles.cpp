#include "data/profiles.h"

// ============================================================
//  Профили и страницы. Чтобы добавить пресет — создайте массив
//  страниц и добавьте его в profiles[] внизу файла.
//
//  Поля страницы по порядку: название, paramPids, scalePid, oledPids, hideLabels.
//  hideLabels — PID, у которых на этой странице не показывается подпись (label), на TFT и OLED:
//    {"RPM / SPEED / TEMP", {0x4807, 0x4300, 0x5822, 0x4AB1}, 0x4807, {}, {0x4AB1}},
//  Пропущенные в конце поля = 0 (по умолчанию: без шкалы, порядок как paramPids, подписи у всех).
// ============================================================

static DisplayPage pagesDaily[] = {
    {"RPM / SPEED / TEMP",
     {0x4807, 0x4300, 0x5822, 0x4AB1},   // TFT: шкала RPM, слева coolant и oil, справа скорость
     0x4807,
     {0x4807, 0x4AB1, 0x4300, 0x5822}, {0x4AB1}},  // OLED: обороты, затем скорость
    {"TEMPS COOL OIL 8HP IAT", {0x4300, 0x5822, 0x4650, 0x580F}},
    {"BOOST ACT PEDL", {0x4205, 0x480B, 0x0000, 0x0000}, 0x4205},
    {"LEVEL FUEL ", {0x583B, 0x0000, 0x0000, 0x0000}},
};

static DisplayPage pagesDiag[] = {
    {"BOOST TGT/ACT PEDL", {0x4AB0, 0x4205, 0x480B, 0x0000}},
    {"LIFE CAT - LAMBDA BEF/AFT", {0x4702, 0x5849, 0x0000, 0x0000}},
    {"FUEL TRIM", {0x5807, 0x4A9D, 0x0000, 0x0000}},
    {"MAF/MAP", {0x5818, 0x4A2D, 0x0000, 0x0000}},
    {"RAIL PRESS", {0x58EF, 0x5837, 0x0000, 0x0000}},
    {"OIL PRESS ACT/TGT", {0x586F, 0x5862, 0x0000, 0x0000}},
    {"OIL LEVEL", {0x442C, 0x5811, 0x5866, 0x0000}},
    {"BATTERY STA", {0x5853, 0x583C, 0x5854, 0x586A}},
};

template <typename T, size_t N>
constexpr uint8_t countOf(const T (&)[N]) { return (uint8_t)N; }

Profile profiles[] = {
    {"DAILY", pagesDaily, countOf(pagesDaily)},
    {"DIAGNOSTIC", pagesDiag, countOf(pagesDiag)},
};
const uint8_t totalProfiles = countOf(profiles);

volatile uint8_t currentProfile = 0;
volatile uint8_t currentPage = 0;
