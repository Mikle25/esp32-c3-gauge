#!/usr/bin/env python3
"""Генератор 1-битных иконок для OLED.

Формы иконок повторяют векторный рисунок TFT (src/ui/tft/tft_icons.cpp, функция drawIcon,
сетка 32x32). Скрипт растеризует их в 8x8 и 16x16 и пишет src/ui/oled/icons_bitmap.h.
Порядок иконок берётся из enum IconType в src/ui/icon_map.h.

Запуск из корня проекта:  python3 tools/gen_oled_icons.py [--preview]
Если меняете форму иконки в tft_icons.cpp — поправьте её и здесь (функция ICONS ниже).
"""
import math, re, sys, pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
SS = 6            # подвыборок на пиксель по каждой оси
THRESH = 0.34     # доля покрытия, с которой пиксель включается

# ---------- примитивы: каждый возвращает функцию «точка внутри?» в координатах 32x32 ----------
def line(x1, y1, x2, y2, w, rnd=True):
    dx, dy = x2 - x1, y2 - y1
    L2 = dx * dx + dy * dy
    def f(px, py, minw):
        hw = max(w, minw) / 2
        if L2 == 0:
            return (px - x1) ** 2 + (py - y1) ** 2 <= hw * hw
        t = ((px - x1) * dx + (py - y1) * dy) / L2
        if not rnd and (t < 0 or t > 1):
            return False
        t = max(0.0, min(1.0, t))
        qx, qy = x1 + t * dx, y1 + t * dy
        return (px - qx) ** 2 + (py - qy) ** 2 <= hw * hw
    return f

def poly(pts, w):
    segs = [line(*pts[i], *pts[i + 1], w) for i in range(len(pts) - 1)]
    return lambda px, py, minw: any(s(px, py, minw) for s in segs)

def arc(cx, cy, r, w, a0, a1):
    def f(px, py, minw):
        hw = max(w, minw) / 2
        d = math.hypot(px - cx, py - cy)
        if abs(d - r) > hw:
            return False
        if a1 - a0 >= 360:
            return True
        ang = math.degrees(math.atan2(py - cy, px - cx)) % 360
        return (ang - a0) % 360 <= (a1 - a0)
    return f

def rrect_in(px, py, x1, y1, x2, y2, r):
    if not (x1 <= px < x2 and y1 <= py < y2):
        return False
    r = min(r, (x2 - x1) / 2, (y2 - y1) / 2)
    if r <= 0:
        return True
    cx = min(max(px, x1 + r), x2 - r)
    cy = min(max(py, y1 + r), y2 - r)
    return (px - cx) ** 2 + (py - cy) ** 2 <= r * r

def rect(x1, y1, x2, y2, radius, filled, w=2.4):
    def f(px, py, minw):
        if not rrect_in(px, py, x1, y1, x2, y2, radius):
            return False
        if filled:
            return True
        ww = max(w, minw)
        return not rrect_in(px, py, x1 + ww, y1 + ww, x2 - ww, y2 - ww, max(0, radius - ww))
    return f

def disc(cx, cy, r):
    return rect(cx - r, cy - r, cx + r, cy + r, r, True)

def tri(x1, y1, x2, y2, x3, y3):
    def f(px, py, minw):
        def s(ax, ay, bx, by):
            return (px - bx) * (ay - by) - (ax - bx) * (py - by)
        d1, d2, d3 = s(x1, y1, x2, y2), s(x2, y2, x3, y3), s(x3, y3, x1, y1)
        neg = d1 < 0 or d2 < 0 or d3 < 0
        pos = d1 > 0 or d2 > 0 or d3 > 0
        return not (neg and pos)
    return f

def thermometer(cx, top, bottom):
    return [rect(cx - 3, top, cx + 3, bottom - 5, 3, False, 2.2),
            disc(cx, bottom - 2, 4.5)]   # без линии «ртути»: на 16 px она заливает трубку

def wave(x, y, ln):
    q = ln / 4
    return [poly([(x, y), (x + q, y - 2.5), (x + 2 * q, y), (x + 3 * q, y + 2.5), (x + 4 * q, y)], 2.2)]

