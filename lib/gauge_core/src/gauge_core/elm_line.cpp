#include "gauge_core/elm_line.h"
#include "gauge_core/hex.h"

namespace gc
{
const size_t ElmLineAssembler::kMaxLine;

bool ElmLineAssembler::feed(char c)
{
    switch (c)
    {
    case '>':
        buf_[len_] = '\0';
        readyLen_ = len_;
        len_ = 0;
        return true;

    case '\r':
    case '\n':
    case ' ':
        return false;

    case ':':
    {
        if (len_ == 0)
            return false;
        char idx = buf_[--len_]; // символ номера кадра
        if (!isHexChar(idx))
            return false;
        if (idx == '0' && len_ == 3 && isHexChar(buf_[0]) && isHexChar(buf_[1]) && isHexChar(buf_[2]))
            len_ = 0; // заголовок длины перед первым кадром
        return false;
    }

    default:
        if (len_ < kMaxLine - 1)
            buf_[len_++] = c;
        else
            overflows_++;
        return false;
    }
}
} // namespace gc
