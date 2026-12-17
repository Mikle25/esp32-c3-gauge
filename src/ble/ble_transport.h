#pragma once
#include <Arduino.h>
#include <NimBLEDevice.h>

// BLE-транспорт для адаптера vLinker: сканирование, подключение, обмен строками.
//
// Потоки: BLE-колбэки только кладут байты в кольцевой буфер. Сборка строк и вызов
// обработчика выполняются в blePoll(), т.е. в потоке loop() — гонок за данные нет.

typedef void (*BleLineHandler)(const char *line);

void bleSetLineHandler(BleLineHandler handler);
void blePoll(); // вызывать каждую итерацию loop()

void initBLEScanner();
void restartScan();
bool isScanComplete();
bool startBLEConnect();
bool processConnectAttempts(); // true пока попытки продолжаются
bool getConnectResult();
void bleDisconnect();
void bleShutdown(); // остановить скан и связь (перед сном)
void bleRelease();  // выключить BLE совсем и отдать память (назад только перезагрузкой)

extern volatile bool doConnect;
extern volatile bool connected;

// Отправка команды (добавляет '\r'), сбрасывает флаг готовности и лог ответа
bool bleSendLine(const char *cmd);
bool bleResponseReady();            // получен prompt '>' после последней команды
const char *bleResponseLog();       // все строки, полученные после последней команды (через '\n')
