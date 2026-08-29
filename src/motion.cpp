#include "./headers/motion.h"
#include "config.h"
#include "img_converters.h"

#define GRID_CELLS (MOTION_GRID_COLS * MOTION_GRID_ROWS)

// RGB565 thumbnail decoded straight out of the JPEG at 1/8 scale.
static uint8_t* thumb = nullptr;

// Background luma per block, held in 24.8 fixed point. Plain integer EMA on
// 0-255 values would stall: (cur - bg) >> 5 truncates to zero whenever the
// difference is under 32, so the background would never converge on small
// drifts and those would accumulate into false triggers.
static int32_t bg[GRID_CELLS];
static bool    seeded = false;
static uint8_t consecutive = 0;

bool motionInit() {
    thumb = (uint8_t*)malloc(MOTION_THUMB_W * MOTION_THUMB_H * 2);
    if (!thumb) {
        Serial.println("!! Motion: thumbnail alloc failed");
        return false;
    }
    motionReseed();
    Serial.printf("Motion: %dx%d thumb, %dx%d grid, ROI x[%d,%d) y[%d,%d)\n",
                  MOTION_THUMB_W, MOTION_THUMB_H,
                  MOTION_GRID_COLS, MOTION_GRID_ROWS,
                  ROI_X0, ROI_X1, ROI_Y0, ROI_Y1);
    return true;
}

void motionReseed() {
    seeded = false;
    consecutive = 0;
}

// RGB565 as written by esp32-camera is little-endian, so a native 16-bit read
// yields (r5 << 11) | (g6 << 5) | b5.
static inline uint8_t luma565(uint16_t c) {
    uint8_t r8 = ((c >> 11) & 0x1F) << 3;
    uint8_t g8 = ((c >> 5)  & 0x3F) << 2;
    uint8_t b8 = ( c        & 0x1F) << 3;
    return (uint8_t)((77 * r8 + 150 * g8 + 29 * b8) >> 8);
}

// Mean luma of one block. Bounds are derived by multiplication so the grid
// need not divide the thumbnail evenly.
static uint8_t blockMean(const uint16_t* px, int col, int row) {
    int x0 = (col * MOTION_THUMB_W) / MOTION_GRID_COLS;
    int x1 = ((col + 1) * MOTION_THUMB_W) / MOTION_GRID_COLS;
    int y0 = (row * MOTION_THUMB_H) / MOTION_GRID_ROWS;
    int y1 = ((row + 1) * MOTION_THUMB_H) / MOTION_GRID_ROWS;

    uint32_t sum = 0;
    uint32_t n   = 0;
    for (int y = y0; y < y1; y++) {
        const uint16_t* line = px + (y * MOTION_THUMB_W);
        for (int x = x0; x < x1; x++) {
            sum += luma565(line[x]);
            n++;
        }
    }
    return n ? (uint8_t)(sum / n) : 0;
}

bool motionUpdate(const camera_fb_t* fb) {
    if (!thumb || !fb || fb->format != PIXFORMAT_JPEG) return false;

    // jpg2rgb565 writes ceil(w/8) x ceil(h/8) pixels, and it has no idea how
    // big our buffer is. If CAM_FRAME_SIZE is ever changed without updating
    // MOTION_THUMB_*, that is a silent heap overflow -- refuse instead.
    if ((int)((fb->width + 7) / 8) != MOTION_THUMB_W ||
        (int)((fb->height + 7) / 8) != MOTION_THUMB_H) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            Serial.printf("!! Motion disabled: %ux%u frame scales to %ux%u, "
                          "but MOTION_THUMB is %dx%d. Fix config.h.\n",
                          fb->width, fb->height,
                          (fb->width + 7) / 8, (fb->height + 7) / 8,
                          MOTION_THUMB_W, MOTION_THUMB_H);
        }
        return false;
    }

    if (!jpg2rgb565(fb->buf, fb->len, thumb, JPG_SCALE_8X)) {
        Serial.println("!! Motion: jpeg decode failed");
        return false;
    }
    const uint16_t* px = (const uint16_t*)thumb;

    uint8_t cur[GRID_CELLS];
    for (int row = 0; row < MOTION_GRID_ROWS; row++) {
        for (int col = 0; col < MOTION_GRID_COLS; col++) {
            cur[row * MOTION_GRID_COLS + col] = blockMean(px, col, row);
        }
    }

    if (!seeded) {
        for (int i = 0; i < GRID_CELLS; i++) bg[i] = (int32_t)cur[i] << 8;
        seeded = true;
        return false;
    }

    // Only blocks inside the ROI are ever examined. Background foliage simply
    // is not looked at, which is what keeps wind out of the trigger.
    int changed = 0;
    for (int row = ROI_Y0; row < ROI_Y1; row++) {
        for (int col = ROI_X0; col < ROI_X1; col++) {
            int i = row * MOTION_GRID_COLS + col;
            int diff = (int)cur[i] - (int)(bg[i] >> 8);
            if (diff < 0) diff = -diff;
            if (diff > BLOCK_DIFF_THRESHOLD) changed++;
        }
    }

    // Update the background everywhere, including outside the ROI, so the
    // model stays valid if the ROI is ever moved.
    for (int i = 0; i < GRID_CELLS; i++) {
        bg[i] += (((int32_t)cur[i] << 8) - bg[i]) >> BG_ALPHA_SHIFT;
    }

#if MOTION_DEBUG_LOG
    Serial.printf("motion: changed=%d (need %d..%d, streak %d/%d)\n",
                  changed, MIN_BLOCKS, MAX_BLOCKS, consecutive, CONSECUTIVE_FRAMES);
#endif

    // The upper bound is the filter that matters most in practice: a cloud, a
    // light change or a bumped camera lights up the whole ROI at once, and a
    // bird never does.
    bool active = (changed >= MIN_BLOCKS) && (changed <= MAX_BLOCKS);
    if (!active) {
        consecutive = 0;
        return false;
    }

    if (++consecutive < CONSECUTIVE_FRAMES) return false;

    consecutive = 0;
    Serial.printf("** Motion trigger (%d blocks changed)\n", changed);
    return true;
}
