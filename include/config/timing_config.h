#pragma once
#include <stdint.h>

// Тайминги приложения (мс, если не указано иное).

// Светодиод и кнопки
constexpr unsigned long LED_BLINK_INTERVAL      = 250;
constexpr unsigned long DEBOUNCE_DELAY_MS       = 200;
constexpr unsigned long PROFILE_LONG_PRESS_MS   = 1000; // вход в меню, подтверждение выбора, «назад» в меню
constexpr unsigned long BUTTON_RELEASE_MS       = 30;   // сколько кнопка должна быть отпущена
constexpr unsigned long MENU_BLINK_MS           = 400;

// Дисплей
constexpr unsigned long DISPLAY_FRAME_MS        = 33;
constexpr unsigned long SCROLL_PERIOD_MS        = 30;
constexpr unsigned long OLED_REFRESH_MS         = 1000; // повторная отправка неизменного кадра

// BLE
constexpr int           SCAN_TIME_SECONDS       = 5;     // секунды
constexpr int           BLE_CONNECT_RETRIES     = 3;
constexpr unsigned long BLE_CONNECT_PAUSE_MS    = 2000;
constexpr unsigned long RESCAN_DELAY_MS         = 15000;

// OBD
constexpr unsigned long PID_POLL_INTERVAL       = 100;
constexpr unsigned long PID_RESPONSE_TIMEOUT_MS = 1000;
constexpr unsigned long TESTER_PRESENT_INTERVAL = 4000;
constexpr unsigned long SPEED_POLL_INTERVAL_MS   = 3000;
constexpr unsigned long AMBIENT_POLL_INTERVAL_MS = 10UL * 60UL * 1000UL;
constexpr unsigned long AMBIENT_POLL_TIMEOUT_MS = 1000;
constexpr unsigned long DTC_SCAN_TIMEOUT_MS     = 2000;

// Питание.
// Раньше прибор засыпал через час без нажатий кнопок — в том числе во время поездки.
// Теперь сон зависит от состояния связи и двигателя, а не от кнопок.
constexpr unsigned long ENGINE_OFF_SLEEP_MS = 15UL * 60UL * 1000UL; // связь есть, обороты ~0 столько времени и без кнопок
constexpr unsigned long NO_LINK_SLEEP_MS    = 10UL * 60UL * 1000UL; // нет связи с адаптером столько времени и без кнопок

// Процессор
constexpr uint32_t      CPU_MHZ                 = 80;    // хватает для BLE и экрана
constexpr uint32_t      CPU_UPDATE_MHZ          = 160;   // обновление: TLS и загрузка
constexpr unsigned long LOOP_IDLE_MS            = 2;     // пауза в конце loop()
constexpr unsigned long BOOT_SERIAL_WAIT_MS     = 200;   // чтобы USB-консоль успела подняться

// Обновление
constexpr unsigned long FIRMWARE_CONFIRM_MS     = 10000; // проработала столько — считаем исправной

// Монитор здоровья
constexpr unsigned long HEALTH_TICK_MS          = 250;
constexpr unsigned long ALERT_SPLASH_WARN_MS    = 3000;  // сколько показывать баннер новой тревоги
constexpr unsigned long ALERT_SPLASH_CRIT_MS    = 6000;

// Адаптер vLinker
constexpr unsigned long INIT_CMD_TIMEOUT_MS     = 1500;  // ожидание ответа на одну команду инициализации
constexpr unsigned long CONNECT_SETTLE_MS       = 200;   // пауза после подключения перед init
constexpr uint8_t       MAX_LINK_TIMEOUTS       = 10;    // подряд таймаутов ответа → считаем связь потерянной

constexpr uint32_t SPEED_FRESH_MS    = 5000; // скорость старше этого считается неизвестной
constexpr uint32_t RECORD_MESSAGE_MS = 1500; // сколько показывать отказ начать запись

// Открытая страница запоминается, если не менялась это время
constexpr uint32_t POSITION_SAVE_MS = 10000;
