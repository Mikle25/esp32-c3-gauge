#pragma once
#include <stddef.h>
#include <stdint.h>

namespace gc
{
inline bool isHexChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}

inline uint8_t hexNibble(char c)
{
    if (c >= '0' && c <= '9') return (uint8_t)(c - '0');
    if (c >= 'A' && c <= 'F') return (uint8_t)(c - 'A' + 10);
    if (c >= 'a' && c <= 'f') return (uint8_t)(c - 'a' + 10);
    return 0;
}

inline uint8_t hexByte(char hi, char lo) { return (uint8_t)((hexNibble(hi) << 4) | hexNibble(lo)); }

// true, если первые n символов s — hex-цифры (и строка не короче n)
inline bool hexValid(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (s[i] == '\0' || !isHexChar(s[i]))
            return false;
    return true;
}

// n hex-символов (n <= 8) -> число; вызывать после hexValid
inline uint32_t hexValue(const char *s, size_t n)
{
    uint32_t v = 0;
    for (size_t i = 0; i < n; i++)
        v = (v << 4) | hexNibble(s[i]);
    return v;
}
} // namespace gc