R = math.radians
def ICONS():
    d = {}
    d['ICON_TURBO'] = [arc(16, 16, 12.5, 2.4, 0, 360)] + [
        line(16 + 3.5 * math.cos(R(k * 60)), 16 + 3.5 * math.sin(R(k * 60)),
             16 + 10.5 * math.cos(R(k * 60) + 0.35), 16 + 10.5 * math.sin(R(k * 60) + 0.35), 2.4)
        for k in range(6)] + [disc(16, 16, 3.0)]
    d['ICON_OIL'] = [rect(5, 14, 21, 27, 3, False), line(8, 11, 15, 11, 2.4), line(11.5, 11, 11.5, 14, 2.4),
                     line(21, 17, 28, 10, 2.4), line(5, 18, 1.5, 14, 2.4),
                     tri(28, 14.5, 25.5, 20, 30.5, 20), disc(28, 21, 2.7)]
    d['ICON_COOLANT'] = thermometer(10, 3, 28) + wave(18, 13, 12) + wave(18, 21, 12)
    d['ICON_GEARBOX'] = [arc(16, 16, 8, 3.0, 0, 360)] + [
        line(16 + 9.5 * math.cos(R(k * 45)), 16 + 9.5 * math.sin(R(k * 45)),
             16 + 13.5 * math.cos(R(k * 45)), 16 + 13.5 * math.sin(R(k * 45)), 4.0, False)
        for k in range(8)] + [disc(16, 16, 2.5)]
    d['ICON_INTAKE'] = thermometer(8, 3, 28) + [line(16, 9, 29, 9, 2.2), line(16, 16, 26, 16, 2.2), line(16, 23, 29, 23, 2.2)]
    d['ICON_FUEL'] = [rect(4, 4, 18, 28, 2, False), rect(7.5, 7.5, 14.5, 14, 1, True), line(2, 28, 20, 28, 2.4),
                      poly([(18, 11), (23, 11), (25.5, 14), (25.5, 22)], 2.2), disc(25.5, 22.5, 2.2)]
    d['ICON_BATTERY'] = [rect(3, 9, 29, 27, 2, False), rect(7, 5, 11, 9, 0, True), rect(21, 5, 25, 9, 0, True),
                         line(8, 18, 14, 18, 2.2), line(11, 15, 11, 21, 2.2), line(20, 18, 26, 18, 2.2)]
    d['ICON_SPEED'] = [arc(16, 19, 12, 2.4, 180, 360), line(16, 19, 23, 11, 2.4), disc(16, 19, 2.6)]
    d['ICON_RPM'] = [arc(16, 17, 12, 2.4, 150, 390)] + [
        line(16 + 9 * math.cos(R(150 + k * 60)), 17 + 9 * math.sin(R(150 + k * 60)),
             16 + 12 * math.cos(R(150 + k * 60)), 17 + 12 * math.sin(R(150 + k * 60)), 2.0, False)
        for k in range(5)] + [line(16, 17, 10, 10, 2.4), disc(16, 17, 2.6)]
    d['ICON_THROTTLE'] = [poly([(11, 3), (21, 3), (22, 21), (14, 29), (10, 29)], 2.4), line(10, 29, 11, 3, 2.4),
                          line(14, 10, 19, 10, 2.0), line(14, 15, 19, 15, 2.0)]
    d['ICON_LAMBDA'] = [line(9, 5, 23, 27, 2.8), line(16, 16, 8, 27, 2.8), arc(16, 16, 14, 1.6, 0, 360)]
    d['ICON_CATALYST'] = [rect(7, 8, 25, 24, 7, False), line(2, 16, 7, 16, 2.4), line(25, 16, 30, 16, 2.4),
                          line(12, 11, 12, 21, 2.0), line(16, 10, 16, 22, 2.0), line(20, 11, 20, 21, 2.0)]
    d['ICON_MAF'] = [line(3, 9 + k * 7, 22, 9 + k * 7, 2.4) for k in range(3)] + [tri(22, 4, 30, 16, 22, 28)]
    d['ICON_RAIL'] = [rect(3, 5, 29, 12, 3, False)] + sum(
        [[line(8 + k * 8, 12, 8 + k * 8, 21, 2.4), tri(8 + k * 8 - 2.5, 21, 8 + k * 8 + 2.5, 21, 8 + k * 8, 28)]
         for k in range(3)], [])
    d['ICON_TEMP'] = thermometer(13, 3, 28) + [line(21, 8, 27, 8, 2.0), line(21, 14, 27, 14, 2.0), line(21, 20, 27, 20, 2.0)]
    d['ICON_PRESSURE'] = [arc(16, 15, 12, 2.4, 0, 360), line(16, 15, 22, 9, 2.4), disc(16, 15, 2.4), rect(12, 27, 20, 30, 1, True)]
    d['ICON_OIL_LEVEL'] = [rect(4, 4, 18, 28, 2, False), line(4, 15, 18, 15, 2.0), line(24, 4, 24, 26, 2.4),
                           disc(24, 27, 2.2), line(7, 22, 15, 22, 2.0)]
    d['ICON_ENGINE'] = [rect(7, 10, 25, 24, 2, False), rect(11, 5, 21, 10, 0, True), line(2, 14, 7, 14, 2.4),
                        line(2, 14, 2, 22, 2.4), line(25, 14, 30, 14, 2.4), line(30, 14, 30, 22, 2.4)]
    d['ICON_TRIM'] = [line(9, 4, 9, 14, 2.4), line(4, 9, 14, 9, 2.4), line(18, 9, 28, 9, 2.4),
                      poly([(4, 28), (11, 20), (17, 25), (28, 16)], 2.4)]
    d['ICON_VOLTAGE'] = [tri(18, 2, 7, 18, 16, 18), tri(14, 30, 25, 14, 16, 14)]
    d['ICON_LOAD'] = [arc(16, 19, 12, 2.4, 180, 360)] + [
        line(16 + 12 * math.cos(R(195 + k * 50)), 19 + 12 * math.sin(R(195 + k * 50)),
             16 + 8 * math.cos(R(195 + k * 50)), 19 + 8 * math.sin(R(195 + k * 50)), 2.4, False)
        for k in range(4)] + [line(16, 28, 16, 19, 2.4), rect(4, 26, 28, 29, 1, True)]
    d['ICON_AMBIENT'] = thermometer(10, 3, 28) + [arc(22, 14, 3.5, 2.2, 0, 360)] + [
        line(22 + 6.5 * math.cos(R(k * 45)), 14 + 6.5 * math.sin(R(k * 45)),
             22 + 9 * math.cos(R(k * 45)), 14 + 9 * math.sin(R(k * 45)), 2.0) for k in range(8)]
    return d


