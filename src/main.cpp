#include <Arduino.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

#include "./headers/camera.h"
#include "./headers/framebuf.h"
#include "./headers/motion.h"
#include "./headers/uploader.h"
#include "config.h"
#include "conf.h"

#define BAUD_RATE   115200
#define STATS_MS    60000UL

enum State { STATE_IDLE, STATE_COOLDOWN };

static State    state           = STATE_IDLE;
static uint32_t cooldownStart   = 0;
static uint32_t frameCounter    = 0;
static uint16_t grabFails       = 0;
static uint32_t lastWifiAttempt = 0;
static uint32_t lastStats       = 0;
static bool     forceTrigger    = false;

static void initWatchdog() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    esp_task_wdt_config_t cfg = {
        .timeout_ms     = WDT_TIMEOUT_S * 1000,
        .idle_core_mask = 0,
        .trigger_panic  = true,
    };
    esp_task_wdt_reconfigure(&cfg);
#else
    esp_task_wdt_init(WDT_TIMEOUT_S, true);
#endif
    esp_task_wdt_add(NULL);
}

static void startWifi() {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    // Bounded wait. Never block forever here: the camera should come up and
    // start watching even if the AP is down at boot.
    uint32_t deadline = millis() + 15000;
    while (WiFi.status() != WL_CONNECTED && (int32_t)(millis() - deadline) < 0) {
        delay(250);
        Serial.print(".");
    }
    Serial.println();
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("WiFi connected, %s (RSSI %d)\n",
                      WiFi.localIP().toString().c_str(), WiFi.RSSI());
    } else {
        Serial.println("!! WiFi not up yet, will keep retrying");
    }
}

static void ensureWifi() {
    if (WiFi.status() == WL_CONNECTED) return;

    uint32_t now = millis();
    if ((uint32_t)(now - lastWifiAttempt) < WIFI_RETRY_MS) return;
    lastWifiAttempt = now;

    Serial.println("WiFi down, reconnecting...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
}

static void handleSerial() {
    while (Serial.available()) {
        switch (Serial.read()) {
            case 't':
                Serial.println("-- forced trigger");
                forceTrigger = true;
                break;
            case 'r':
                Serial.println("-- background reseed");
                motionReseed();
                break;
            case 's':
                Serial.printf("uptime %lus  heap %u  psram %u/%u  preroll %u/%d  drops %u  maxframe %u/%u  rssi %d\n",
                              millis() / 1000, (unsigned)ESP.getFreeHeap(),
                              (unsigned)ESP.getFreePsram(), (unsigned)ESP.getPsramSize(),
                              (unsigned)prerollCount(), PREROLL_SLOTS,
                              (unsigned)prerollOversizeDrops(),
                              (unsigned)prerollMaxFrameBytes(), (unsigned)PREROLL_SLOT_BYTES,
                              WiFi.RSSI());
                break;
        }
    }
}

void setup() {
    Serial.begin(BAUD_RATE);
    // Deliberately not `while (!Serial)`: that hangs forever on a USB power
    // brick with no host attached, which in the field looks like a dead camera.
    delay(500);

    Serial.println("\n=== bird-cam ===");
    Serial.printf("PSRAM %u bytes\n", (unsigned)ESP.getPsramSize());

    initWatchdog();
    startWifi();

    if (!initializeCamera() || !prerollInit() || !motionInit()) {
        Serial.println("!! Startup failed, rebooting in 5s");
        delay(5000);
        esp_restart();
    }

    Serial.println("Watching for motion. Serial: t=force clip, r=reseed, s=stats");
}

void loop() {
    esp_task_wdt_reset();
    ensureWifi();
    handleSerial();

    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
        if (++grabFails > MAX_FRAME_FAILURES) {
            Serial.println("!! Camera wedged, rebooting");
            delay(100);
            esp_restart();
        }
        delay(10);
        return;
    }
    grabFails = 0;

    uint32_t now = millis();
    prerollPush(fb, now);

    bool trigger = false;
    if (state == STATE_IDLE && (++frameCounter % MOTION_EVERY_N_FRAMES) == 0) {
        trigger = motionUpdate(fb);
    }

    // Hand the buffer back before streaming: uploadClip runs its own capture
    // loop and holding this one would starve the driver's pool.
    esp_camera_fb_return(fb);

    if (forceTrigger) {
        forceTrigger = false;
        trigger = true;
    }

    if (trigger) {
        uploadClip(now);
        prerollClear();
        state = STATE_COOLDOWN;
        cooldownStart = millis();
    } else if (state == STATE_COOLDOWN &&
               (int32_t)(millis() - (cooldownStart + COOLDOWN_MS)) >= 0) {
        // Relearn the scene as it stands now, so anything that legitimately
        // changed during the clip does not immediately re-trigger.
        state = STATE_IDLE;
        motionReseed();
        Serial.println("Cooldown over, watching again");
    }

    if ((uint32_t)(millis() - lastStats) >= STATS_MS) {
        lastStats = millis();
        Serial.printf("[stats] uptime %lus  heap %u  psram %u  drops %u  maxframe %u  rssi %d\n",
                      millis() / 1000, (unsigned)ESP.getFreeHeap(),
                      (unsigned)ESP.getFreePsram(),
                      (unsigned)prerollOversizeDrops(),
                      (unsigned)prerollMaxFrameBytes(), WiFi.RSSI());
    }
}
