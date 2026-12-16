# esp32-c3-gauge

BMW B48 gauge: ESP32-C3 + OLED SSD1306, данные по BLE с адаптера vLinker (UDS/OBD).

## Структура

```
include/config/        Все настраиваемые константы (constexpr)
  hardware_config.h    пины, дисплей, LED
  timing_config.h      все тайминги и таймауты
  ble_config.h         UUID адаптера
  obd_config.h         протокольные константы OBD/UDS, определение «двигатель заглушен/работает»
  trip_config.h        что и как часто писать в журнал поездки, лимиты флеша
lib/gauge_core/        чистая логика без Arduino (namespace gc), покрыта тестами на ПК:
                       разбор строк ELM/UDS, планировщик опроса, движок правил здоровья, сводка поездки
test/                  Unity-тесты gauge_core (pio test -e native)
tools/run_native_tests.sh  то же без PlatformIO: g++ + Unity (UNITY_DIR=путь/к/Unity)
src/
  main.cpp             setup/loop + конечный автомат состояний подключения
  app/                 логика приложения: кнопки/меню (input_handler), сон (power), Serial-консоль (serial_cli)
  health/              монитор здоровья: health_rules.cpp (таблица правил и порогов), health_monitor
  trip/                журнал поездок в LittleFS (CSV + JSON-сводка)
  ble/                 ble_transport (скан, подключение, приём строк), vlinker_adapter (init AT-команд)
  obd/                 PID-база, опрос и разбор ответов (obd_poller), DTC, состояние двигателя (engine_state)
  data/                данные: таблица PID B48 (генерируется из CSV), профили/страницы
  ui/                  дисплей: интерфейс IDisplay (display.h), общие меню/форматирование
    oled/              драйвер SSD1306 128x64 (I2C)
    tft/               драйвер круглого GC9A01 240x240 (SPI) на LVGL; дизайн — tft_screens.cpp
  hal/                 доступ к железу (LED)
```

## Как добавить
- **Профиль/страницу** — `src/data/profiles.cpp`.
- **PID** — `src/data/b48_pid_data.h` (+ gauge-признак в `pid_database.cpp`).
- **Пин/тайминг/UUID** — соответствующий файл в `include/config/`.

## Сборка под дисплей
```
pio run -e oled -t upload   # SSD1306 128x64 I2C
pio run -e tft  -t upload   # круглый GC9A01 240x240 SPI + LVGL
```
Пины TFT — `include/config/hardware_config.h`, конфиг LVGL — `include/lv_conf.h`.
Новый тип дисплея: реализовать `IDisplay`, добавить ветку в `ui/display_factory.cpp` и окружение в `platformio.ini`.

## Монитор здоровья
Правила — `src/health/health_rules.cpp` (ABOVE / BELOW / ABS_DEV / ABS_DIFF, время удержания, гистерезис,
условие «только при оборотах ≥ N»). Работают при любой открытой странице: нужные PID опрашиваются в фоне
(список наблюдения), страница при этом не замедляется. Новая тревога показывается баннером (WARN 3 с, CRIT 6 с),
затем значком «!»; полный список — меню HEALTH (удержание кнопки профиля → HEALTH).

**Пороги стартовые** — проверьте на своей машине. Правила `boost_dev`, `oilp_dev`, `oilp_low` выключены
(`enabled=false`): включайте после сверки единиц и значений PID командой `health` в консоли.
Это подсказка, а не замена штатных предупреждений автомобиля.

## Журнал поездок
Поездка начинается, когда есть связь и двигатель работает (RPM ≥ 300), и заканчивается через 2 мин после
остановки двигателя или потери связи. Файлы в LittleFS: `/trips/tNNNN.csv` (строка раз в 10 с) и `tNNNN.json`
(сводка: min/max/mean по PID, тревоги). Поездки короче 60 с удаляются; старые удаляются при превышении 600 КБ
или нехватке места.

## Serial-консоль (115200)
`help`, `status`, `stats`, `health`, `trips`, `dump <id>`, `sum <id>`, `rmtrips`.

## Сон
Прибор засыпает, если двигатель заглушен 15 мин и кнопки не нажимались, либо если адаптера нет 10 мин.
Раньше засыпал через час без нажатий кнопок — в том числе в поездке.

## Тесты и релизная сборка
```
pio test -e native          # логика на ПК
pio run -e oled_release     # логи только WARN/ERROR
```
