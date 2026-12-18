#pragma once

// Заводские настройки: действуют, пока на приборе нет своего /settings.json (или он битый).
// Формат тот же, что у файла:
//   pids       — PID страницы в порядке опроса (1..4)
//   show       — необязательно: порядок на экране (те же PID)
//   hideLabels — необязательно: у каких PID не показывать подпись
//   log        — что и как часто писать по RECORD (не больше 8 PID); без него действует то же значение по умолчанию
static const char FACTORY_SETTINGS[] = R"json({
"schemaVersion":1,"revision":0,"log":{"pids":["4807","4AB1","4300","5822","4650","586A","4A9D","5807"],"intervalMs":1500},"profiles":[
{"name":"DAILY","pages":[
 {"label":"RPM / SPEED / TEMP","pids":["4807","4300","5822","4AB1"],"show":["4807","4AB1","4300","5822"],"hideLabels":["4AB1"]},
 {"label":"TEMPS COOL OIL 8HP IAT","pids":["4300","5822","4650","580F"]},
 {"label":"BOOST ACT PEDL","pids":["4205","480B"]},
 {"label":"LEVEL FUEL ","pids":["583B"]}]},
{"name":"DIAGNOSTIC","pages":[
 {"label":"BOOST TGT/ACT PEDL","pids":["4AB0","4205","480B"]},
 {"label":"LIFE CAT - LAMBDA BEF/AFT","pids":["4702","5849"]},
 {"label":"FUEL TRIM","pids":["5807","4A9D"]},
 {"label":"MAF/MAP","pids":["5818","4A2D"]},
 {"label":"RAIL PRESS","pids":["58EF","5837"]},
 {"label":"OIL PRESS ACT/TGT","pids":["586F","5862"]},
 {"label":"OIL LEVEL","pids":["442C","5811","5866"]},
 {"label":"BATTERY STA","pids":["5853","583C","5854","586A"]}]}
]})json";