# ---------- 8x8: рисуем вручную (автоматическая растеризация на 8 пикселях даёт кашу) ----------
# '#' = пиксель включён. Меняйте рисунки прямо здесь и перегенерируйте.
ICONS8 = {
    'ICON_TURBO': """
        ..####..
        .#..#.#.
        #.#..#.#
        #..##..#
        #..##..#
        #.#..#.#
        .#.#..#.
        ..####..""",
    'ICON_OIL': """
        ........
        .....##.
        .##.##..
        ######..
        #.####..
        #.####.#
        .#####..
        ..###...""",
    'ICON_COOLANT': """
        .##.....
        .##.....
        .##.##..
        .##.....
        .##.##..
        ####....
        ####....
        .##.....""",
    'ICON_GEARBOX': """
        ...##...
        .#.##.#.
        ..####..
        ###..###
        ###..###
        ..####..
        .#.##.#.
        ...##...""",
    'ICON_INTAKE': """
        .##.....
        .##.....
        .##.####
        .##.....
        .##.###.
        ####....
        ####.###
        .##.....""",
    'ICON_FUEL': """
        .####...
        .#..#.#.
        .####.##
        .#..#..#
        .#..#..#
        .#..#.##
        .#..#.#.
        ######..""",
    'ICON_BATTERY': """
        .##..##.
        ########
        #......#
        #.#....#
        ###.##.#
        #.#....#
        #......#
        ########""",
    'ICON_SPEED': """
        ..####..
        .#....#.
        #....#.#
        #...#..#
        #..#...#
        ...##...
        ........
        ........""",
    'ICON_RPM': """
        ..####..
        .#.##.#.
        #..#...#
        #.##...#
        #......#
        .#....#.
        ..####..
        ........""",
    'ICON_THROTTLE': """
        ..###...
        ..#.#...
        ..###...
        ..###...
        ..#.#...
        .#..#...
        .####...
        .####...""",
    'ICON_LAMBDA': """
        #.......
        .#......
        ..#.....
        ..##....
        ...##...
        ..#..#..
        .#....#.
        #......#""",
    'ICON_CATALYST': """
        ........
        ..####..
        .######.
        #.#.#.##
        #.#.#.##
        .######.
        ..####..
        ........""",
    'ICON_MAF': """
        ........
        .#####..
        ......#.
        #######.
        ......#.
        .#####..
        ........
        ........""",
    'ICON_RAIL': """
        ########
        #......#
        ########
        .#..#..#
        .#..#..#
        .#..#..#
        .#..#..#
        ........""",
    'ICON_TEMP': """
        .##..###
        .##.....
        .##..##.
        .##.....
        .##..###
        ####....
        ####....
        .##.....""",
    'ICON_PRESSURE': """
        ..####..
        .#....#.
        #...#..#
        #..#...#
        #.#....#
        #......#
        .#....#.
        ..####..""",
    'ICON_OIL_LEVEL': """
        ...#....
        ..#.#...
        ..#.#...
        .#...#..
        .#####..
        .#...#..
        .#...#..
        ..###...""",
    'ICON_ENGINE': """
        ...##...
        .######.
        ########
        #.####.#
        #.####.#
        ########
        .######.
        ........""",
    'ICON_TRIM': """
        .#......
        ###.###.
        .#......
        ........
        #.......
        .#....#.
        ..#..#..
        ...##...""",
    'ICON_VOLTAGE': """
        ...###..
        ..###...
        .###....
        .######.
        ...##...
        ..##....
        .##.....
        .#......""",
    'ICON_LOAD': """
        ..####..
        .#.##.#.
        #..#...#
        #..#...#
        #..#...#
        ........
        ########
        ########""",
    'ICON_AMBIENT': """
        .##...#.
        .##..###
        .##...#.
        .##.....
        .##.....
        ####....
        ####....
        .##.....""",
}

