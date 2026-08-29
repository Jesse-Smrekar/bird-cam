#ifndef UPLOADER_H
#define UPLOADER_H

#include <Arduino.h>

// Streams a clip to the Pi: every frame currently held in the pre-roll ring,
// followed by RECORD_MS of freshly captured frames.
//
// Blocking, and deliberately so. Capture and send share the main loop, which
// means a slow network lowers the effective frame rate rather than dropping
// frames -- and since every frame carries a timestamp, the server rebuilds
// correct pacing regardless.
//
// Returns true only if the whole clip was delivered. A failure aborts the clip
// outright: on a home LAN, a lost clip is not worth retry machinery.
bool uploadClip(uint32_t triggerMs);

#endif
