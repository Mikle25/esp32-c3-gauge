#pragma once
#include <stdint.h>

// PID, которые ЭБУ отдаёт как абсолютное давление, а показать нужно избыточное
// (значение минус атмосферное давление из 0x4201).
// Чтобы добавить новый такой PID — достаточно дописать его сюда.
constexpr uint16_t GAUGE_PIDS[] = {
    0x4205, // Boost pressure
    0x4AB0, // Boost pressure setpoint
    // 0x4A2D, // MAP
};