def art8(name):
    rows = [r.strip() for r in ICONS8[name].strip().splitlines()]
    assert len(rows) == 8 and all(len(r) == 8 for r in rows), name
    return [int(r.replace('#', '1').replace('.', '0'), 2) for r in rows]


# ---------- 16x16: ручные рисунки для иконок, которые важно узнавать с первого взгляда ----------
ICONS16 = {
    'ICON_OIL': """
        ................
        ................
        ................
        ...............#
        ..............##
        .....####....##.
        ......##....##..
        ...##########...
        .###.......#....
        .#.#.......#....
        .#.#.......#..#.
        .#.#.......#.###
        .###.......#.###
        ...#########..#.
        ................
        ................""",
}

def art16(name):
    rows = [r.strip() for r in ICONS16[name].strip().splitlines()]
    assert len(rows) == 16 and all(len(r) == 16 for r in rows), (name, [len(r) for r in rows])
    return [int(r.replace('#', '1').replace('.', '0'), 2) for r in rows]

def raster(shapes, n):
    unit = 32.0 / n            # размер пикселя в единицах сетки 32x32
    minw = unit * 0.9          # линия не тоньше ~1 пикселя
    rows = []
    for y in range(n):
        row = 0
        for x in range(n):
            hit = 0
            for sy in range(SS):
                for sx in range(SS):
                    px = (x + (sx + 0.5) / SS) * unit
                    py = (y + (sy + 0.5) / SS) * unit
                    if any(s(px, py, minw) for s in shapes):
                        hit += 1
            if hit / (SS * SS) >= THRESH:
                row |= 1 << (n - 1 - x)
        rows.append(row)
    return rows

def to_bytes(rows, n):
    out = []
    for r in rows:
        if n == 8:
            out.append(r)
        else:
            out += [(r >> 8) & 0xFF, r & 0xFF]
    return out

def enum_names():
    src = (ROOT / 'src/ui/icon_map.h').read_text()
    body = src[src.index('enum IconType'):]
    body = body[:body.index('};')]
    return re.findall(r'^\s*(ICON_[A-Z0-9_]+)', body, re.M)

def main():
    names = enum_names()
    icons = ICONS()
    missing = [n for n in names if n not in icons and n not in ('ICON_NONE', 'ICON_COUNT')]
    extra = [n for n in icons if n not in names]
    if extra:
        sys.exit('в скрипте есть иконки, которых нет в enum: %s' % extra)
    real = [n for n in names if n not in ('ICON_NONE', 'ICON_COUNT')]

    lines = ['#pragma once', '#include <Arduino.h>', '#include "ui/icon_map.h"', '',
             '// АВТОГЕНЕРАЦИЯ: tools/gen_oled_icons.py (формы — из src/ui/tft/tft_icons.cpp). Не править руками.',
             '// Индекс = IconType. Формат Adafruit drawBitmap: строки по байтам, старший бит слева.', '']
    for n in (8, 16):
        bpr = n // 8
        lines.append('static const unsigned char ICON%d[ICON_COUNT][%d] PROGMEM = {' % (n, n * bpr))
        for name in names:
            if name == 'ICON_COUNT':
                continue
            if name == 'ICON_NONE':
                data = [0] * (n * bpr)
            elif n == 8 and name in ICONS8:
                data = art8(name)
            elif n == 16 and name in ICONS16:
                data = to_bytes(art16(name), 16)
            elif name in icons:
                data = to_bytes(raster(icons[name], n), n)
            else:
                data = [0] * (n * bpr)
            lines.append('    {' + ', '.join('0x%02X' % b for b in data) + '},  // ' + name)
            if '--preview' in sys.argv and name in icons:
                rows = art8(name) if (n == 8 and name in ICONS8) else art16(name) if (n == 16 and name in ICONS16) else raster(icons[name], n)
                print(name, n)
                for r in rows:
                    print('  ' + ''.join('#' if r >> (n - 1 - x) & 1 else '.' for x in range(n)))
        lines.append('};')
        lines.append('')
    (ROOT / 'src/ui/oled/icons_bitmap.h').write_text('\n'.join(lines))
    if missing:
        print('нет формы для:', missing)
    print('OK: src/ui/oled/icons_bitmap.h,', len(real), 'иконок')

main()
