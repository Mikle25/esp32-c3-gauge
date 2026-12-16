#include "ui/tft/tft_screens.h"

#if defined(DISPLAY_TFT)

#include <Arduino.h>
#include <string.h>
#include "config/hardware_config.h"
#include "data/profiles.h"
#include "health/health_monitor.h"
#include "obd/dtc.h"
#include "obd/pid_database.h"
#include "ui/menu_state.h"
#include "ui/ui_common.h"

// ============================================================
//  Палитра и шрифты — всё оформление в одном месте
// ============================================================
#define COL_BG        lv_color_hex(0x000000)
#define COL_TEXT      lv_color_hex(0xFFFFFF)
#define COL_DIM       lv_color_hex(0x8A8F98)
#define COL_ACCENT    lv_color_hex(0x1C69D4)   // BMW blue
#define COL_OK        lv_color_hex(0x2ECC71)
#define COL_WARN      lv_color_hex(0xF1C40F)
#define COL_ERR       lv_color_hex(0xE74C3C)

#define FONT_SMALL    (&lv_font_montserrat_14)
#define FONT_MEDIUM   (&lv_font_montserrat_20)
#define FONT_LARGE    (&lv_font_montserrat_28)
#define FONT_UNITS    (&lv_font_montserrat_8)    // единицы рядом со значением/подписью
#define FONT_UNITS_ALONE (&lv_font_montserrat_10) // единицы над значением (когда подписи нет)
#define FONT_SIDE_S   (&lv_font_montserrat_20)   // значения под шкалой (3–4 шт.)
#define FONT_SIDE_L   (&lv_font_montserrat_28)   // значения под шкалой (1–2 шт.)
#define FONT_HUGE     (&lv_font_montserrat_48)

static constexpr int16_t CX = TFT_WIDTH / 2;
static constexpr int16_t CY = TFT_HEIGHT / 2;
static constexpr uint8_t MAX_SLOTS = MAX_PIDS_PER_PAGE;

static lv_obj_t *scrBoot, *scrGauge, *scrMenu, *scrMsg;

// ---- helpers ----
static lv_obj_t *makeScreen()
{
    lv_obj_t *s = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(s, COL_BG, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s, 0, 0);
    lv_obj_set_style_pad_all(s, 0, 0);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    return s;
}

static lv_obj_t *makeLabel(lv_obj_t *parent, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, "");
    return l;
}

static void setHidden(lv_obj_t *o, bool hidden)
{
    if (hidden) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else        lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
}

// не вызываем lv_label_set_text, если текст не изменился (меньше перерисовок)
static bool setText(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) == 0)
        return false;
    lv_label_set_text(label, text);
    return true;
}

// ============================================================
//  Заставка и сообщение
// ============================================================
lv_obj_t *screenBoot() { return scrBoot; }

static void createBoot()
{
    scrBoot = makeScreen();
    lv_obj_t *logo = makeLabel(scrBoot, FONT_HUGE, COL_TEXT);
    lv_label_set_text(logo, "BMW");
    lv_obj_align(logo, LV_ALIGN_CENTER, 0, -10);
    lv_obj_t *sub = makeLabel(scrBoot, FONT_MEDIUM, COL_ACCENT);
    lv_label_set_text(sub, "Performance");
    lv_obj_align(sub, LV_ALIGN_CENTER, 0, 36);
}

static lv_obj_t *msgLabel;
static void createMessage()
{
    scrMsg = makeScreen();
    msgLabel = makeLabel(scrMsg, FONT_MEDIUM, COL_TEXT);
    lv_obj_align(msgLabel, LV_ALIGN_CENTER, 0, 0);
}

void screensShowMessage(const char *text)
{
    lv_label_set_text(msgLabel, text);
    lv_obj_align(msgLabel, LV_ALIGN_CENTER, 0, 0);
    lv_screen_load(scrMsg);
}

// ============================================================
//  Экран показаний
//   - gaugeRoot: контейнер страницы, при перелистывании «въезжает» справа
//   - обычные страницы: до 6 значений, разделены линиями
//   - страница с PID {RPM, SPEED, ...}: дашборд с дугой оборотов
//   - поверх: оверлей с названием страницы и точками (на ~1.8 с после переключения)
//   - внизу: точка связи, только пока нет подключения к адаптеру
// ============================================================
#define COL_DIVIDER   lv_color_hex(0x2A2F36)

static constexpr uint32_t SLIDE_MS      = 220;
static constexpr int16_t  SLIDE_PX      = 70;
static constexpr uint32_t OVERLAY_MS    = 1500;   // страница скрыта, видны только название и точки
static constexpr uint32_t OVERLAY_FADE_MS = 250;   // в конце оверлей гаснет, страница въезжает
static constexpr uint8_t  MAX_DOTS      = 10;

struct Slot
{
    lv_obj_t *tag;     // подпись параметра (label из базы PID, например OILT)
    lv_obj_t *units;
    lv_obj_t *value;
};
static Slot slots[MAX_SLOTS];
static lv_obj_t *gaugeRoot;
static lv_obj_t *dividers[3];                 // две горизонтальные + одна вертикальная
static lv_obj_t *linkDot;
static lv_obj_t *alertGlyph, *alertBanner; // тревоги монитора здоровья
static lv_obj_t *overlay, *overlayTitle, *overlayDots[MAX_DOTS];

