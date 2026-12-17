# Обновление по воздуху (ветка feat/ota-update)

## Решения
- Только OLED, TFT удалён (есть в git). Репозиторий публичный.
- BLE: NimBLE-Arduino. Разделы: две OTA-копии, журнал поездок уменьшен.
- Манифест: releases/latest/download/manifest.txt (по версии на строку, новые сверху).
- Wi-Fi (iPhone и дом) хранится в NVS, вводится из Serial-консоли.
- Кнопки: страницы GPIO7 активный HIGH (сенсор, потом микрик на 3V3); меню GPIO4 микрик на GND.

## Готово, когда
1. `pio test -e native` — все тесты проходят (включая test_manifest).
2. `pio run -e oled_release` — SUCCESS, прошивка помещается в OTA-раздел.
3. `grep -ri "tft\|lvgl" src include lib platformio.ini` — пусто.
4. .github/workflows/release.yml собирает релиз по тегу vX.Y.Z.
5. Проверка на железе (пользователь): связь с vLinker, кнопки, UPDATE с телефона.
