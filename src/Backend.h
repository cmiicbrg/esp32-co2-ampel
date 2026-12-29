#pragma once

#include <ArduinoJson.h>
#include "Settings.h"

/**
 * Sends a reading to the server, and asks for approval if it does not know the
 * device. Takes a few seconds, or half a minute if the server is not there.
 * What the server expects: docs/api.md in https://github.com/cmiicbrg/sensor-backend
 *
 * Returns whether the server answered, even if it refused the reading.
 */
bool sendToBackend(Settings &settings, const String &serial, const JsonDocument &reading);