// Ячейка: центр блока (иконка/единицы над значением), шрифт, размер иконки.
// Блок центрируется по видимой высоте цифр, а не по строке шрифта.
// Иконка ~ 0.75 высоты цифр: HUGE→26, LARGE→18, MEDIUM→16.
struct Cell { int16_t x, y; const lv_font_t *font; int16_t icon; };   // icon — «высота шапки»: по ней выбирается шрифт подписи
static const Cell LAYOUTS[MAX_SLOTS + 1][MAX_SLOTS] = {
    /* 0 */ {},
    /* 1 */ {{CX, 120, FONT_HUGE, 26}},
    /* 2 */ {{CX, 66, FONT_HUGE, 26}, {CX, 174, FONT_HUGE, 26}},
    /* 3 */ {{CX, 62, FONT_HUGE, 26}, {64, 158, FONT_LARGE, 18}, {176, 158, FONT_LARGE, 18}},
    /* 4 */ {{64, 76, FONT_LARGE, 18}, {176, 76, FONT_LARGE, 18},
             {64, 164, FONT_LARGE, 18}, {176, 164, FONT_LARGE, 18}},
    /* 5 */ {{68, 60, FONT_MEDIUM, 16}, {172, 60, FONT_MEDIUM, 16},
             {68, 124, FONT_MEDIUM, 16}, {172, 124, FONT_MEDIUM, 16}, {CX, 190, FONT_MEDIUM, 16}},
    /* 6 */ {{68, 60, FONT_MEDIUM, 16}, {172, 60, FONT_MEDIUM, 16},
             {68, 124, FONT_MEDIUM, 16}, {172, 124, FONT_MEDIUM, 16},
             {84, 190, FONT_MEDIUM, 16}, {156, 190, FONT_MEDIUM, 16}},
};

// Разделители по числу значений (w = 0 — не показывать): 2 → горизонталь; 3–4 → горизонталь + вертикаль
struct Line { int16_t x, y, w, h; };
static const Line DIVS[MAX_SLOTS + 1][3] = {
    /* 0 */ {{}, {}, {}},
    /* 1 */ {{}, {}, {}},
    /* 2 */ {{20, 119, 200, 2}, {}, {}},
    /* 3 */ {{24, 111, 192, 2}, {}, {119, 111, 2, 86}},
    /* 4 */ {{20, 119, 200, 2}, {}, {119, 26, 2, 188}},
    /* 5 */ {{24, 88, 192, 2}, {24, 160, 192, 2}, {119, 28, 2, 132}},
    /* 6 */ {{24, 88, 192, 2}, {24, 160, 192, 2}, {119, 28, 2, 184}},
};

static constexpr int16_t HEADER_GAP = 5;   // зазор между иконкой/единицами и цифрами
static constexpr int16_t ROW_ICON_GAP = 5; // зазор между подписью и значением / единицами
static constexpr int16_t ROW_UNITS_GAP = 4; // зазор между значением и единицами

// Видимые границы цифр относительно верха строки шрифта
static void digitBounds(const lv_font_t *f, int16_t &top, int16_t &bot)
{
    lv_font_glyph_dsc_t g;
    if (lv_font_get_glyph_dsc(f, &g, '0', 0))
    {
        int16_t baseline = lv_font_get_line_height(f) - f->base_line;
        top = baseline - (g.ofs_y + g.box_h);
        bot = baseline - g.ofs_y;
    }
    else
    {
        top = 0;
        bot = lv_font_get_line_height(f);
    }
}

// Смещение видимого центра цифр от центра строки (вниз — положительное)
static int16_t visualCenterShift(const lv_font_t *f)
{
    int16_t t, b;
    digitBounds(f, t, b);
    return (t + b) / 2 - lv_font_get_line_height(f) / 2;
}

// Раскладка одной ячейки.
//  row = false: блок «иконка/единицы над значением» центрируется в (C.x, C.y)
//  row = true: «иконка слева, значение, единицы справа (мельче)» в одну строку, группа по центру C.x
// Шрифты подписей: на 2–4 px мельче прежних (14→10, 20→14), чтобы не бросались в глаза
#define FONT_TAG_S    (&lv_font_montserrat_10)
#define FONT_TAG_L    (&lv_font_montserrat_14)
static inline const lv_font_t *tagFont(const Cell &C) { return C.icon <= 20 ? FONT_TAG_S : FONT_TAG_L; }

static void placeSlot(Slot &sl, const Cell &C, bool hasTag, bool row = false)
{
    int16_t vt, vb, tt = 0, tb = 0;
    digitBounds(C.font, vt, vb);
    const lv_font_t *tf = tagFont(C);
    digitBounds(tf, tt, tb);
    int16_t valueH = vb - vt;
    int16_t tagH = tb - tt;
    bool hasUnits = !lv_obj_has_flag(sl.units, LV_OBJ_FLAG_HIDDEN);
    const lv_font_t *uf = lv_obj_get_style_text_font(sl.units, LV_PART_MAIN);
    int16_t ut, ub;
    digitBounds(uf, ut, ub);

    int16_t tw = 0, uw = 0;
    if (hasTag)
    {
        lv_obj_update_layout(sl.tag);
        tw = lv_obj_get_width(sl.tag);
    }
    if (hasUnits)
    {
        lv_obj_update_layout(sl.units);
        uw = lv_obj_get_width(sl.units);
    }

    if (row)
    {
        // строка «значение единицы» (группа по центру C.x), подпись — НАД ней по центру.
        // Позиция значения не зависит от наличия подписи: скрытая подпись оставляет пустое место,
        // и значения соседних ячеек остаются на одной линии.
        lv_obj_update_layout(sl.value);
        int16_t vw = lv_obj_get_width(sl.value);
        int16_t unitsW = hasUnits ? ROW_UNITS_GAP + uw : 0;
        int16_t left = C.x - (vw + unitsW) / 2;

        int16_t blockTop = C.y - (tagH + HEADER_GAP + valueH) / 2;
        int16_t valueCy = blockTop + tagH + HEADER_GAP + valueH / 2;
        int16_t bottom = valueCy + valueH / 2;   // нижняя кромка цифр

        lv_obj_align(sl.value, LV_ALIGN_CENTER, left + vw / 2 - CX, valueCy - visualCenterShift(C.font) - CY);
        if (hasTag)
            lv_obj_align(sl.tag, LV_ALIGN_CENTER, C.x - CX,
                         blockTop + tagH - tb + lv_font_get_line_height(tf) / 2 - CY);
        if (hasUnits)
            lv_obj_align(sl.units, LV_ALIGN_CENTER, left + vw + ROW_UNITS_GAP + uw / 2 - CX,
                         bottom - ub + lv_font_get_line_height(uf) / 2 - CY);
        return;
    }

    int16_t headH = hasTag ? tagH : (ub - ut);
    int16_t blockTop = C.y - (headH + HEADER_GAP + valueH) / 2;
    int16_t headCy = blockTop + headH / 2;
    int16_t valueCy = blockTop + headH + HEADER_GAP + valueH / 2;   // видимый центр цифр
    int16_t headBottom = blockTop + headH;

    lv_obj_align(sl.value, LV_ALIGN_CENTER, C.x - CX, valueCy - visualCenterShift(C.font) - CY);
    if (hasTag && hasUnits)
    {
        // шапка: подпись и справа от неё мелкие единицы, группа по центру
        int16_t left = C.x - (tw + ROW_ICON_GAP + uw) / 2;
        lv_obj_align(sl.tag, LV_ALIGN_CENTER, left + tw / 2 - CX,
                     headBottom - tb + lv_font_get_line_height(tf) / 2 - CY);
        lv_obj_align(sl.units, LV_ALIGN_CENTER, left + tw + ROW_ICON_GAP + uw / 2 - CX,
                     headBottom - ub + lv_font_get_line_height(uf) / 2 - CY);
        return;
    }
    if (hasTag)
        lv_obj_align(sl.tag, LV_ALIGN_CENTER, C.x - CX, headBottom - tb + lv_font_get_line_height(tf) / 2 - CY);
    if (hasUnits)
        lv_obj_align(sl.units, LV_ALIGN_CENTER, C.x - CX, headCy - visualCenterShift(uf) - CY);
}

