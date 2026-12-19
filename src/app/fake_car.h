#pragma once
#include <stdint.h>

// Проверка на столе без машины: "fake on" в консоли. Прибор считает, что связь есть, и сам подставляет
// правдоподобные значения всем отслеживаемым параметрам. Выключение — перезагрузка.
// Только в сборке oled_bench (флаг FAKE_CAR); в oled и oled_release этого кода нет.
#ifdef FAKE_CAR
bool fakeCarOn();
void fakeCarSet(bool on);
void fakeCarTick(uint32_t nowMs);
#else
inline bool fakeCarOn() { return false; }
inline void fakeCarTick(uint32_t) {}
#endif
