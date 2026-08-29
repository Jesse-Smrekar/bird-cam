#ifndef CAMERA_H
#define CAMERA_H

#include "esp_camera.h"

// Brings up the sensor at the resolution configured in config.h and logs which
// sensor is actually fitted. Returns false if the sensor could not be started
// or if the first frame grab failed.
bool initializeCamera();

#endif
