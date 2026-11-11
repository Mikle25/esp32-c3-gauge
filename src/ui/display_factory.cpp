#include "ui/display.h"
#include "config/display_config.h"

#if defined(DISPLAY_TFT)
#include "ui/tft/tft_display.h"
static TftDisplay activeDisplay;
#else
#include "ui/oled/oled_display.h"
static OledDisplay activeDisplay;
#endif

IDisplay &getDisplay() { return activeDisplay; }
