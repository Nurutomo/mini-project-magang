#pragma once
#include <Arduino.h>

void printDeviceInfo();

#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
void pollSerialCommands();
void setMeshCommandHandler(void (*handler)(String));
void setOtaCommandHandler(void (*handler)(String));
#endif
