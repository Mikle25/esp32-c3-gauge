#include "ui/tft/tft_icons.h"

#if defined(DISPLAY_TFT)

#include <math.h>

// Все иконки нарисованы на сетке 32x32 и масштабируются.
namespace
{
struct Ctx
{
    lv_layer_t *layer;
    int32_t x0, y0;
    float s;
    lv_color_t col;
};

inline int32_t X(const Ctx &c, float v) { return c.x0 + (int32_t)lroundf(v * c.s); }
inline int32_t Y(const Ctx &c, float v) { return c.y0 + (int32_t)lroundf(v * c.s); }

void line(const Ctx &c, float x1, float y1, float x2, float y2, float w, bool round = true)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = X(c, x1); d.p1.y = Y(c, y1);
    d.p2.x = X(c, x2); d.p2.y = Y(c, y2);
    d.color = c.col;
    d.width = (int32_t)fmaxf(1.0f, lroundf(w * c.s));
    d.round_start = d.round_end = round;
    lv_draw_line(c.layer, &d);
}

void poly(const Ctx &c, const float *pts, uint8_t n, float w)
{
    for (uint8_t i = 0; i + 1 < n; i++)
        line(c, pts[i * 2], pts[i * 2 + 1], pts[i * 2 + 2], pts[i * 2 + 3], w);
}

// дуга по центру линии радиуса r (углы LVGL: 0 = 3 часа, по часовой)
void arc(const Ctx &c, float cx, float cy, float r, float w, int a0, int a1)
{
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = X(c, cx);
    d.center.y = Y(c, cy);
    d.width = (int32_t)fmaxf(1.0f, lroundf(w * c.s));
    d.radius = (uint16_t)lroundf((r + w / 2) * c.s);
    d.start_angle = a0;
    d.end_angle = a1;
    d.color = c.col;
    d.rounded = 1;
    lv_draw_arc(c.layer, &d);
}

void rect(const Ctx &c, float x1, float y1, float x2, float y2, float radius, bool filled, float w = 2.4f)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = (int32_t)lroundf(radius * c.s);
    if (filled)
    {
        d.bg_color = c.col;
        d.bg_opa = LV_OPA_COVER;
    }
    else
    {
        d.bg_opa = LV_OPA_TRANSP;
        d.border_color = c.col;
        d.border_opa = LV_OPA_COVER;
        d.border_width = (int32_t)fmaxf(1.0f, lroundf(w * c.s));
    }
    lv_area_t a = {X(c, x1), Y(c, y1), X(c, x2) - 1, Y(c, y2) - 1};
    lv_draw_rect(c.layer, &d, &a);
}

void disc(const Ctx &c, float cx, float cy, float r)
{
    rect(c, cx - r, cy - r, cx + r, cy + r, r, true);
}

void thermometer(const Ctx &c, float cx, float top, float bottomY)
{
    // трубка + колба с «ртутью»
    rect(c, cx - 3, top, cx + 3, bottomY - 5, 3, false, 2.2f);
    line(c, cx, top + 7, cx, bottomY - 4, 2.0f);
    disc(c, cx, bottomY - 2, 4.5f);
}

void tri(const Ctx &c, float x1, float y1, float x2, float y2, float x3, float y3)
{
    lv_draw_triangle_dsc_t t;
    lv_draw_triangle_dsc_init(&t);
    t.bg_color = c.col;
    t.bg_opa = LV_OPA_COVER;
    t.p[0].x = X(c, x1); t.p[0].y = Y(c, y1);
    t.p[1].x = X(c, x2); t.p[1].y = Y(c, y2);
    t.p[2].x = X(c, x3); t.p[2].y = Y(c, y3);
    lv_draw_triangle(c.layer, &t);
}

void wave(const Ctx &c, float x, float y, float len)
{
    float q = len / 4;
    float p[] = {x, y, x + q, y - 2.5f, x + 2 * q, y, x + 3 * q, y + 2.5f, x + 4 * q, y};
    poly(c, p, 5, 2.2f);
}

