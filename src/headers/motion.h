#ifndef MOTION_H
#define MOTION_H

#include <Arduino.h>
#include "esp_camera.h"

// Cheap on-device motion trigger.
//
// This deliberately answers only the easy question -- "did something change in
// the region around the perch?" -- and leaves "was it a bird?" to the server,
// which can afford a real object detector.

bool motionInit();

// Feed a JPEG frame. Returns true when a trigger fires. Intended to be called
// on every MOTION_EVERY_N_FRAMES-th frame, not every frame.
bool motionUpdate(const camera_fb_t* fb);

// Forget the learned background and relearn from the next frame. Called after
// a clip so a scene that legitimately changed does not immediately re-trigger.
void motionReseed();

#endif
