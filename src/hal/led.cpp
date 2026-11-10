#include "hal/led.h"
#include <Arduino.h>
#include "config/hardware_config.h"
#include "config/timing_config.h"

void ledOn()  { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? LOW  : HIGH); }
void ledOff() { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? HIGH : LOW ); }

void updateLedBlink()
{
  static unsigned long lastToggle = 0;
  static bool state = false;
  unsigned long now = millis();
  if (now - lastToggle >= LED_BLINK_INTERVAL)
  {
    lastToggle = now;
    state = !state;
    if (state) ledOn(); else ledOff();
  }
}
