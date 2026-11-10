# esp32-c3-gauge

BMW B48 gauge: ESP32-C3 + OLED SSD1306, данные по BLE с адаптера vLinker (UDS/OBD).

## Структура

```
include/config/        Все настраиваемые константы (constexpr)
  hardware_config.h    пины, дисплей, LED
  timing_config.h      все тайминги и таймауты
  ble_config.h         UUID адаптера
  obd_config.h         протокольные константы OBD/UDS
src/
  main.cpp             setup/loop + конечный автомат состояний подключения
  app/                 логика приложения: кнопки/меню (input_handler), сон (power)
  ble/                 ble_transport (скан, подключение, приём строк), vlinker_adapter (init AT-команд)
  obd/                 PID-база, опрос и разбор ответов (obd_poller), DTC
  data/                данные: таблица PID B48 (генерируется из CSV), профили/страницы
  ui/                  отрисовка на OLED, меню, иконки
  hal/                 доступ к железу (LED)
```

## Как добавить
- **Профиль/страницу** — `src/data/profiles.cpp`.
- **PID** — `src/data/b48_pid_data.h` (+ gauge-признак в `pid_database.cpp`).
- **Пин/тайминг/UUID** — соответствующий файл в `include/config/`.