void drawIcon(const Ctx &c, IconType t)
{
    switch (t)
    {
    case ICON_TURBO:
        arc(c, 16, 16, 12.5f, 2.4f, 0, 360);
        for (int k = 0; k < 6; k++)
        {
            float a = k * 60.0f * (float)M_PI / 180.0f;
            line(c, 16 + 3.5f * cosf(a), 16 + 3.5f * sinf(a),
                 16 + 10.5f * cosf(a + 0.35f), 16 + 10.5f * sinf(a + 0.35f), 2.4f);
        }
        disc(c, 16, 16, 3.0f);
        break;

    case ICON_OIL:
        rect(c, 5, 14, 21, 27, 3, false);        // корпус
        line(c, 8, 11, 15, 11, 2.4f);            // крышка
        line(c, 11.5f, 11, 11.5f, 14, 2.4f);
        line(c, 21, 17, 28, 10, 2.4f);           // носик
        line(c, 5, 18, 1.5f, 14, 2.4f);          // ручка
        {
            lv_draw_triangle_dsc_t t;
            lv_draw_triangle_dsc_init(&t);
            t.bg_color = c.col;
            t.bg_opa = LV_OPA_COVER;
            t.p[0].x = X(c, 28); t.p[0].y = Y(c, 14.5f);
            t.p[1].x = X(c, 25.5f); t.p[1].y = Y(c, 20);
            t.p[2].x = X(c, 30.5f); t.p[2].y = Y(c, 20);
            lv_draw_triangle(c.layer, &t);
            disc(c, 28, 21, 2.7f);               // капля
        }
        break;

    case ICON_COOLANT:
        thermometer(c, 10, 3, 28);
        wave(c, 18, 13, 12);
        wave(c, 18, 21, 12);
        break;

    case ICON_GEARBOX:
        arc(c, 16, 16, 8, 3.0f, 0, 360);
        for (int k = 0; k < 8; k++)
        {
            float a = k * 45.0f * (float)M_PI / 180.0f;
            line(c, 16 + 9.5f * cosf(a), 16 + 9.5f * sinf(a),
                 16 + 13.5f * cosf(a), 16 + 13.5f * sinf(a), 4.0f, false);
        }
        disc(c, 16, 16, 2.5f);
        break;

    case ICON_INTAKE:
        thermometer(c, 8, 3, 28);
        line(c, 16, 9, 29, 9, 2.2f);
        line(c, 16, 16, 26, 16, 2.2f);
        line(c, 16, 23, 29, 23, 2.2f);
        break;

    case ICON_FUEL:
        rect(c, 4, 4, 18, 28, 2, false);         // колонка
        rect(c, 7.5f, 7.5f, 14.5f, 14, 1, true); // окошко
        line(c, 2, 28, 20, 28, 2.4f);            // основание
        {
            float p[] = {18, 11, 23, 11, 25.5f, 14, 25.5f, 22};
            poly(c, p, 4, 2.2f);
        }
        disc(c, 25.5f, 22.5f, 2.2f);
        break;

    case ICON_BATTERY:
        rect(c, 3, 9, 29, 27, 2, false);
        rect(c, 7, 5, 11, 9, 0, true);
        rect(c, 21, 5, 25, 9, 0, true);
        line(c, 8, 18, 14, 18, 2.2f);            // +
        line(c, 11, 15, 11, 21, 2.2f);
        line(c, 20, 18, 26, 18, 2.2f);           // −
        break;

    case ICON_SPEED:
        arc(c, 16, 19, 12, 2.4f, 180, 360);
        line(c, 16, 19, 23, 11, 2.4f);
        disc(c, 16, 19, 2.6f);
        break;

    case ICON_RPM:
        arc(c, 16, 17, 12, 2.4f, 150, 390);
        for (int k = 0; k <= 4; k++)
        {
            float a = (150 + k * 60) * (float)M_PI / 180.0f;
            line(c, 16 + 9.0f * cosf(a), 17 + 9.0f * sinf(a),
                 16 + 12.0f * cosf(a), 17 + 12.0f * sinf(a), 2.0f, false);
        }
        line(c, 16, 17, 10, 10, 2.4f);
        disc(c, 16, 17, 2.6f);
        break;

    case ICON_THROTTLE:
        {
            float p[] = {11, 3, 21, 3, 22, 21, 14, 29, 10, 29};
            poly(c, p, 5, 2.4f);
            line(c, 10, 29, 11, 3, 2.4f);
            line(c, 14, 10, 19, 10, 2.0f);
            line(c, 14, 15, 19, 15, 2.0f);
        }
        break;

    case ICON_LAMBDA:
        line(c, 9, 5, 23, 27, 2.8f);
        line(c, 16, 16, 8, 27, 2.8f);
        arc(c, 16, 16, 14, 1.6f, 0, 360);
        break;

    case ICON_CATALYST:
        rect(c, 7, 8, 25, 24, 7, false);
        line(c, 2, 16, 7, 16, 2.4f);
        line(c, 25, 16, 30, 16, 2.4f);
        line(c, 12, 11, 12, 21, 2.0f);
        line(c, 16, 10, 16, 22, 2.0f);
        line(c, 20, 11, 20, 21, 2.0f);
        break;

    case ICON_MAF:
        for (int k = 0; k < 3; k++)
        {
            float y = 9.0f + k * 7.0f;
            line(c, 3, y, 22, y, 2.4f);
        }
        tri(c, 22, 4, 30, 16, 22, 28);
        break;

    case ICON_RAIL:
        rect(c, 3, 5, 29, 12, 3, false);          // рейка
        for (int k = 0; k < 3; k++)
        {
            float x = 8.0f + k * 8.0f;
            line(c, x, 12, x, 21, 2.4f);          // форсунки
            tri(c, x - 2.5f, 21, x + 2.5f, 21, x, 28);
        }
        break;

    case ICON_TEMP:
        thermometer(c, 13, 3, 28);
        line(c, 21, 8, 27, 8, 2.0f);
        line(c, 21, 14, 27, 14, 2.0f);
        line(c, 21, 20, 27, 20, 2.0f);
        break;

    case ICON_PRESSURE:
        arc(c, 16, 15, 12, 2.4f, 0, 360);
        line(c, 16, 15, 22, 9, 2.4f);
        disc(c, 16, 15, 2.4f);
        rect(c, 12, 27, 20, 30, 1, true);
        break;

    case ICON_OIL_LEVEL:
        rect(c, 4, 4, 18, 28, 2, false);          // ёмкость
        line(c, 4, 15, 18, 15, 2.0f);             // уровень
        line(c, 24, 4, 24, 26, 2.4f);             // щуп
        disc(c, 24, 27, 2.2f);
        line(c, 7, 22, 15, 22, 2.0f);
        break;

    case ICON_ENGINE:
        rect(c, 7, 10, 25, 24, 2, false);
        rect(c, 11, 5, 21, 10, 0, true);
        line(c, 2, 14, 7, 14, 2.4f);
        line(c, 2, 14, 2, 22, 2.4f);
        line(c, 25, 14, 30, 14, 2.4f);
        line(c, 30, 14, 30, 22, 2.4f);
        break;

    case ICON_TRIM:
        line(c, 9, 4, 9, 14, 2.4f);               // +
        line(c, 4, 9, 14, 9, 2.4f);
        line(c, 18, 9, 28, 9, 2.4f);              // −
        {
            float p[] = {4, 28, 11, 20, 17, 25, 28, 16};
            poly(c, p, 4, 2.4f);
        }
        break;

    case ICON_VOLTAGE:
        tri(c, 18, 2, 7, 18, 16, 18);
        tri(c, 14, 30, 25, 14, 16, 14);
        break;

    case ICON_LOAD:
        arc(c, 16, 19, 12, 2.4f, 180, 360);
        for (int k = 0; k < 4; k++)
        {
            float a = (195 + k * 50) * (float)M_PI / 180.0f;
            line(c, 16 + 12.0f * cosf(a), 19 + 12.0f * sinf(a),
                 16 + 8.0f * cosf(a), 19 + 8.0f * sinf(a), 2.4f, false);
        }
        line(c, 16, 28, 16, 19, 2.4f);
        rect(c, 4, 26, 28, 29, 1, true);
        break;

    case ICON_AMBIENT:
        thermometer(c, 10, 3, 28);
        arc(c, 22, 14, 3.5f, 2.2f, 0, 360);      // солнце
        for (int k = 0; k < 8; k++)
        {
            float a = k * 45.0f * (float)M_PI / 180.0f;
            line(c, 22 + 6.5f * cosf(a), 14 + 6.5f * sinf(a),
                 22 + 9.0f * cosf(a), 14 + 9.0f * sinf(a), 2.0f);
        }
        break;

    default:
        break;
    }
}

