#pragma once
#include <ArduinoJson.h>
#include "model.h"

// Fills `out` from an agent /api/v1/summary response. Pure function (no Arduino
// APIs) so it can be compiled and tested on a computer.
bool parseSummary(JsonVariantConst root, ServerData& out, char* err, size_t errLen);
