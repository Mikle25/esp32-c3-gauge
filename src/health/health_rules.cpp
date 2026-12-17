#include "health/health_monitor.h"
#include "config/obd_config.h"

// ============================================================
//  Правила здоровья. СТАРТОВЫЕ пороги: проверьте и подстройте под свою машину.
//
//  Поля по порядку:
//   id, title (на дисплее, до ~12 симв.), hint (что проверить),
//   kind (ABOVE / BELOW / ABS_DEV / ABS_DIFF), pid, pidB, center,
//   warn, crit, hyst (запас возврата), holdMs (держать условие до включения),
//   clearMs (держать норму до выключения), pollMs (период опроса), maxAgeMs (устаревание),
//   gatePid, gateMin (правило работает, только если gatePid >= gateMin; 0 — без условия), enabled
//
//  BELOW: warn > crit (например 12.0 и 11.4 В). Значения — в единицах, которые показывает прибор
//  (для gauge-PID — избыточное давление).
//
//  Правила с enabled=false — заготовки: включайте после того, как убедитесь по команде `health`
//  в Serial-консоли, что единицы и значения PID соответствуют ожиданиям.
// ============================================================
using namespace gc;

const HealthRule HEALTH_RULES[] = {
    {"coolant_hot", "COOLANT HOT", "Check coolant level and fans",
     RULE_ABOVE, 0x4300, 0, 0, 110, 118, 3, 5000, 5000, 2000, 8000, 0, 0, true},

    {"oil_hot", "OIL HOT", "Ease off, let the engine cool",
     RULE_ABOVE, 0x5822, 0, 0, 135, 150, 4, 10000, 8000, 2000, 8000, 0, 0, true},

    {"trans_hot", "TRANS HOT", "Ease off, let gearbox cool",
     RULE_ABOVE, 0x4650, 0, 0, 115, 125, 4, 10000, 8000, 5000, 15000, 0, 0, true},

    {"batt_low", "BATT LOW", "Check alternator and battery",
     RULE_BELOW, 0x586A, 0, 0, 12.0f, 11.4f, 0.2f, 30000, 10000, 5000, 15000, RPM_PID, 800, true},

    {"batt_high", "BATT HIGH", "Charging voltage too high",
     RULE_ABOVE, 0x586A, 0, 0, 15.0f, 15.6f, 0.2f, 10000, 10000, 5000, 15000, RPM_PID, 800, true},

    {"trim_a", "FUEL TRIM A", "Mixture correction far from 1.0",
     RULE_ABS_DEV, 0x4A9D, 0, 1.0f, 0.12f, 0.25f, 0.03f, 30000, 20000, 5000, 15000, RPM_PID, 500, true},

    {"trim_b", "FUEL TRIM B", "Lambda adaptation far from 1.0",
     RULE_ABS_DEV, 0x5807, 0, 1.0f, 0.12f, 0.25f, 0.03f, 30000, 20000, 5000, 15000, RPM_PID, 500, true},

    // --- заготовки (выключены) ---
    // Давление наддува: факт против задания. Масштабы 0x4205 и 0x4AB0 в таблице PID различаются
    // (0.02 и 0.01) — сначала сверьте значения на странице BOOST.
    {"boost_dev", "BOOST DEV", "Boost differs from target",
     RULE_ABS_DIFF, 0x4205, 0x4AB0, 0, 0.35f, 0.60f, 0.10f, 3000, 2000, 1000, 3000, 0x4AB0, 0.5f, false},

    // Давление масла: факт против задания (проверьте единицы 0x586F и 0x5862)
    {"oilp_dev", "OIL PRESS DEV", "Oil pressure off target",
     RULE_ABS_DIFF, 0x586F, 0x5862, 0, 1.0f, 2.0f, 0.2f, 5000, 3000, 1000, 5000, RPM_PID, 1500, false},

    // Низкое давление масла (пороги условные — подберите по своим логам)
    {"oilp_low", "OIL PRESS LOW", "Stop and check oil level",
     RULE_BELOW, 0x586F, 0, 0, 0.8f, 0.4f, 0.1f, 3000, 3000, 1000, 5000, RPM_PID, 1200, false},
};
const size_t HEALTH_RULE_COUNT = sizeof(HEALTH_RULES) / sizeof(HEALTH_RULES[0]);
