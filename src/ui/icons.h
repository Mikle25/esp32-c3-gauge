#pragma once
#include <Arduino.h>

// Иконки статус-бара 8x8 пикселей
static const unsigned char icon_search[] PROGMEM = {
  0b11111111, 0b10000001, 0b01000010, 0b00100100,
  0b00100100, 0b01000010, 0b10000001, 0b11111111
};

static const unsigned char icon_check[] PROGMEM = {
  0b00000000, 0b00000001, 0b00000011, 0b00000110,
  0b01001100, 0b01101000, 0b00110000, 0b00010000
};

static const unsigned char icon_sleep[] PROGMEM = {
  0b11111100, 0b00011000, 0b00110000, 0b01111100,
  0b00000000, 0b00111000, 0b00010000, 0b00111000
};