void drawCb(lv_event_t *e)
{
    lv_obj_t *o = (lv_obj_t *)lv_event_get_target(e);
    IconType t = (IconType)(uintptr_t)lv_obj_get_user_data(o);
    if (t == ICON_NONE)
        return;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    Ctx c{lv_event_get_layer(e), a.x1, a.y1, (float)lv_area_get_width(&a) / 32.0f,
          lv_obj_get_style_line_color(o, LV_PART_MAIN)};
    drawIcon(c, t);
}
} // namespace

lv_obj_t *iconCreate(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_event_cb(o, drawCb, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_set_user_data(o, (void *)(uintptr_t)ICON_NONE);
    return o;
}

void iconSet(lv_obj_t *icon, IconType type, int16_t size, lv_color_t color)
{
    if (lv_obj_get_width(icon) != size)
        lv_obj_set_size(icon, size, size);
    lv_obj_set_style_line_color(icon, color, 0);
    lv_obj_set_user_data(icon, (void *)(uintptr_t)type);
    lv_obj_invalidate(icon);
}

IconType iconForPid(uint16_t pid)
{
    switch (pid)
    {
    case 0x4205: case 0x4AB0: case 0x4A2D:                             return ICON_TURBO;
    case 0x5822: case 0x586F: case 0x5862:
    case 0x442C: case 0x5811: case 0x5866:                             return ICON_OIL;
    case 0x4300:                                                       return ICON_COOLANT;
    case 0x4650:                                                       return ICON_GEARBOX;
    case 0x580F:                                                       return ICON_INTAKE;
    case 0x583B:                                                       return ICON_FUEL;
    case 0x58EF: case 0x5837:                                          return ICON_RAIL;
    case 0x5853: case 0x583C: case 0x5854: case 0x586A:                return ICON_BATTERY;
    case 0x4AB1:                                                       return ICON_SPEED;
    case 0x4807:                                                       return ICON_RPM;
    case 0x480B:                                                       return ICON_THROTTLE;
    case 0x4702: case 0x5849:                                          return ICON_LAMBDA;
    case 0x5807: case 0x4A9D:                                          return ICON_TRIM;
    case 0x5818:                                                       return ICON_MAF;
    default:                                                           return ICON_NONE;
    }
}

#endif // DISPLAY_TFT
