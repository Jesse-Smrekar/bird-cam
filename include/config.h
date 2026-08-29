// Tuning constants for the bird cam. Safe to commit -- no secrets here.
// Secrets (wifi, server address, token) live in conf.h, see conf_dist.h.

#ifndef BIRDCAM_CONFIG_H
#define BIRDCAM_CONFIG_H

// ---------------------------------------------------------------- camera ---
#define CAM_FRAME_SIZE      FRAMESIZE_VGA   // 640x480
// Measured on the OV3660 indoors at quality 12: frames run ~8-60 KB, averaging
// well above the 15-35 KB a VGA JPEG is usually quoted at. At 10fps that is
// roughly 3-4 Mbps to the Pi and a ~15 MB clip.
#define CAM_JPEG_QUALITY    12              // 0-63, lower is better quality
#define CAM_FB_COUNT        3               // headroom so detection never stalls capture
#define CAM_XCLK_HZ         20000000

// -------------------------------------------------------------- recording ---
#define RECORD_MS           30000UL         // clip length after the trigger
#define COOLDOWN_MS         10000UL         // quiet period after a clip

// Pre-roll ring. A landing takes ~200ms and the trigger fires after it, so
// without this every clip would open on an already-perched bird.
// 32 slots at ~10fps is a little over 3 seconds. 32 * 80KB = 2.5MB of PSRAM.
// Slots are sized well over a typical VGA frame: a noisy or highly detailed
// scene compresses badly, and an oversize frame is dropped from the pre-roll.
// Watch 'maxframe' in the serial stats and raise this if it approaches the slot.
#define PREROLL_SLOTS       32
#define PREROLL_SLOT_BYTES  (80 * 1024)

// ---------------------------------------------------------------- motion ---
// Detection runs on every Nth captured frame, so ~3Hz at 10fps capture.
#define MOTION_EVERY_N_FRAMES 3

// The decoded thumbnail is VGA / 8 = 80x60, reduced to a coarse block grid.
#define MOTION_THUMB_W      80
#define MOTION_THUMB_H      60
#define MOTION_GRID_COLS    10
#define MOTION_GRID_ROWS    8

// Region of interest, in block coordinates, half-open: [x0,x1) x [y0,y1).
// This is the single biggest filter against wind in background foliage --
// blocks outside it are never even examined. Tune against MOTION_DEBUG_LOG.
#define ROI_X0              2
#define ROI_Y0              3
#define ROI_X1              8
#define ROI_Y1              8

// A block counts as changed when it differs from the background by this much
// (0-255 luma).
#define BLOCK_DIFF_THRESHOLD 18

// Trigger needs at least MIN and at most MAX changed blocks inside the ROI.
// The upper bound is what rejects clouds, light changes and a bumped camera:
// a bird never changes the whole region at once.
#define MIN_BLOCKS          2
#define MAX_BLOCKS          14

// ...sustained this many consecutive detection frames. A leaf blowing past
// does not survive three.
#define CONSECUTIVE_FRAMES  3

// Background is an exponential moving average: bg += (cur - bg) >> SHIFT.
// At 3Hz a shift of 5 is roughly a 10s time constant -- fast enough to absorb
// drifting sun, slow enough that a perched bird does not vanish into it.
#define BG_ALPHA_SHIFT      5

// Set to 1 to print the per-frame changed-block count to serial. Use this to
// pick the ROI and thresholds against the real feeder, then set back to 0.
#define MOTION_DEBUG_LOG    0

// ------------------------------------------------------------ reliability ---
#define WDT_TIMEOUT_S       30
#define MAX_FRAME_FAILURES  20    // consecutive null grabs before we reboot
#define WIFI_RETRY_MS       5000UL

#define UPLOAD_CONNECT_MS   5000    // TCP connect timeout to the Pi
#define UPLOAD_SOCKET_TO_S  5       // per-write socket timeout

#endif
