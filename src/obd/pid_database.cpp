#include "obd/pid_database.h"
#include <string.h>
#include "config/obd_config.h"
#include "data/b48_pid_data.h"
#include "data/gauge_pids.h"

OBDParameter dbParams[B48_PID_DATA_DATA_COUNT];
const uint16_t totalParams = B48_PID_DATA_DATA_COUNT;

static DataType parseDataTypeStr(const char *s)
{
  if (!strcmp(s, "BITFIELD"))      return DT_BITFIELD;
  if (!strcmp(s, "unsigned char")) return DT_UNSIGNED_CHAR;
  if (!strcmp(s, "signed char"))   return DT_SIGNED_CHAR;
  if (!strcmp(s, "unsigned int"))  return DT_UNSIGNED_INT;
  if (!strcmp(s, "signed int"))    return DT_SIGNED_INT;
  if (!strcmp(s, "unsigned long")) return DT_UNSIGNED_LONG;
  return DT_SIGNED_LONG;
}

uint8_t getDataLength(DataType dt)
{
  switch (dt)
  {
  case DT_BITFIELD:
  case DT_UNSIGNED_CHAR:
  case DT_SIGNED_CHAR:
    return 1;
  case DT_UNSIGNED_INT:
  case DT_SIGNED_INT:
    return 2;
  case DT_UNSIGNED_LONG:
  case DT_SIGNED_LONG:
    return 4;
  }
  return 1;
}

uint8_t hexToByte(char high, char low)
{
  auto nibble = [](char c) -> uint8_t
  {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 0;
  };
  return (nibble(high) << 4) | nibble(low);
}

static bool isGaugePid(uint16_t pid)
{
  for (uint16_t g : GAUGE_PIDS)
    if (g == pid)
      return true;
  return false;
}

OBDParameter *findParamByPid(uint16_t pid)
{
  for (uint16_t i = 0; i < totalParams; i++)
    if (dbParams[i].pid == pid)
      return &dbParams[i];
  return nullptr;
}

void initObdDatabase()
{
  for (uint16_t i = 0; i < totalParams; i++)
  {
    const bmw_pid_entry &e = b48_pid_data_data[i];
    OBDParameter &p = dbParams[i];
    p.pid          = e.pid;
    p.label        = e.label;
    p.units        = e.units;
    p.dataType     = parseDataTypeStr(e.data_type);
    p.multiply     = (float)e.multiply;
    p.divide       = (float)e.divide;
    p.add          = (float)e.add;
    p.value        = PARAM_VALUE_UNSET;
    p.smoothFilter = true;
    p.decimals     = e.decimals;
    p.service      = UDS_SERVICE_READ;
    p.okCount = p.missCount = p.lastUpdateMs = 0;
    p.gauge        = isGaugePid(e.pid);
    if (e.pid == AMBIENT_PID)
      p.smoothFilter = false; // кэш атмосферы — без сглаживания
  }
}

float executeConversionFormula(int32_t raw, const OBDParameter *param)
{
  if (param->dataType == DT_BITFIELD || param->divide == 0)
    return (float)raw;
  return (((float)raw * param->multiply) / param->divide) + param->add;
}

// Значение для показа: для gauge-PID вычитается атмосферное давление (если оно уже получено)
float paramDisplayValue(const OBDParameter &param)
{
  if (!param.gauge)
    return param.value;
  const OBDParameter *amb = findParamByPid(AMBIENT_PID);
  if (!amb || !paramHasValue(*amb))
    return param.value;
  return param.value - amb->value;
}
