#pragma once

#include "sensor_data.h"

// Starts the local HTTP dashboard and its JSON API.
void dashboardBegin(SensorData &data);

// Services incoming dashboard HTTP requests from loop().
void dashboardHandleClient();
