#pragma once
#include "config/log_config.h"

// Формат строки: [  12.345] I TAG  | сообщение
void logPrint(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

#define LOGE(tag, ...) logPrint('E', tag, __VA_ARGS__)
#if LOG_LEVEL >= 2
#define LOGW(tag, ...) logPrint('W', tag, __VA_ARGS__)
#else
#define LOGW(tag, ...) ((void)0)
#endif
#if LOG_LEVEL >= 3
#define LOGI(tag, ...) logPrint('I', tag, __VA_ARGS__)
#else
#define LOGI(tag, ...) ((void)0)
#endif
#if LOG_LEVEL >= 4
#define LOGD(tag, ...) logPrint('D', tag, __VA_ARGS__)
#else
#define LOGD(tag, ...) ((void)0)
#endif
#if LOG_LEVEL >= 5
#define LOGT(tag, ...) logPrint('T', tag, __VA_ARGS__)
#else
#define LOGT(tag, ...) ((void)0)
#endif
