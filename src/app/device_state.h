#pragma once

enum DeviceState {
    STATE_SCANNING,
    STATE_CONNECTING,
    STATE_INIT,
    STATE_ACTIVE,
    STATE_WAIT_RESCAN
};

extern DeviceState deviceState;
