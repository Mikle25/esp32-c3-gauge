#include "obd_parameters.h"
#include "b48_pid_data.h"

OBDParameter dbParams[B48_PID_DATA_DATA_COUNT];
const uint16_t totalParams = B48_PID_DATA_DATA_COUNT;

DataType parseDataTypeStr(const char* typeStr) {
    String s = String(typeStr);
    if (s == "BITFIELD") return DT_BITFIELD;
    if (s == "unsigned char") return DT_UNSIGNED_CHAR;
    if (s == "signed char") return DT_SIGNED_CHAR;
    if (s == "unsigned int") return DT_UNSIGNED_INT;
    if (s == "signed int") return DT_SIGNED_INT;
    if (s == "unsigned long") return DT_UNSIGNED_LONG;
    return DT_SIGNED_LONG;
}

uint8_t getDataLength(DataType dt) {
    switch (dt) {
        case DT_BITFIELD:
        case DT_UNSIGNED_CHAR:
        case DT_SIGNED_CHAR: return 1;
        case DT_UNSIGNED_INT:
        case DT_SIGNED_INT: return 2;
        case DT_UNSIGNED_LONG:
        case DT_SIGNED_LONG: return 4;
        default: return 1;
    }
}

// ИСПРАВЛЕНО: Безопасное статическое объявление страниц через числовые PID
DisplayPage displayPages[] = {
    {"DRIVE INFO",   2, {0x4AB1, 0x4807, 0x0000, 0x0000}}, // Speed & RPM
    {"ENG TEMPS",    2, {0x4300, 0x4402, 0x0000, 0x0000}}, // Coolant & Oil Temp
    {"TURBO CONTROL",2, {0x4205, 0x4AB0, 0x0000, 0x0000}}, // Boost Actual & Boost Target
    {"INTAKE AIR",   1, {0x580F, 0x0000, 0x0000, 0x0000}}, // Intake Air Temp
    {"BATTERY STA",  2, {0x5853, 0x5852, 0x0000, 0x0000}}  // IBS Voltage & IBS Current
};
const uint8_t totalPages = sizeof(displayPages) / sizeof(DisplayPage);

OBDParameter* findParamByPid(uint16_t pid) {
    for (uint16_t i = 0; i < B48_PID_DATA_DATA_COUNT; i++) {
        if (dbParams[i].pid == pid) return &dbParams[i];
    }
    return nullptr;
}

void initObdDatabase() {
    for (uint16_t i = 0; i < B48_PID_DATA_DATA_COUNT; i++) {
        dbParams[i].pid = b48_pid_data_data[i].pid;
        dbParams[i].label = String(b48_pid_data_data[i].description);
        dbParams[i].units = String(b48_pid_data_data[i].units);
        dbParams[i].dataType = parseDataTypeStr(b48_pid_data_data[i].data_type);
        dbParams[i].multiply = (float)b48_pid_data_data[i].multiply;
        dbParams[i].divide = (float)b48_pid_data_data[i].divide;
        dbParams[i].add = (float)b48_pid_data_data[i].add;
        
        dbParams[i].value = -999.0f;
        dbParams[i].smoothFilter = true;
        dbParams[i].decimals = 1;
        dbParams[i].service = 0x22;
    }

    // Сокращаем длинные заводские описания под размер OLED-экрана!
    OBDParameter* p;
    if ((p = findParamByPid(0x4807))) { p->label = "RPM"; p->decimals = 0; p->smoothFilter = false; }
    if ((p = findParamByPid(0x4AB1))) { p->label = "SPEED"; p->decimals = 0; p->smoothFilter = false; }
    if ((p = findParamByPid(0x4205))) { p->label = "BOOST ACT"; p->decimals = 0; }
    if ((p = findParamByPid(0x4AB0))) { p->label = "BOOST SET"; p->decimals = 0; }
    if ((p = findParamByPid(0x4300))) { p->label = "COOLANT"; p->decimals = 0; }
    if ((p = findParamByPid(0x4402))) { p->label = "OIL TEMP"; p->decimals = 0; }
    if ((p = findParamByPid(0x580F))) { p->label = "INTAKE AT"; p->decimals = 0; }
    if ((p = findParamByPid(0x5853))) { p->label = "VOLTAGE"; p->decimals = 1; }
    if ((p = findParamByPid(0x5852))) { p->label = "CURRENT"; p->decimals = 1; }
}

String buildCurrentPageMultiPid() {
    DisplayPage page = displayPages[currentPage];
    String req = "22"; 
    
    for (uint8_t i = 0; i < page.paramCount; i++) {
        if (page.paramPids[i] != 0x0000) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%04X", page.paramPids[i]);
            req += buf;
        }
    }
    return req;
}

float executeConversionFormula(int32_t raw, OBDParameter* param) {
    if (param->dataType == DT_BITFIELD) return (float)raw;
    if (param->divide == 0) return (float)raw;
    return (((float)raw * param->multiply) / param->divide) + param->add;
}

void parseVLinkerResponse(String line) {
    DisplayPage page = displayPages[currentPage];
    String serviceMarker = "62"; 

    int startIdx = line.indexOf(serviceMarker);
    if (startIdx == -1) return;

    int currentPos = startIdx + serviceMarker.length();
    bool updated = false;

    for (uint8_t i = 0; i < page.paramCount; i++) {
        if (page.paramPids[i] == 0x0000) continue;
        
        OBDParameter *param = findParamByPid(page.paramPids[i]);
        if (param == nullptr) continue;

        char pidBuf[8];
        snprintf(pidBuf, sizeof(pidBuf), "%04X", param->pid);
        String pidStr = String(pidBuf);

        if (line.substring(currentPos).startsWith(pidStr)) {
            currentPos += pidStr.length();
            uint8_t len = getDataLength(param->dataType);

            if (line.length() >= (currentPos + (len * 2))) {
                int32_t rawValue = 0;

                if (len == 1) {
                    int8_t b1 = (int8_t)hexToByte(line[currentPos], line[currentPos + 1]);
                    rawValue = (param->dataType == DT_SIGNED_CHAR) ? b1 : (uint8_t)b1;
                }
                else if (len == 2) {
                    uint8_t b1 = hexToByte(line[currentPos], line[currentPos + 1]);
                    uint8_t b2 = hexToByte(line[currentPos + 2], line[currentPos + 3]);
                    int16_t combined = ((int16_t)b1 << 8) | b2;
                    rawValue = (param->dataType == DT_SIGNED_INT) ? combined : (uint16_t)combined;
                }
                else if (len == 4) {
                    uint8_t b1 = hexToByte(line[currentPos], line[currentPos + 1]);
                    uint8_t b2 = hexToByte(line[currentPos + 2], line[currentPos + 3]);
                    uint8_t b3 = hexToByte(line[currentPos + 4], line[currentPos + 5]);
                    uint8_t b4 = hexToByte(line[currentPos + 6], line[currentPos + 7]);
                    int32_t combined = ((int32_t)b1 << 24) | ((int32_t)b2 << 16) | ((int32_t)b3 << 8) | b4;
                    rawValue = (param->dataType == DT_SIGNED_LONG) ? combined : (uint32_t)combined;
                }

                currentPos += (len * 2);
                float newVal = executeConversionFormula(rawValue, param);

                if (param->smoothFilter) {
                    param->value = (param->value < -200.0f) ? newVal : (0.8f * param->value + 0.2f * newVal);
                } else {
                    param->value = newVal;
                }
                updated = true;
            }
        }
    }
    if (updated) {
        updateDisplay();
    }
}
