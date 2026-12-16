#pragma once

// Мини-консоль в Serial (115200): диагностика и выгрузка журнала поездок.
//   help | status | stats | health | trips | dump <id> | sum <id> | rmtrips
void serialCliInit();
void serialCliPoll(); // вызывать каждую итерацию loop(); не блокирует
