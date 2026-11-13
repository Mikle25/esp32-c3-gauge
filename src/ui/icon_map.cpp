#include "ui/icon_map.h"

IconType iconForPid(uint16_t pid)
{
    switch (pid)
    {
    case 0x4205: case 0x4AB0: case 0x4A2D:                             return ICON_TURBO;
    case 0x5822: case 0x586F: case 0x5862:
    case 0x442C: case 0x5811: case 0x5866:                             return ICON_OIL;
    case 0x4300:                                                       return ICON_COOLANT;
    case 0x4650:                                                       return ICON_GEARBOX;
    case 0x580F:                                                       return ICON_INTAKE;
    case 0x583B:                                                       return ICON_FUEL;
    case 0x58EF: case 0x5837:                                          return ICON_RAIL;
    case 0x5853: case 0x583C: case 0x5854: case 0x586A:                return ICON_BATTERY;
    // 0x4AB1 (скорость) и 0x4807 (обороты) — без иконки намеренно
    case 0x480B:                                                       return ICON_THROTTLE;
    case 0x4702: case 0x5849:                                          return ICON_LAMBDA;
    case 0x5807: case 0x4A9D:                                          return ICON_TRIM;
    case 0x5818:                                                       return ICON_MAF;
    default:                                                           return ICON_NONE;
    }
}
