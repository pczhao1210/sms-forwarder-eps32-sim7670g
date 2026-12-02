#pragma once

#include <ArduinoJson.h>

// Web callers can add live fields, but cannot request credential values.
void populatePublicConfig(JsonDocument& doc);
