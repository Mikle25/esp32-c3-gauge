#include "obd/dtc_text.h"
#include <LittleFS.h>
#include "gauge_core/dtc_line.h"

const char *dtcText(uint32_t code)
{
  static uint32_t cachedCode = 0xFFFFFFFF;
  static char text[64];
  if (code == cachedCode)
    return text;
  cachedCode = code;
  text[0] = '\0';

  if (!LittleFS.exists(DTC_FILE))
    return text;
  File file = LittleFS.open(DTC_FILE, FILE_READ);
  char line[80];
  while (file && file.available())
  {
    const size_t n = file.readBytesUntil('\n', line, sizeof(line) - 1);
    line[n] = '\0';
    if (gc::matchDtcLine(line, code, text, sizeof(text)) != 0)
      break;
  }
  file.close();
  return text;
}
