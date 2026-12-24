#pragma once
#include "telemetry.h"

String deviceId();
bool beginTelemetryCollection();
bool serviceTelemetryCollection();
TelemetryPacket takeTelemetryCollection();
