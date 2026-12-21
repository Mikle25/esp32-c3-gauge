#pragma once
#include <stdint.h>

// Словарь ошибок во флеше (/dtc.txt), его скачивает SYNC из админки.
constexpr const char *DTC_FILE = "/dtc.txt";

// Описание кода или "" (нет словаря или кода в нём). Последний ответ запоминается.
const char *dtcText(uint32_t code);
