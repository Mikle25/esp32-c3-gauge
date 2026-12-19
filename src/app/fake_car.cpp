#ifdef FAKE_CAR
#include "app/fake_car.h"
#include <Arduino.h>
#include <math.h>
#include "app/device_state.h"
#include "config/obd_config.h"
#include "hal/log.h"
#include "obd/pid_database.h"

static bool enabled = false;
static uint32_t lastTickMs = 0;
static constexpr uint32_t FAKE_TICK_MS = 100;

bool fakeCarOn() { return enabled; }

void fakeCarSet(bool on)
{
  if (!on)
  {
    Serial.println("fake car off, rebooting");
    delay(300);
    ESP.restart();
  }
  enabled = true;
  deviceState = STATE_ACTIVE;
  Serial.println("fake car on");
}

// Значения в разумных пределах, чтобы не срабатывали тревоги: середина диапазона и медленная волна
static float fakeValue(uint16_t pid, float seconds)
{
  const float wave = sinf(seconds / 8.0f + pid);
  switch (pid)
  {
  case RPM_PID:   return 1800 + 900 * wave;
  case SPEED_PID: return 50 + 30 * wave;
  case 0x4300:    return 90 + 3 * wave;   // охлаждающая жидкость
  case 0x5822:    return 95 + 4 * wave;   // масло
  case 0x4650:    return 80 + 5 * wave;   // трансмиссия
  case 0x586A:    return 13.8f + 0.2f * wave; // напряжение
  default:        return 50 + 10 * wave;
  }
}

void fakeCarTick(uint32_t nowMs)
{
  deviceState = STATE_ACTIVE;
  if (nowMs - lastTickMs < FAKE_TICK_MS)
    return;
  lastTickMs = nowMs;
  for (uint8_t i = 0; i < trackedParamCount(); i++)
  {
    OBDParameter *p = trackedParamAt(i);
    paramApplyValue(*p, fakeValue(p->pid, nowMs / 1000.0f), nowMs);
  }
}
#endif