static lv_obj_t *makeFlexRow(lv_obj_t *parent)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, 5, 0);
    lv_obj_remove_flag(c, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return c;
}

// ---------- шкала (lv_scale) для PID, помеченного ключом scalePid ----------
// Описание шкал по PID. Значения шкалы целые: value * mult (напр. наддув в бар*10).
struct ScaleDef
{
    uint16_t pid;
    float mult;         // значение шкалы = значение параметра * mult
    int16_t min, max;   // границы шкалы (в единицах шкалы)
    int16_t redFrom;    // красная зона с этого значения (>= max — зоны нет)
    int16_t tickStep;   // шаг одной засечки
    uint8_t majorEvery; // подпись каждые N засечек ((max-min)/tickStep должно делиться на N)
    float labelDiv;     // подпись = значение шкалы / labelDiv
    uint8_t labelDec;   // знаков после запятой в подписи
};
static const ScaleDef SCALES[] = {
    {0x4807, 1,   0, 8000, 7000, 100, 10, 1000, 0},  // обороты, засечка 100 об/мин, подписи в тысячах
    {0x4AB1, 1,   0,  250,  251,   5, 10,    1, 0},  // скорость, засечка 5 км/ч
    {0x4205, 10, -10,  20,   17,   1, 10,   10, 0},  // наддув -1…2 бар (засечка 0.1, красная от 1.7)
    {0x4AB0, 10, -10,  20,   17,   1, 10,   10, 0},  // наддув (заданный)
};

static const ScaleDef *findScale(uint16_t pid)
{
    for (const ScaleDef &d : SCALES)
        if (d.pid == pid)
            return &d;
    return nullptr;
}

// Параметры дизайна — крутите здесь
static constexpr int16_t  SCALE_SIZE     = 236;    // диаметр шкалы
static constexpr int16_t  SCALE_MAJOR_LEN = 14;    // длина длинной засечки
static constexpr int16_t  SCALE_MINOR_LEN = 8;
static constexpr uint16_t SCALE_SWEEP    = 216;    // 60% окружности
static constexpr uint16_t SCALE_ROTATION = 90 + (360 - SCALE_SWEEP) / 2; // разрыв снизу (162°)

// Значение шкалы — по центру (без иконки)
static const Cell SCALE_CELL = {CX, 90, FONT_HUGE, 0};   // без иконки: над значением только единицы

// Остальные параметры страницы со шкалой — под центром: 1 → по центру внизу,
// 2 → слева и справа, 3 → два слева и один справа, 4 → по два с каждой стороны
// Ячейка: подпись над значением, единицы справа от значения (мельче). Зазор между ячейками SIDE_ROW_GAP
static constexpr int16_t SIDE_ROW_GAP = 10;
static constexpr int16_t SIDE_ROW_H   = 29;                       // подпись (над) + зазор + значение
static constexpr int16_t SIDE_Y       = 185;                      // центр нижней группы
static constexpr int16_t SIDE_PITCH   = SIDE_ROW_H + SIDE_ROW_GAP;
static constexpr int16_t SIDE_XL = 77, SIDE_XR = 163;             // центры левой и правой колонок
static const Cell SIDE[5][4] = {
    /* 0 */ {},
    /* 1 */ {{CX, SIDE_Y, FONT_SIDE_L, 18}},
    /* 2 */ {{SIDE_XL, SIDE_Y, FONT_SIDE_L, 18}, {SIDE_XR, SIDE_Y, FONT_SIDE_L, 18}},
    /* 3 */ {{SIDE_XL, SIDE_Y - SIDE_PITCH / 2, FONT_SIDE_S, 16}, {SIDE_XL, SIDE_Y + SIDE_PITCH / 2, FONT_SIDE_S, 16},
             {SIDE_XR, SIDE_Y, FONT_SIDE_S, 16}},
    /* 4 */ {{SIDE_XL, SIDE_Y - SIDE_PITCH / 2, FONT_SIDE_S, 16}, {SIDE_XL, SIDE_Y + SIDE_PITCH / 2, FONT_SIDE_S, 16},
             {SIDE_XR, SIDE_Y - SIDE_PITCH / 2, FONT_SIDE_S, 16}, {SIDE_XR, SIDE_Y + SIDE_PITCH / 2, FONT_SIDE_S, 16}},
};
static constexpr uint8_t MAX_SIDE = 4;

