#include "ui/tft/tft_screens.h"

#if defined(DISPLAY_TFT)

#include <Arduino.h>
#include <string.h>
#include "config/hardware_config.h"
#include "data/profiles.h"
#include "obd/dtc.h"
#include "obd/pid_database.h"
#include "ui/menu_state.h"
#include "ui/ui_common.h"
#include "ui/tft/tft_icons.h"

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
static void setText(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0)
        lv_label_set_text(label, text);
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
    lv_obj_t *icon;
    lv_obj_t *units;
    lv_obj_t *value;
};
static Slot slots[MAX_SLOTS];
static lv_obj_t *gaugeRoot;
static lv_obj_t *dividers[3];                 // две горизонтальные + одна вертикальная
static lv_obj_t *linkDot;
static lv_obj_t *overlay, *overlayTitle, *overlayDots[MAX_DOTS];

// Ячейка: центр значения, шрифт, размер иконки (иконка над значением)
struct Cell { int16_t x, y; const lv_font_t *font; int16_t icon; };
static const Cell LAYOUTS[MAX_SLOTS + 1][MAX_SLOTS] = {
    /* 0 */ {},
    /* 1 */ {{CX, 138, FONT_HUGE, 28}},
    /* 2 */ {{CX, 78, FONT_HUGE, 24}, {CX, 172, FONT_HUGE, 24}},
    /* 3 */ {{CX, 72, FONT_HUGE, 22}, {62, 170, FONT_LARGE, 22}, {178, 170, FONT_LARGE, 22}},
    /* 4 */ {{62, 86, FONT_LARGE, 22}, {178, 86, FONT_LARGE, 22},
             {62, 176, FONT_LARGE, 22}, {178, 176, FONT_LARGE, 22}},
    /* 5 */ {{62, 64, FONT_MEDIUM, 18}, {178, 64, FONT_MEDIUM, 18},
             {62, 134, FONT_MEDIUM, 18}, {178, 134, FONT_MEDIUM, 18}, {CX, 200, FONT_MEDIUM, 18}},
    /* 6 */ {{62, 64, FONT_MEDIUM, 18}, {178, 64, FONT_MEDIUM, 18},
             {62, 134, FONT_MEDIUM, 18}, {178, 134, FONT_MEDIUM, 18},
             {84, 200, FONT_MEDIUM, 18}, {156, 200, FONT_MEDIUM, 18}},
};

// Разделители по числу значений (w = 0 — не показывать): 2 → горизонталь; 3–4 → горизонталь + вертикаль
struct Line { int16_t x, y, w, h; };
static const Line DIVS[MAX_SLOTS + 1][3] = {
    /* 0 */ {{}, {}, {}},
    /* 1 */ {{}, {}, {}},
    /* 2 */ {{20, 110, 200, 2}, {}, {}},
    /* 3 */ {{24, 104, 192, 2}, {}, {119, 104, 2, 108}},
    /* 4 */ {{20, 119, 200, 2}, {}, {119, 26, 2, 188}},
    /* 5 */ {{24, 88, 192, 2}, {24, 160, 192, 2}, {119, 28, 2, 132}},
    /* 6 */ {{24, 88, 192, 2}, {24, 160, 192, 2}, {119, 28, 2, 184}},
};

// ---------- дашборд RPM / SPEED / (температуры) ----------
static constexpr uint16_t PID_RPM = 0x4807, PID_SPEED = 0x4AB1;

// Параметры дизайна — крутите здесь
static constexpr int16_t  RPM_MAX        = 8000;
static constexpr int16_t  RPM_RED        = 7000;   // с этого значения вся дуга красная
static constexpr int16_t  RPM_ARC_SIZE   = 226;    // диаметр
static constexpr int16_t  RPM_ARC_WIDTH  = 14;
static constexpr uint16_t ARC_SWEEP      = 216;    // 60% окружности
static constexpr uint16_t ARC_START      = 90 + (360 - ARC_SWEEP) / 2; // разрыв снизу (162°)
static constexpr int16_t  RPM_VAL_Y      = -42;    // смещения от центра экрана
static constexpr int16_t  SPEED_VAL_Y    = 0;
static constexpr int16_t  TEMP_ROW1_Y    = 44;     // температуры — столбиком
static constexpr int16_t  TEMP_ROW2_Y    = 78;

struct TempItem { lv_obj_t *cont, *icon, *value, *unit; };
static lv_obj_t *dashRpmArc, *dashRpmVal, *dashSpeedVal, *dashSpeedUnit;
static TempItem dashTemp[2];
static int16_t rpmDeg = 0;     // текущий угол заливки, 0..ARC_SWEEP (целые градусы)
static bool rpmRed = false;

static bool isDashPage(const DisplayPage &p)
{
    return p.paramPids[0] == PID_RPM && p.paramPids[1] == PID_SPEED;
}

