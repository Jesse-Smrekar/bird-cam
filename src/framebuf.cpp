#include "./headers/framebuf.h"
#include "config.h"

struct Slot {
    uint8_t* data;
    size_t   len;
    uint32_t t_ms;
};

static Slot    slots[PREROLL_SLOTS];
static size_t  head  = 0;   // next slot to write
static size_t  count = 0;   // slots currently holding a frame
static uint32_t oversize = 0;
static size_t   maxFrame = 0;

bool prerollInit() {
    for (size_t i = 0; i < PREROLL_SLOTS; i++) {
        slots[i].data = (uint8_t*)ps_malloc(PREROLL_SLOT_BYTES);
        if (!slots[i].data) {
            Serial.printf("!! Pre-roll: PSRAM alloc failed at slot %u\n", (unsigned)i);
            return false;
        }
        slots[i].len  = 0;
        slots[i].t_ms = 0;
    }
    Serial.printf("Pre-roll ring: %u slots x %u bytes = %u KB PSRAM\n",
                  (unsigned)PREROLL_SLOTS, (unsigned)PREROLL_SLOT_BYTES,
                  (unsigned)((PREROLL_SLOTS * (size_t)PREROLL_SLOT_BYTES) / 1024));
    return true;
}

void prerollPush(const camera_fb_t* fb, uint32_t t_ms) {
    if (!fb || !fb->len) return;

    // Recorded before the size check so oversize frames still count.
    if (fb->len > maxFrame) maxFrame = fb->len;

    // Drop rather than grow: a fixed allocation keeps PSRAM use predictable.
    if (fb->len > PREROLL_SLOT_BYTES) {
        oversize++;
        return;
    }

    memcpy(slots[head].data, fb->buf, fb->len);
    slots[head].len  = fb->len;
    slots[head].t_ms = t_ms;

    head = (head + 1) % PREROLL_SLOTS;
    if (count < PREROLL_SLOTS) count++;
}

size_t prerollCount() { return count; }

bool prerollGet(size_t index, PrerollFrame* out) {
    if (index >= count || !out) return false;

    // Oldest frame sits count slots behind head.
    size_t slot = (head + PREROLL_SLOTS - count + index) % PREROLL_SLOTS;
    out->data = slots[slot].data;
    out->len  = slots[slot].len;
    out->t_ms = slots[slot].t_ms;
    return true;
}

void prerollClear() {
    count = 0;
    head  = 0;
}

uint32_t prerollOversizeDrops() { return oversize; }

size_t prerollMaxFrameBytes() { return maxFrame; }
