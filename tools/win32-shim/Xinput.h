#pragma once
struct XINPUT_STATE { unsigned long dwPacketNumber; struct { unsigned short wButtons; unsigned char bLeftTrigger; unsigned char bRightTrigger; short sThumbLX; short sThumbLY; short sThumbRX; short sThumbRY; } Gamepad; };
inline unsigned long XInputGetState(unsigned long, XINPUT_STATE*) { return 0; }
