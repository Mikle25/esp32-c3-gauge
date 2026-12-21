# Карта проекта Gauge BMW

Прибор на ESP32-C3 с экраном SSD1306 128x64. Читает данные BMW B48 по Bluetooth с адаптера vLinker,
показывает их, следит за тревогами, пишет поездки и обновляет прошивку по Wi-Fi с GitHub.

Оглавление: [хочу изменить](#хочу-изменить) · [связи](#как-связаны-части) · [узлы](#основные-узлы) ·
[настройки](#настройки) · [железо](#железо-и-память) · [консоль](#serial-консоль) · [сборка и релиз](#сборка-тесты-релиз)

## Хочу изменить

| Что | Где |
|---|---|
| Страницы и профили на экране | заводские: [src/data/factory_settings.h](src/data/factory_settings.h); на приборе их заменяет файл `/settings.json` |
| Добавить PID или поправить формулу | [data/pids.csv](data/pids.csv), затем `python3 tools/gen_pids.py` (файл `src/data/b48_pid_data.h` руками не править) |
| Показывать избыточное давление вместо абсолютного | [src/data/gauge_pids.h](src/data/gauge_pids.h) |
| Пороги тревог | [src/health/health_rules.cpp](src/health/health_rules.cpp) |
| Что пишется в журнал и как часто | вкладка «Журнал» в админке (заводское: `log` в [factory_settings.h](src/data/factory_settings.h)); пределы и сброс на флеш: [trip_config.h](include/config/trip_config.h) |
| Пункты меню | [src/ui/menu_state.cpp](src/ui/menu_state.cpp) (названия), [src/app/input_handler.cpp](src/app/input_handler.cpp) (действия) |
| Как выглядит экран | [src/ui/oled/oled_display.cpp](src/ui/oled/oled_display.cpp) |
| Иконка параметра | [src/ui/icon_map.cpp](src/ui/icon_map.cpp); рисунки: [tools/gen_oled_icons.py](tools/gen_oled_icons.py) |
| Пины кнопок, экрана, светодиода | [include/config/hardware_config.h](include/config/hardware_config.h) |
| Задержки, долгое нажатие, уход в сон | [include/config/timing_config.h](include/config/timing_config.h) |
| Поиск адаптера по имени | [include/config/ble_config.h](include/config/ble_config.h) |
| Репозиторий с релизами, лимиты обновления | [include/config/update_config.h](include/config/update_config.h) |
| Свои сети Wi-Fi | `include/config/wifi_secrets.h` (локальный, не в git) или команды `wifi1` / `wifi2` |

## Как связаны части

```
                  main.cpp  (запуск, главный цикл, состояния связи)
   кнопки                                              экран
app/input_handler ──> ui/menu_state <── ui/oled/oled_display
       │                                      ▲
       │ UPDATE                               │ значения, тревоги
       ▼                                      │
update/update_mode ──> Wi-Fi ──> GitHub       │
                                              │
vLinker ⇄ ble/ble_transport ──> obd/obd_poller ──> obd/pid_database
          ble/vlinker_adapter          │                  │
                                       ▼                  ▼
                                 obd/dtc (ошибки)   health/ (тревоги), trip/ (журнал)
```

**Путь одного значения:** `obd_poller` отправляет запрос → `ble_transport` принимает ответ →
`obd_poller` разбирает его по формуле из таблицы PID → значение лежит в `pid_database` →
его читают экран, тревоги и журнал.

**Состояния связи** (`main.cpp`): `SCANNING` → `CONNECTING` → `INIT` → `ACTIVE`;
при неудаче `WAIT_RESCAN` и снова поиск.

## Основные узлы

### Запуск и приложение — `src/`, `src/app/`
| Файл | Что делает |
|---|---|
| [main.cpp](src/main.cpp) | `setup()` / `loop()`, состояния связи, сон, подтверждение новой прошивки |
| [app/input_handler.cpp](src/app/input_handler.cpp) | кнопки, антидребезг, переходы по меню |
| [app/power.cpp](src/app/power.cpp) | уход в сон и пробуждение кнопкой страниц |
| [app/serial_cli.cpp](src/app/serial_cli.cpp) | команды в консоли |
| [app/device_state.h](src/app/device_state.h) | список состояний связи |

### Связь с адаптером — `src/ble/`
| Файл | Что делает |
|---|---|
| [ble_transport.cpp](src/ble/ble_transport.cpp) | поиск, подключение, отправка и приём строк (NimBLE) |
| [vlinker_adapter.cpp](src/ble/vlinker_adapter.cpp) | настройка адаптера AT-командами под блок двигателя |

### Данные машины — `src/obd/`, `src/data/`
| Файл | Что делает |
|---|---|
| [obd/obd_poller.cpp](src/obd/obd_poller.cpp) | очередь запросов, разбор ответов, контроль связи |
| [obd/pid_database.cpp](src/obd/pid_database.cpp) | таблица PID и текущие значения (до 64 одновременно) |
| [obd/obd_types.h](src/obd/obd_types.h) | что хранится по каждому PID |
| [obd/dtc.cpp](src/obd/dtc.cpp) | чтение ошибок двигателя |
| [obd/engine_state.cpp](src/obd/engine_state.cpp) | заведён двигатель или заглушен (по оборотам) |
| [data/](src/data/) | таблица PID, заводские настройки; `profiles.cpp` читает `/settings.json` и помнит последний профиль и страницу каждого |

### Тревоги и журнал — `src/health/`, `src/trip/`
| Файл | Что делает |
|---|---|
| [health/health_rules.cpp](src/health/health_rules.cpp) | таблица правил и порогов |
| [health/health_monitor.cpp](src/health/health_monitor.cpp) | проверка правил, баннер тревоги, экран HEALTH |
| [trip/trip_log.cpp](src/trip/trip_log.cpp) | поездки в памяти прибора: CSV и сводка JSON |

### Экран — `src/ui/`
| Файл | Что делает |
|---|---|
| [oled/oled_display.cpp](src/ui/oled/oled_display.cpp) | всё рисование; кадр уходит на экран, только если изменился |
| [display.h](src/ui/display.h) | функции, которые приложение вызывает у экрана |
| [ui_common.cpp](src/ui/ui_common.cpp) | форматирование значений, тревог, строк HEALTH |
| [menu_state.cpp](src/ui/menu_state.cpp) | где сейчас курсор и в каком меню |
| [icon_map.cpp](src/ui/icon_map.cpp) | какой PID какой иконкой |

### Обновление по воздуху — `src/update/`
| Файл | Что делает |
|---|---|
| [update_mode.cpp](src/update/update_mode.cpp) | выбор сети → список версий → загрузка → перезагрузка |
| [wifi_store.cpp](src/update/wifi_store.cpp) | две сохранённые сети |
| [github_certs.h](src/update/github_certs.h) | сертификаты для проверки GitHub |
| [release.yml](.github/workflows/release.yml) | сборка и публикация релиза на GitHub |

### Логика без железа — [lib/gauge_core/](lib/gauge_core/src/gauge_core/)
Тестируется на компьютере, папка тестов: [test/](test/).

| Файл | Что делает |
|---|---|
| `elm_line` | собирает строки из байтов адаптера |
| `uds` | разбирает ответы двигателя |
| `poll_scheduler` | решает, какой PID спросить следующим |
| `health_engine` | пороги, задержки и гистерезис тревог |
| `trip_stats` | минимум, максимум, среднее за поездку |
| `manifest` | читает список версий |
| `settings` | разбирает и проверяет файл настроек |
| `smoothing`, `hex`, `data_type` | сглаживание и мелкие преобразования |

## Админка — `admin/` (вход по паролю, редактор профилей и параметров, публикация; прибор забирает настройки пунктом SYNC)

`web/` — интерфейс на Next.js, `api/` — сервер на Python (проверка настроек в `settings_model.py`: пределы те же, что в `lib/gauge_core/.../settings.h`, менять вместе). Имитатор устройства: `tools/device_emulator.py`. Запуск и Vercel: [admin/README.md](admin/README.md), план: [plan.md](.claude/work/web-admin/plan.md).
Проверка связи с платы: консольная команда `cloudtest https://адрес`, сертификаты в `src/update/cloud_certs.h`.

## Настройки

Всё в [include/config/](include/config/). После изменения нужна прошивка.

### Кнопки и экран
| Константа | Сейчас | Файл |
|---|---|---|
| `PROFILE_LONG_PRESS_MS` (вход в меню, выбор, «назад») | 1 с | timing |
| `DEBOUNCE_DELAY_MS` | 200 мс | timing |
| `BUTTON_RELEASE_MS` | 30 мс | timing |
| `DISPLAY_FRAME_MS` (частота кадров) | 33 мс | timing |
| `OLED_REFRESH_MS` (повтор неизменного кадра) | 1 с | timing |

### Процессор (`timing_config.h`)
| Константа | Сейчас |
|---|---|
| `CPU_MHZ` / `CPU_UPDATE_MHZ` | 80 / 160 МГц |
| `LOOP_IDLE_MS` (пауза в основном цикле) | 2 мс |
| `BOOT_SERIAL_WAIT_MS` (пауза при старте) | 200 мс |
| `POSITION_SAVE_MS` (когда запомнить открытую страницу) | 10 с |

### Связь и опрос
| Константа | Сейчас | Файл |
|---|---|---|
| `SCAN_TIME_SECONDS` | 5 с | timing |
| `RESCAN_DELAY_MS` | 15 с | timing |
| `PID_POLL_INTERVAL` | 100 мс | timing |
| `PID_RESPONSE_TIMEOUT_MS` | 1 с | timing |
| `SMOOTH_TAU_MS` (сглаживание значений) | 800 мс | obd |
| `ENGINE_RUNNING_RPM` / `ENGINE_OFF_RPM` | 300 / 100 | obd |

### Сон
| Константа | Сейчас |
|---|---|
| `ENGINE_OFF_SLEEP_MS` (двигатель заглушен) | 15 мин |
| `NO_LINK_SLEEP_MS` (нет адаптера) | 10 мин |

### Журнал записи (`trip_config.h`)
| Константа | Сейчас |
|---|---|
| `TRIP_FLUSH_MS` (запись во флеш и проверка места) | 1 мин |
| `TRIP_END_AFTER_MS` (двигатель заглушен или нет связи — запись кончается) | 2 мин |
| `TRIP_MIN_FREE_BYTES` (меньше свободно — запись останавливается) | 32 КБ |

Параметры и интервал строки — в админке. Места хватает примерно на час записи; освободить: консольная команда `rmtrips`.

### Обновление (`update_config.h`)
| Константа | Сейчас |
|---|---|
| `UPDATE_MAX_VERSIONS` / `UPDATE_MAX_NETWORKS` | 8 / 8 |
| `UPDATE_WIFI_WAIT_MS` | 20 с |
| `UPDATE_IDLE_MS` (выход без нажатий) | 2 мин |

### Логи
`LOG_LEVEL` в [log_config.h](include/config/log_config.h): 4 (подробно). Окружение `oled_release` ставит 2 (только проблемы).

## Железо и память

### Пины
| Что | Пин | Подключение |
|---|---|---|
| Кнопка страниц (сенсор, потом микрик) | GPIO7 | к **3V3** |
| Кнопка меню | GPIO4 | к **GND** |
| Экран SDA / SCL | GPIO5 / GPIO6 | I2C, адрес `0x3C` |
| Светодиод | GPIO8 | горит при LOW |

### Кнопки
| Кнопка | Коротко | Долго |
|---|---|---|
| К2 — страницы | вперёд / в меню вниз | в меню (и в SYNC/UPDATE) — назад |
| К1 — меню | назад / в меню вверх | открыть меню / выбрать пункт |

SYNC и UPDATE не запускаются, пока машина едет (скорость ≥ 1 км/ч): на экране «STOP FIRST».

Меню: `PROFILES`, `ERRORS`, `HEALTH`, `RECORD`, `SEND LOGS`, `SYNC`, `UPDATE`, `EXIT`.

`ERRORS`: коды ошибок (6 знаков) и описание выбранного внизу экрана. Описания берутся из словаря, который скачивает SYNC (как его получить и загрузить — admin/README.md, «Параметры и ошибки вашего мотора»).

`SEND LOGS`: отправить законченные записи на сервер (нужен Wi-Fi и ключ устройства); файл удаляется только после ответа «принято». Сервер кладёт строки в Google Sheets отдельным листом (настройка — admin/README.md). Консольная команда `sendlogs` — то же без кнопок.

`RECORD`: начать/остановить запись журнала (нужна связь с машиной). Что писать и как часто — вкладка «Журнал» в админке; идёт запись — мигает точка на экране, в меню видно время. Запись останавливается сама при заглушенном двигателе или потере связи на 2 минуты и когда кончается место.

`SYNC`: выбор Wi-Fi → настройки из админки → проверка → `/settings.json` → перезагрузка. Нужен ключ устройства (команда `devkey`). Адрес админки: `ADMIN_URL` в `update_config.h`.

### Память 4 МБ ([partitions.csv](partitions.csv))
| Раздел | Размер | Зачем |
|---|---|---|
| `nvs` | 20 КБ | сети Wi-Fi и мелкие настройки |
| `otadata` | 8 КБ | какая прошивка активна |
| `app0`, `app1` | по 1,75 МБ | две прошивки: текущая и новая |
| `spiffs` | 448 КБ | журнал поездок и файл настроек |

Разметку можно менять только прошивкой по USB.

## Serial-консоль
Скорость 115200: `~/.platformio/penv/bin/pio device monitor`

| Команда | Что показывает или делает |
|---|---|
| `help` | список команд |
| `status` | связь, двигатель, память |
| `stats` | счётчики опроса |
| `health` | состояние всех правил |
| `trips`, `dump <id>`, `sum <id>` | поездки |
| `rmtrips` | удалить записи журнала |
| `wifi`, `wifi1 имя\|пароль`, `wifi2 …` | сохранённые сети |
| `wifitest` | проверить Wi-Fi и GitHub без кнопок |
| `devkey <ключ>` | сохранить ключ устройства для SYNC (без ключа: задан ли) |
| `sync` | то же, что меню SYNC, без кнопок |

## Сборка, тесты, релиз

Окружения в [platformio.ini](platformio.ini): `oled` (подробные логи), `oled_release` (для машины), `native` (тесты).

```bash
~/.platformio/penv/bin/pio run -e oled -t upload
```
```bash
~/.platformio/penv/bin/pio test -e native
```

Новая версия: коммит, затем метка. Номер версии берётся из метки, в коде его менять не нужно.
```bash
git tag v1.3.0
```
```bash
git push origin v1.3.0
```

Подробности о поведении прибора: [README.md](README.md).
