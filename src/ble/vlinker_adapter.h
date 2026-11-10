#pragma once

// Неблокирующая инициализация адаптера vLinker под блок DME (0x12).
enum AdapterInitStatus { ADAPTER_INIT_RUNNING, ADAPTER_INIT_OK, ADAPTER_INIT_FAILED };

void adapterInitStart();                 // вызвать при входе в STATE_INIT
AdapterInitStatus adapterInitStep();     // вызывать из loop(), пока RUNNING
