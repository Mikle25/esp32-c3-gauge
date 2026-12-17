#pragma once

// Режим обновления по Wi-Fi (меню UPDATE). Блокирующий: BLE выключается,
// выход из режима — только перезагрузкой, поэтому функция не возвращается.
void runUpdateMode();

// Команды "wifitest" и "cloudtest <url>": скан, подключение к каждой видимой сохранённой сети,
// проверка манифеста (или ответа по url) и перезагрузка.
void runWifiTest(const char *cloudUrl = nullptr);
