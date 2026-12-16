#include "app/power.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include "esp_sleep.h"
#include "config/hardware_config.h"
#include "ble/ble_transport.h"
#include "hal/led.h"
#include "trip/trip_log.h"
#include "ui/display.h"

void goToSleep()
{
  tripEnd("sleep");
  bleShutdown(); // тихо отключить BLE перед сном
  showDisplayMessage("SLEEP MODE...");
  ledOff();
  delay(2000);

  gpio_wakeup_enable((gpio_num_t)TOUCH_BUTTON_PIN, GPIO_INTR_HIGH_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_light_sleep_start();
  esp_restart();
}
