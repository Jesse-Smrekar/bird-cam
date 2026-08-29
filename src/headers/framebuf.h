#ifndef FRAMEBUF_H
#define FRAMEBUF_H

#include <Arduino.h>
#include "esp_camera.h"

// A rolling buffer of the most recent JPEG frames, held in PSRAM.
//
// A bird landing is over in ~200ms and any motion trigger necessarily fires
// after it. Without this ring every clip would open on an already-perched
// bird, so the trigger prepends these frames to the upload.

struct PrerollFrame {
    const uint8_t* data;
    size_t         len;
    uint32_t       t_ms;
};

// Allocates the ring in PSRAM. Returns false if PSRAM is unavailable.
bool prerollInit();

// Copies a frame into the ring, overwriting the oldest slot once full.
void prerollPush(const camera_fb_t* fb, uint32_t t_ms);

// Number of frames currently buffered.
size_t prerollCount();

// Fetches a buffered frame. Index 0 is the OLDEST frame held.
bool prerollGet(size_t index, PrerollFrame* out);

void prerollClear();

// Frames skipped because they exceeded PREROLL_SLOT_BYTES. If this climbs,
// the slot size is too small for the configured quality.
uint32_t prerollOversizeDrops();

// Largest frame seen, oversize ones included. Compare against
// PREROLL_SLOT_BYTES to judge whether the slots are big enough.
size_t prerollMaxFrameBytes();

#endif