static lv_obj_t *scaleObj;
static Slot scaleSlot;
static lv_scale_section_t *litSec, *partSec, *zoneSec;
static lv_style_t stLitInd, stLitItems, stPartInd, stPartItems, stZoneInd, stZoneItems;
static const ScaleDef *activeScale = nullptr;

// Цвета засечек
#define COL_TICK        lv_color_hex(0x4A4F58)   // основная засечка (не горит)
#define COL_TICK_MINOR  lv_color_hex(0x30343B)   // обычная засечка (не горит)
#define COL_ZONE_IND    lv_color_hex(0x7A2A2A)   // красная зона: основная
#define COL_ZONE_ITEM   lv_color_hex(0x5A2020)   // красная зона: обычная
#define COL_ZONE_TEXT   lv_color_hex(0xB04A4A)   // красная зона: подпись

// Плавность: значение на шкале догоняет реальное (экспоненциальное сглаживание, постоянная времени)
static constexpr uint32_t SCALE_TAU_UP_MS   = 60;    // рост — быстро
static constexpr uint32_t SCALE_TAU_DOWN_MS = 110;   // спад — чуть плавнее
static constexpr uint8_t  SCALE_LEVELS      = 4;     // градаций яркости у «растущей» засечки
static constexpr int16_t  SCALE_RING_W      = 46;    // ширина перерисовываемого кольца (засечки + подписи)

static int16_t litIdx = -2;     // по какую засечку включительно горит (-1 — ни одной, -2 — не задано)
static uint8_t litLevel = 0;    // яркость следующей засечки, 0..SCALE_LEVELS-1
static bool litRed = false;
static float dispPos = 0;       // сглаженное значение (в единицах шкалы)
static uint32_t scaleLastMs = 0;
static bool scaleInited = false;

static inline int16_t scaleTicks() { return (activeScale->max - activeScale->min) / activeScale->tickStep + 1; }

// Перерисовать только кольцо между засечками lo..hi (а не всю шкалу 236x236)
static void invalidateTicks(int16_t lo, int16_t hi)
{
    int16_t ticks = scaleTicks();
    lo = max((int16_t)0, lo);
    hi = min((int16_t)(ticks - 1), hi);
    int a0 = SCALE_ROTATION + lo * SCALE_SWEEP / (ticks - 1) - 3;
    int a1 = SCALE_ROTATION + hi * SCALE_SWEEP / (ticks - 1) + 3;
    a0 = ((a0 % 360) + 360) % 360;
    a1 = ((a1 % 360) + 360) % 360;

    lv_area_t o, inv;
    lv_obj_get_coords(scaleObj, &o);
    lv_draw_arc_get_area(o.x1 + SCALE_SIZE / 2, o.y1 + SCALE_SIZE / 2, SCALE_SIZE / 2, a0, a1,
                         SCALE_RING_W, true, &inv);
    lv_obj_invalidate_area(scaleObj, &inv);
}

// Подсветка: засечки 0..idx горят полностью, следующая — с яркостью level/SCALE_LEVELS
static void applyScaleLit(int16_t idx, uint8_t level, bool red)
{
    if (!activeScale)
        return;
    bool full = (litIdx == -2) || (red != litRed);
    if (!full && idx == litIdx && level == litLevel)
        return;
    int16_t old = litIdx;
    litIdx = idx;
    litLevel = level;
    litRed = red;

    lv_color_t lit = red ? COL_ERR : COL_OK;
    lv_color_t litText = red ? COL_ERR : COL_TEXT;
    if (full)
    {
        lv_style_set_line_color(&stLitInd, lit);
        lv_style_set_line_color(&stLitItems, lit);
        lv_style_set_text_color(&stLitInd, litText);
    }

    if (idx < 0)
        lv_scale_section_set_range(litSec, 32767, -32768);   // ничего не горит
    else
        lv_scale_section_set_range(litSec, activeScale->min, activeScale->min + idx * activeScale->tickStep);

    int16_t p = idx + 1;   // растущая засечка
    if (level > 0 && p < scaleTicks())
    {
        int32_t v = activeScale->min + p * activeScale->tickStep;
        bool inZone = v >= activeScale->redFrom;
        uint8_t m = (uint8_t)(level * 255 / SCALE_LEVELS);
        lv_style_set_line_color(&stPartInd, lv_color_mix(lit, inZone ? COL_ZONE_IND : COL_TICK, m));
        lv_style_set_line_color(&stPartItems, lv_color_mix(lit, inZone ? COL_ZONE_ITEM : COL_TICK_MINOR, m));
        lv_style_set_text_color(&stPartInd, lv_color_mix(litText, inZone ? COL_ZONE_TEXT : COL_DIM, m));
        lv_scale_section_set_range(partSec, v, v);
    }
    else
        lv_scale_section_set_range(partSec, 32767, -32768);

    if (full)
        lv_obj_invalidate(scaleObj);
    else
        invalidateTicks(min(old, idx), max(old, idx) + 2);
}

// Вызывается каждый кадр: target — реальное значение в единицах шкалы
static void updateScale(float target)
{
    if (!activeScale)
        return;
    const ScaleDef *d = activeScale;
    target = constrain(target, (float)d->min, (float)d->max);

    uint32_t now = millis();
    float dt = (float)min((uint32_t)200, now - scaleLastMs);
    scaleLastMs = now;
    if (!scaleInited)
    {
        dispPos = target;
        scaleInited = true;
    }
    else
    {
        float tau = target > dispPos ? SCALE_TAU_UP_MS : SCALE_TAU_DOWN_MS;
        dispPos += (target - dispPos) * (dt / (tau + dt));
        if (fabsf(target - dispPos) < 0.02f * d->tickStep)
            dispPos = target;
    }

    float pos = (dispPos - d->min) / d->tickStep;
    int16_t n = (d->max - d->min) / d->tickStep;
    int16_t idx;
    uint8_t level = 0;
    if (pos >= n)
        idx = n;
    else if (pos <= 0)
        idx = -1;
    else
    {
        int16_t fl = (int16_t)pos;
        idx = fl - 1;
        level = (uint8_t)((pos - fl) * SCALE_LEVELS);
    }
    applyScaleLit(idx, level, dispPos >= d->redFrom);
}

