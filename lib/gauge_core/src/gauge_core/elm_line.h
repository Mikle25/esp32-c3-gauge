#pragma once
#include <stddef.h>

namespace gc
{
// Сборка строк ответа ELM327/vLinker из потока символов.
//
// Правила (то же поведение, что было в ble_transport.cpp):
//  - '\r', '\n', ' ' игнорируются (ответ приходит без пробелов, несколько строк склеиваются);
//  - '>' (prompt) завершает ответ на команду;
//  - "N:" — маркер кадра многокадрового ответа: символ перед ':' удаляется, а если это
//    "0:" сразу после трёхсимвольного заголовка длины ("00B"), то и заголовок.
class ElmLineAssembler
{
public:
    static const size_t kMaxLine = 512;

    ElmLineAssembler() : len_(0), readyLen_(0), overflows_(0) { buf_[0] = '\0'; }

    void reset() { len_ = 0; }

    // Подать символ. true — пришёл prompt: ответ готов (line()/length(), length()==0 — "пустой" prompt).
    bool feed(char c);

    const char *line() const { return buf_; }
    size_t length() const { return readyLen_; }
    unsigned overflows() const { return overflows_; }

private:
    char buf_[kMaxLine];
    size_t len_;
    size_t readyLen_;
    unsigned overflows_;
};
} // namespace gc
