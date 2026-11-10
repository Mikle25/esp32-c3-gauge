#include "hal/log.h"
#include <Arduino.h>
#include <stdarg.h>

void logPrint(char level, const char *tag, const char *fmt, ...)
{
  char msg[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);

  unsigned long ms = millis();
  Serial.printf("[%6lu.%03lu] %c %-5s| %s\n", ms / 1000, ms % 1000, level, tag, msg);
}