// Подстановка параметров шкалы при смене страницы
static void configureScale(const ScaleDef *d)
{
    static char labelBuf[12][8];
    static const char *labelPtr[13];

    activeScale = d;
    litIdx = -2;
    litLevel = 0;
    litRed = false;
    scaleInited = false;

    uint16_t ticks = (d->max - d->min) / d->tickStep + 1;
    uint8_t majors = (ticks - 1) / d->majorEvery + 1;
    if (majors > 12)
        majors = 12;
    for (uint8_t i = 0; i < majors; i++)
    {
        float v = (float)(d->min + i * d->majorEvery * d->tickStep) / d->labelDiv;
        snprintf(labelBuf[i], sizeof(labelBuf[i]), "%.*f", d->labelDec, v);
        labelPtr[i] = labelBuf[i];
    }
    labelPtr[majors] = nullptr;

    lv_scale_set_range(scaleObj, d->min, d->max);
    lv_scale_set_total_tick_count(scaleObj, ticks);
    lv_scale_set_major_tick_every(scaleObj, d->majorEvery);
    lv_scale_set_text_src(scaleObj, labelPtr);

    if (d->redFrom < d->max)
        lv_scale_section_set_range(zoneSec, d->redFrom, d->max);
    else
        lv_scale_section_set_range(zoneSec, 32767, -32768);
    applyScaleLit(-1, 0, false);
}

