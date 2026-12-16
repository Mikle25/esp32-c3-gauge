#pragma once
#include <stdint.h>

namespace gc
{
// Тип данных PID в ответе ЭБУ (порядок значений совпадает с прежним obd_types.h)
enum DataType : uint8_t
{
    DT_BITFIELD,
    DT_UNSIGNED_CHAR,
    DT_SIGNED_CHAR,
    DT_UNSIGNED_INT,
    DT_SIGNED_INT,
    DT_UNSIGNED_LONG,
    DT_SIGNED_LONG
};

inline uint8_t dataLength(DataType dt)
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

inline bool dataIsSigned(DataType dt)
{
    return dt == DT_SIGNED_CHAR || dt == DT_SIGNED_INT || dt == DT_SIGNED_LONG;
}
} // namespace gc
