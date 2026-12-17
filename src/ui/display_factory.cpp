#include "ui/display.h"
#include "ui/oled/oled_display.h"

static OledDisplay activeDisplay;

IDisplay &getDisplay() { return activeDisplay; }