static void createScale(lv_obj_t *parent)
{
    // горящие засечки (основные 4 px, обычные 2 px — шаг 100 об/мин плотный)
    lv_style_init(&stLitInd);
    lv_style_set_line_color(&stLitInd, COL_OK);
    lv_style_set_text_color(&stLitInd, COL_TEXT);
    lv_style_set_line_width(&stLitInd, 4);
    lv_style_init(&stLitItems);
    lv_style_set_line_color(&stLitItems, COL_OK);
    lv_style_set_line_width(&stLitItems, 2);

    // «растущая» засечка: цвет задаётся каждый кадр
    lv_style_init(&stPartInd);
    lv_style_set_line_color(&stPartInd, COL_TICK);
    lv_style_set_text_color(&stPartInd, COL_DIM);
    lv_style_set_line_width(&stPartInd, 4);
    lv_style_init(&stPartItems);
    lv_style_set_line_color(&stPartItems, COL_TICK_MINOR);
    lv_style_set_line_width(&stPartItems, 2);

    lv_style_init(&stZoneInd);
    lv_style_set_line_color(&stZoneInd, COL_ZONE_IND);
    lv_style_set_text_color(&stZoneInd, COL_ZONE_TEXT);
    lv_style_set_line_width(&stZoneInd, 4);
    lv_style_init(&stZoneItems);
    lv_style_set_line_color(&stZoneItems, COL_ZONE_ITEM);
    lv_style_set_line_width(&stZoneItems, 2);

    scaleObj = lv_scale_create(parent);
    lv_obj_remove_style_all(scaleObj);
    lv_obj_set_size(scaleObj, SCALE_SIZE, SCALE_SIZE);
    lv_obj_center(scaleObj);
    lv_obj_remove_flag(scaleObj, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_scale_set_mode(scaleObj, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_angle_range(scaleObj, SCALE_SWEEP);
    lv_scale_set_rotation(scaleObj, SCALE_ROTATION);
    lv_scale_set_label_show(scaleObj, true);

    // базовые (негорящие) засечки и подписи
    lv_obj_set_style_arc_opa(scaleObj, LV_OPA_TRANSP, LV_PART_MAIN);  // без линии-дуги
    lv_obj_set_style_length(scaleObj, SCALE_MAJOR_LEN, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(scaleObj, 4, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(scaleObj, COL_TICK, LV_PART_INDICATOR);
    lv_obj_set_style_text_font(scaleObj, FONT_SMALL, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(scaleObj, COL_DIM, LV_PART_INDICATOR);
    lv_obj_set_style_length(scaleObj, SCALE_MINOR_LEN, LV_PART_ITEMS);
    lv_obj_set_style_line_width(scaleObj, 2, LV_PART_ITEMS);
    lv_obj_set_style_line_color(scaleObj, COL_TICK_MINOR, LV_PART_ITEMS);

    // порядок добавления = приоритет: горящие > растущая > красная зона
    litSec = lv_scale_add_section(scaleObj);
    lv_scale_section_set_style(litSec, LV_PART_INDICATOR, &stLitInd);
    lv_scale_section_set_style(litSec, LV_PART_ITEMS, &stLitItems);
    lv_scale_section_set_range(litSec, 32767, -32768);

    partSec = lv_scale_add_section(scaleObj);
    lv_scale_section_set_style(partSec, LV_PART_INDICATOR, &stPartInd);
    lv_scale_section_set_style(partSec, LV_PART_ITEMS, &stPartItems);
    lv_scale_section_set_range(partSec, 32767, -32768);

    zoneSec = lv_scale_add_section(scaleObj);
    lv_scale_section_set_style(zoneSec, LV_PART_INDICATOR, &stZoneInd);
    lv_scale_section_set_style(zoneSec, LV_PART_ITEMS, &stZoneItems);
    lv_scale_section_set_range(zoneSec, 32767, -32768);

    scaleSlot.tag = makeLabel(parent, FONT_SMALL, COL_ACCENT);
    scaleSlot.units = makeLabel(parent, FONT_SMALL, COL_ACCENT);
    scaleSlot.value = makeLabel(parent, FONT_HUGE, COL_TEXT);
}

static void setScaleHidden(bool hidden)
{
    lv_obj_t *all[] = {scaleObj, scaleSlot.tag, scaleSlot.units, scaleSlot.value};
    for (lv_obj_t *o : all)
        setHidden(o, hidden);
}

// «C» → «°C», остальное как есть
static void unitText(char *buf, size_t sz, const OBDParameter *p)
{
    const char *u = (p && p->units) ? p->units : "";
    if (strcmp(u, "C") == 0) snprintf(buf, sz, "\xC2\xB0""C");
    else                     snprintf(buf, sz, "%s", u);
}

// Настройка одного значения: иконка (или единицы, если иконки нет) над значением
static void setupSlot(Slot &sl, uint16_t pid, const Cell &C, bool row = false, bool useTag = true,
                      bool useUnits = true)
{
    lv_obj_set_style_text_font(sl.value, C.font, 0);
    setHidden(sl.value, false);
    const OBDParameter *prm = findParamByPid(pid);
    bool hasTag = useTag && prm && prm->label && prm->label[0] != '\0';
    if (hasTag)
    {
        lv_obj_set_style_text_font(sl.tag, tagFont(C), 0);
        setText(sl.tag, prm->label);
    }
    setHidden(sl.tag, !hasTag);
    char u[8];
    unitText(u, sizeof(u), prm);
    setText(sl.units, u);
    // строка и шапка с подписью: единицы мелкие, приглушённые; без подписи — над значением
    bool smallUnits = row || hasTag;
    setHidden(sl.units, !useUnits || u[0] == '\0');
    lv_obj_set_style_text_font(sl.units, smallUnits ? FONT_UNITS : FONT_UNITS_ALONE, 0);
    lv_obj_set_style_text_color(sl.units, smallUnits ? COL_DIM : COL_ACCENT, 0);
    placeSlot(sl, C, hasTag, row);
}

static void hideSlot(Slot &sl)
{
    setHidden(sl.value, true);
    setHidden(sl.units, true);
    setHidden(sl.tag, true);
}

// Что показывает текущая страница (заполняется в applyLayout)
static uint16_t viewPids[MAX_SLOTS];
static uint8_t viewCount = 0;
static Cell viewCell[MAX_SLOTS];      // ячейка слота
static bool viewRow[MAX_SLOTS];       // иконка слева от значения
static bool viewHasTag[MAX_SLOTS];
static uint16_t viewScalePid = 0;

static void buildView(const DisplayPage &page)
{
    activeScale = nullptr;
    viewScalePid = 0;
    if (page.scalePid)
    {
        const ScaleDef *d = findScale(page.scalePid);
        if (d)
        {
            activeScale = d;
            viewScalePid = page.scalePid;
        }
    }
    uint8_t cap = activeScale ? MAX_SIDE : MAX_SLOTS;
    viewCount = 0;
    for (uint8_t i = 0; i < MAX_PIDS_PER_PAGE; i++)
    {
        uint16_t pid = page.paramPids[i];
        if (pid == 0)
            break;
        if (activeScale && pid == viewScalePid)
            continue;
        if (viewCount < cap)
            viewPids[viewCount++] = pid;
    }
}

// ---------- создание ----------
static void createGauge()
{
    scrGauge = makeScreen();

    gaugeRoot = lv_obj_create(scrGauge);
    lv_obj_remove_style_all(gaugeRoot);
    lv_obj_set_size(gaugeRoot, TFT_WIDTH, TFT_HEIGHT);
    lv_obj_set_pos(gaugeRoot, 0, 0);
    lv_obj_remove_flag(gaugeRoot, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

    for (lv_obj_t *&d : dividers)
    {
        d = lv_obj_create(gaugeRoot);
        lv_obj_remove_style_all(d);
        lv_obj_set_style_bg_color(d, COL_DIVIDER, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }

    for (uint8_t i = 0; i < MAX_SLOTS; i++)
    {
        slots[i].tag = makeLabel(gaugeRoot, FONT_SMALL, COL_ACCENT);
        slots[i].units = makeLabel(gaugeRoot, FONT_SMALL, COL_ACCENT);
        slots[i].value = makeLabel(gaugeRoot, FONT_LARGE, COL_TEXT);
    }
    createScale(gaugeRoot);
    setScaleHidden(true);

    // индикатор связи (виден только пока адаптер не подключён)
    linkDot = lv_obj_create(scrGauge);
    lv_obj_remove_style_all(linkDot);
    lv_obj_set_size(linkDot, 12, 12);
    lv_obj_set_style_radius(linkDot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(linkDot, LV_OPA_COVER, 0);
    lv_obj_align(linkDot, LV_ALIGN_BOTTOM_MID, 0, -14);
    setHidden(linkDot, true);

    // тревоги: "!" сверху по центру и баннер снизу (скрыты, пока всё в норме)
    alertGlyph = makeLabel(scrGauge, FONT_LARGE, COL_WARN);
    lv_obj_align(alertGlyph, LV_ALIGN_TOP_MID, 0, 14);
    setText(alertGlyph, "!");
    setHidden(alertGlyph, true);

    alertBanner = makeLabel(scrGauge, FONT_SMALL, COL_BG);
    lv_obj_set_width(alertBanner, 150);
    lv_obj_set_style_text_align(alertBanner, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_radius(alertBanner, 8, 0);
    lv_obj_set_style_pad_ver(alertBanner, 3, 0);
    lv_obj_set_style_bg_opa(alertBanner, LV_OPA_COVER, 0);
    lv_obj_align(alertBanner, LV_ALIGN_BOTTOM_MID, 0, -12);
    setHidden(alertBanner, true);

    // оверлей: название страницы + точки (поверх всего)
    overlay = lv_obj_create(scrGauge);
    lv_obj_remove_style_all(overlay);
    lv_obj_set_size(overlay, 190, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_TRANSP, 0);   // без рамки и подложки
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_set_style_pad_all(overlay, 12, 0);
    lv_obj_set_style_pad_row(overlay, 10, 0);
    lv_obj_set_flex_flow(overlay, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(overlay, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(overlay, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_align(overlay, LV_ALIGN_CENTER, 0, 0);

    overlayTitle = makeLabel(overlay, FONT_MEDIUM, COL_TEXT);
    lv_obj_set_width(overlayTitle, 166);
    lv_obj_set_style_text_align(overlayTitle, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(overlayTitle, LV_LABEL_LONG_WRAP);

    lv_obj_t *dots = makeFlexRow(overlay);
    lv_obj_set_style_pad_column(dots, 7, 0);
    for (lv_obj_t *&d : overlayDots)
    {
        d = lv_obj_create(dots);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 9, 9);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
    setHidden(overlay, true);
}

// ---------- переход между страницами ----------
static uint32_t overlayUntil = 0;
static lv_opa_t overlayOpaLast = LV_OPA_COVER;
static bool overlaySlidStarted = true;

static void slideAnimX(void *obj, int32_t v) { lv_obj_set_x((lv_obj_t *)obj, v); }

static void startSlide()
{
    lv_anim_delete(gaugeRoot, slideAnimX);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, gaugeRoot);
    lv_anim_set_exec_cb(&a, slideAnimX);
    lv_anim_set_values(&a, SLIDE_PX, 0);
    lv_anim_set_duration(&a, SLIDE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void showOverlay(const DisplayPage &page)
{
    setText(overlayTitle, page.label);
    uint8_t total = min((uint8_t)MAX_DOTS, profiles[currentProfile].pageCount);
    for (uint8_t i = 0; i < MAX_DOTS; i++)
    {
        setHidden(overlayDots[i], i >= total);
        lv_obj_set_style_bg_color(overlayDots[i], i == currentPage ? COL_TEXT : lv_color_hex(0x4A4F58), 0);
    }
    setHidden(gaugeRoot, true);   // на время оверлея страницу не показываем
    setHidden(linkDot, true);
    overlaySlidStarted = false;
    overlayUntil = millis() + OVERLAY_MS;
    overlayOpaLast = LV_OPA_COVER;
    lv_obj_set_style_opa(overlay, LV_OPA_COVER, 0);
    setHidden(overlay, false);
}

static void tickOverlay()
{
    if (lv_obj_has_flag(overlay, LV_OBJ_FLAG_HIDDEN))
        return;
    uint32_t now = millis();
    if ((int32_t)(now - overlayUntil) >= 0)
    {
        setHidden(overlay, true);
        setHidden(gaugeRoot, false);
        return;
    }
    uint32_t left = overlayUntil - now;
    if (left < OVERLAY_FADE_MS && !overlaySlidStarted)
    {
        overlaySlidStarted = true;
        setHidden(gaugeRoot, false);
        startSlide();
    }
    lv_opa_t o = left >= OVERLAY_FADE_MS ? LV_OPA_COVER : (lv_opa_t)(left * 255 / OVERLAY_FADE_MS);
    if (o != overlayOpaLast)
    {
        overlayOpaLast = o;
        lv_obj_set_style_opa(overlay, o, 0);
    }
}

static void tickAlert()
{
    AlertView v = getAlertView();
    lv_color_t col = v.critical ? COL_ERR : COL_WARN;
    if (v.banner)
    {
        setText(alertBanner, v.text);
        lv_obj_set_style_bg_color(alertBanner, col, 0);
    }
    setHidden(alertBanner, !v.banner);

    bool glyphOn = v.banner || (v.glyph && (!v.critical || blinkPhaseOn()));
    lv_obj_set_style_text_color(alertGlyph, col, 0);
    setHidden(alertGlyph, !glyphOn);
}

static void tickLinkDot()
{
    LinkStatus st = getLinkStatus();
    AlertView av = getAlertView();
    if (av.banner) // баннер занимает место точки связи
    {
        setHidden(linkDot, true);
        return;
    }
    if (st == LINK_CONNECTED)
    {
        setHidden(linkDot, true);
        return;
    }
    setHidden(linkDot, false);
    lv_obj_set_style_bg_color(linkDot, st == LINK_WAITING ? COL_ERR : COL_WARN, 0);
    lv_obj_set_style_bg_opa(linkDot, blinkPhaseOn() ? LV_OPA_COVER : LV_OPA_30, 0);
}

// ---------- раскладка и обновление ----------
static uint8_t layoutProfile = 0xFF, layoutPage = 0xFF;

static void applyLayout(const DisplayPage &page)
{
    buildView(page);
    uint8_t n = viewCount;

    setScaleHidden(activeScale == nullptr);
    if (activeScale)
    {
        configureScale(activeScale);
        setupSlot(scaleSlot, viewScalePid, SCALE_CELL, false, false, false);
    }

    // разделители только на страницах без шкалы
    const Line *L = DIVS[activeScale ? 0 : n];
    for (uint8_t k = 0; k < 3; k++)
    {
        setHidden(dividers[k], L[k].w == 0);
        if (L[k].w)
        {
            lv_obj_set_pos(dividers[k], L[k].x, L[k].y);
            lv_obj_set_size(dividers[k], L[k].w, L[k].h);
        }
    }

    for (uint8_t i = 0; i < MAX_SLOTS; i++)
    {
        if (i >= n)
        {
            hideSlot(slots[i]);
            continue;
        }
        const Cell &C = activeScale ? SIDE[n][i] : LAYOUTS[n][i];
        viewCell[i] = C;
        viewRow[i] = activeScale != nullptr;
        {
            const OBDParameter *tp = findParamByPid(viewPids[i]);
            viewHasTag[i] = tp && tp->label && tp->label[0] != '\0' && pageShowLabel(page, viewPids[i]);
        }
        setupSlot(slots[i], viewPids[i], C, viewRow[i], pageShowLabel(page, viewPids[i]));
    }
}

static void updateGauge()
{
    const DisplayPage &page = getCurrentPage();

    if (layoutProfile != currentProfile || layoutPage != currentPage)
    {
        bool first = (layoutProfile == 0xFF);
        layoutProfile = currentProfile;
        layoutPage = currentPage;
        applyLayout(page);
        if (!first)
            showOverlay(page);
    }

    char buf[16];
    if (activeScale)
    {
        const OBDParameter *sp = findParamByPid(viewScalePid);
        if (sp)
        {
            formatValue(buf, sizeof(buf), sp);
            setText(scaleSlot.value, buf);
            updateScale(paramHasValue(*sp) ? paramDisplayValue(*sp) * activeScale->mult : (float)activeScale->min);
        }
    }
    for (uint8_t i = 0; i < viewCount; i++)
    {
        const OBDParameter *p = findParamByPid(viewPids[i]);
        if (!p)
            continue;
        formatValue(buf, sizeof(buf), p);
        if (setText(slots[i].value, buf) && viewRow[i])
            placeSlot(slots[i], viewCell[i], viewHasTag[i], true);   // ширина текста изменилась — пересобрать строку
    }

    tickOverlay();
    if (lv_obj_has_flag(overlay, LV_OBJ_FLAG_HIDDEN))
    {
        tickLinkDot();
        tickAlert();
    }
    else
    {
        setHidden(alertBanner, true);
        setHidden(alertGlyph, true);
    }
}

// ============================================================
//  Меню: заголовок + до 5 строк
// ============================================================
static constexpr uint8_t MENU_ROWS = 5;
static lv_obj_t *menuTitle, *menuRows[MENU_ROWS];

static void createMenu()
{
    scrMenu = makeScreen();
    menuTitle = makeLabel(scrMenu, FONT_MEDIUM, COL_ACCENT);
    lv_obj_align(menuTitle, LV_ALIGN_TOP_MID, 0, 28);

    for (uint8_t i = 0; i < MENU_ROWS; i++)
    {
        lv_obj_t *r = makeLabel(scrMenu, FONT_MEDIUM, COL_TEXT);
        lv_obj_set_width(r, 150);
        lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_radius(r, 8, 0);
        lv_obj_set_style_pad_ver(r, 3, 0);
        lv_obj_align(r, LV_ALIGN_TOP_MID, 0, 62 + i * 30);
        menuRows[i] = r;
    }
}

// Заполнить строки списка: window вокруг курсора
static void fillList(const char *title, uint8_t total, uint8_t cursor,
                     void (*itemText)(uint8_t idx, char *buf, size_t sz))
{
    setText(menuTitle, title);
    lv_obj_align(menuTitle, LV_ALIGN_TOP_MID, 0, 28);

    uint8_t first = (cursor >= MENU_ROWS) ? cursor - MENU_ROWS + 1 : 0;
    char buf[24];
    for (uint8_t i = 0; i < MENU_ROWS; i++)
    {
        uint8_t idx = first + i;
        lv_obj_t *r = menuRows[i];
        if (idx >= total)
        {
            lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(r, LV_OBJ_FLAG_HIDDEN);
        itemText(idx, buf, sizeof(buf));
        setText(r, buf);
        bool sel = (idx == cursor);
        lv_obj_set_style_bg_opa(r, sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(r, COL_ACCENT, 0);
    }
}

static void mainItem(uint8_t i, char *b, size_t n)     { snprintf(b, n, "%s", mainMenuItems[i]); }
static void profileItem(uint8_t i, char *b, size_t n)
{
    if (i < totalProfiles) snprintf(b, n, "%s%s", i == currentProfile ? "* " : "", profiles[i].name);
    else                   snprintf(b, n, "BACK");
}
static void errorBtnItem(uint8_t i, char *b, size_t n) { snprintf(b, n, "%s", i == 0 ? "SCAN" : "BACK"); }
static void dtcItem(uint8_t i, char *b, size_t n)
{
    snprintf(b, n, "%04X  %c", dtcShortCode(i), dtcStatusChar(i));
}

static void healthItem(uint8_t i, char *b, size_t n) { healthItemText(i, b, n); }

static void updateMenu()
{
    switch (menuScreen)
    {
    case MENU_MAIN:
        fillList("MENU", MAIN_MENU_COUNT, menuCursor, mainItem);
        break;
    case MENU_PROFILES:
        fillList("PROFILES", totalProfiles + 1, menuCursor, profileItem);
        break;
    case MENU_ERRORS:
        if (dtcScanActive)
        {
            static const char *const dots[] = {"Scanning", "Scanning.", "Scanning..", "Scanning..."};
            fillList("DME ERRORS", 1, 0, [](uint8_t, char *b, size_t n)
                     { snprintf(b, n, "%s", dots[(millis() / 300) % 4]); });
            lv_obj_set_style_bg_opa(menuRows[0], LV_OPA_TRANSP, 0);
        }
        else
            fillList("DME ERRORS", 2, menuCursor, errorBtnItem);
        break;
    case MENU_ERROR_RESULT:
        if (dtcCount == 0)
        {
            fillList("ERRORS", 1, 0, [](uint8_t, char *b, size_t n) { snprintf(b, n, "NO ERRORS"); });
            lv_obj_set_style_bg_opa(menuRows[0], LV_OPA_TRANSP, 0);
        }
        else
            fillList("ERRORS", dtcCount, errorListCursor, dtcItem);
        break;
    case MENU_HEALTH:
        fillList("HEALTH", (uint8_t)healthListCount() + 1, menuCursor, healthItem);
        break;
    }
}

// ============================================================
//  Публичное API
// ============================================================
void screensCreate()
{
    createBoot();
    createMessage();
    createGauge();
    createMenu();
    lv_screen_load(scrBoot);
}

void screensUpdate()
{
    if (menuActive)
    {
        updateMenu();
        if (lv_screen_active() != scrMenu)
            lv_screen_load(scrMenu);
        return;
    }

    updateGauge();
    if (lv_screen_active() != scrGauge)
        lv_screen_load(scrGauge);
}

#endif // DISPLAY_TFT