// Дуга — собственный виджет: перерисовывается только сектор между старым и новым углом
static void rpmArcDraw(lv_event_t *e)
{
    lv_obj_t *o = (lv_obj_t *)lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);

    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = a.x1 + RPM_ARC_SIZE / 2;
    d.center.y = a.y1 + RPM_ARC_SIZE / 2;
    d.radius = RPM_ARC_SIZE / 2;
    d.width = RPM_ARC_WIDTH;
    d.rounded = 1;

    d.color = rpmRed ? lv_color_hex(0x3A1414) : lv_color_hex(0x20242B);
    d.start_angle = ARC_START;
    d.end_angle = ARC_START + ARC_SWEEP;
    lv_draw_arc(layer, &d);

    if (rpmDeg > 0)
    {
        d.color = rpmRed ? COL_ERR : COL_OK;
        d.end_angle = ARC_START + rpmDeg;
        lv_draw_arc(layer, &d);
    }
}

static void setRpmArc(int16_t deg, bool red)
{
    bool redChanged = (red != rpmRed);
    if (deg == rpmDeg && !redChanged)
        return;

    int16_t lo = redChanged ? 0 : min(deg, rpmDeg);
    int16_t hi = redChanged ? (int16_t)ARC_SWEEP : max(deg, rpmDeg);
    rpmDeg = deg;
    rpmRed = red;

    lv_area_t o, inv;
    lv_obj_get_coords(dashRpmArc, &o);
    lv_draw_arc_get_area(o.x1 + RPM_ARC_SIZE / 2, o.y1 + RPM_ARC_SIZE / 2, RPM_ARC_SIZE / 2,
                         (ARC_START + lo) % 360, (ARC_START + hi) % 360,
                         RPM_ARC_WIDTH, true, &inv);
    lv_obj_invalidate_area(dashRpmArc, &inv);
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

static void createDash(lv_obj_t *parent)
{
    dashRpmArc = lv_obj_create(parent);
    lv_obj_remove_style_all(dashRpmArc);
    lv_obj_set_size(dashRpmArc, RPM_ARC_SIZE, RPM_ARC_SIZE);
    lv_obj_center(dashRpmArc);
    lv_obj_remove_flag(dashRpmArc, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_event_cb(dashRpmArc, rpmArcDraw, LV_EVENT_DRAW_MAIN, nullptr);

    dashRpmVal = makeLabel(parent, FONT_HUGE, COL_TEXT);
    dashSpeedVal = makeLabel(parent, FONT_LARGE, COL_TEXT);
    dashSpeedUnit = makeLabel(parent, FONT_SMALL, COL_DIM);

    for (TempItem &t : dashTemp)
    {
        t.cont = makeFlexRow(parent);
        t.icon = iconCreate(t.cont);
        t.value = makeLabel(t.cont, FONT_MEDIUM, COL_TEXT);
        t.unit = makeLabel(t.cont, FONT_SMALL, COL_DIM);
    }
}

static void setDashHidden(bool hidden)
{
    lv_obj_t *all[] = {dashRpmArc, dashRpmVal, dashSpeedVal, dashSpeedUnit, dashTemp[0].cont, dashTemp[1].cont};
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

static void layoutDash(const DisplayPage &page)
{
    lv_obj_align(dashRpmVal, LV_ALIGN_CENTER, 0, RPM_VAL_Y);

    const OBDParameter *spd = findParamByPid(PID_SPEED);
    char u[8];
    unitText(u, sizeof(u), spd);
    setText(dashSpeedUnit, u);

    uint8_t temps = 0;
    for (uint8_t k = 0; k < 2; k++)
    {
        uint16_t pid = page.paramPids[2 + k];
        bool used = pid != 0;
        setHidden(dashTemp[k].cont, !used);
        if (!used)
            continue;
        temps++;
        IconType ic = iconForPid(pid);
        iconSet(dashTemp[k].icon, ic, 18, COL_ACCENT);
        setHidden(dashTemp[k].icon, ic == ICON_NONE);
        unitText(u, sizeof(u), findParamByPid(pid));
        setText(dashTemp[k].unit, u);
    }
    // две температуры — друг под другом, одна — чуть ниже середины
    if (temps == 2)
    {
        lv_obj_align(dashTemp[0].cont, LV_ALIGN_CENTER, 0, TEMP_ROW1_Y);
        lv_obj_align(dashTemp[1].cont, LV_ALIGN_CENTER, 0, TEMP_ROW2_Y);
    }
    else
        lv_obj_align(dashTemp[0].cont, LV_ALIGN_CENTER, 0, (TEMP_ROW1_Y + TEMP_ROW2_Y) / 2);
}

static void updateDash(const DisplayPage &page)
{
    char buf[24];
    const OBDParameter *rpm = findParamByPid(PID_RPM);
    const OBDParameter *spd = findParamByPid(PID_SPEED);

    if (rpm)
    {
        formatValue(buf, sizeof(buf), rpm);
        setText(dashRpmVal, buf);
        lv_obj_align(dashRpmVal, LV_ALIGN_CENTER, 0, RPM_VAL_Y);
        float v = paramHasValue(*rpm) ? paramDisplayValue(*rpm) : 0;
        v = constrain(v, 0.0f, (float)RPM_MAX);
        // целые градусы: дуга перерисовывается ~раз в 37 об/мин, а не на каждое значение
        setRpmArc((int16_t)(v * ARC_SWEEP / RPM_MAX), v >= RPM_RED);
    }
    if (spd)
    {
        formatValue(buf, sizeof(buf), spd);
        setText(dashSpeedVal, buf);
        lv_obj_align(dashSpeedVal, LV_ALIGN_CENTER, -12, SPEED_VAL_Y);
        lv_obj_align_to(dashSpeedUnit, dashSpeedVal, LV_ALIGN_OUT_RIGHT_BOTTOM, 4, -3);
    }
    for (uint8_t k = 0; k < 2; k++)
    {
        uint16_t pid = page.paramPids[2 + k];
        const OBDParameter *p = pid ? findParamByPid(pid) : nullptr;
        if (!p)
            continue;
        formatValue(buf, sizeof(buf), p);
        setText(dashTemp[k].value, buf);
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
        slots[i].icon = iconCreate(gaugeRoot);
        slots[i].units = makeLabel(gaugeRoot, FONT_SMALL, COL_ACCENT);
        slots[i].value = makeLabel(gaugeRoot, FONT_LARGE, COL_TEXT);
    }
    createDash(gaugeRoot);
    setDashHidden(true);

    // индикатор связи (виден только пока адаптер не подключён)
    linkDot = lv_obj_create(scrGauge);
    lv_obj_remove_style_all(linkDot);
    lv_obj_set_size(linkDot, 12, 12);
    lv_obj_set_style_radius(linkDot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(linkDot, LV_OPA_COVER, 0);
    lv_obj_align(linkDot, LV_ALIGN_BOTTOM_MID, 0, -14);
    setHidden(linkDot, true);

    // оверлей: название страницы + точки (поверх всего)
    overlay = lv_obj_create(scrGauge);
    lv_obj_remove_style_all(overlay);
    lv_obj_set_size(overlay, 190, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(overlay, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_90, 0);
    lv_obj_set_style_radius(overlay, 18, 0);
    lv_obj_set_style_border_width(overlay, 1, 0);
    lv_obj_set_style_border_color(overlay, COL_ACCENT, 0);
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
    setText(overlayTitle, page.label.c_str());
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

static void tickLinkDot()
{
    LinkStatus st = getLinkStatus();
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

static void applyLayout(const DisplayPage &page, uint8_t n)
{
    bool dash = isDashPage(page);
    setDashHidden(!dash);
    if (dash)
    {
        layoutDash(page);
        n = 0;
    }

    const Line *L = DIVS[n];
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
        bool used = i < n;
        setHidden(slots[i].value, !used);
        if (!used)
        {
            setHidden(slots[i].units, true);
            setHidden(slots[i].icon, true);
            continue;
        }

        const Cell &C = LAYOUTS[n][i];
        lv_obj_set_style_text_font(slots[i].value, C.font, 0);
        const OBDParameter *p = findParamByPid(page.paramPids[i]);
        IconType ic = iconForPid(page.paramPids[i]);
        if (ic != ICON_NONE)
            iconSet(slots[i].icon, ic, C.icon, COL_ACCENT);
        setHidden(slots[i].icon, ic == ICON_NONE);
        setHidden(slots[i].units, ic != ICON_NONE);
        setText(slots[i].units, (p && p->units) ? p->units : "");
        lv_obj_align(slots[i].value, LV_ALIGN_CENTER, C.x - CX, C.y - CY);
        lv_obj_align_to(slots[i].units, slots[i].value, LV_ALIGN_OUT_TOP_MID, 0, -2);
        lv_obj_align_to(slots[i].icon, slots[i].value, LV_ALIGN_OUT_TOP_MID, 0, -2);
    }
}

static void updateGauge()
{
    const DisplayPage &page = getCurrentPage();
    uint8_t n = pageParamCount(page);
    if (n > MAX_SLOTS)
        n = MAX_SLOTS;

    if (layoutProfile != currentProfile || layoutPage != currentPage)
    {
        bool first = (layoutProfile == 0xFF);
        layoutProfile = currentProfile;
        layoutPage = currentPage;
        applyLayout(page, n);
        if (!first)
            showOverlay(page);
    }

    if (isDashPage(page))
        updateDash(page);
    else
    {
        char buf[16];
        for (uint8_t i = 0; i < n; i++)
        {
            const OBDParameter *p = findParamByPid(page.paramPids[i]);
            if (!p)
                continue;
            formatValue(buf, sizeof(buf), p);
            setText(slots[i].value, buf);
            // центр ячейки остаётся на месте при смене ширины текста
            const Cell &C = LAYOUTS[n][i];
            lv_obj_align(slots[i].value, LV_ALIGN_CENTER, C.x - CX, C.y - CY);
            lv_obj_align_to(slots[i].units, slots[i].value, LV_ALIGN_OUT_TOP_MID, 0, -2);
            lv_obj_align_to(slots[i].icon, slots[i].value, LV_ALIGN_OUT_TOP_MID, 0, -2);
        }
    }

    tickOverlay();
    if (lv_obj_has_flag(overlay, LV_OBJ_FLAG_HIDDEN))
        tickLinkDot();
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
