#pragma once

#include <Arduino.h>
#include <math.h>

struct SensorData
{
    float temperature = NAN;
    float humidity = NAN;

    bool valid = false;

    unsigned long lastReadAt = 0;
    unsigned long successfulReads = 0;
    unsigned long failedReads = 0;
};
