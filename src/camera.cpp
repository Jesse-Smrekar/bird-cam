#include <Arduino.h>
#include "esp_camera.h"

#define CAMERA_MODEL_XIAO_ESP32S3
#include "./headers/camera_pins.h"
#include "config.h"

static camera_config_t camera_config = {
    .pin_pwdn       = PWDN_GPIO_NUM,
    .pin_reset      = RESET_GPIO_NUM,
    .pin_xclk       = XCLK_GPIO_NUM,
    .pin_sccb_sda   = SIOD_GPIO_NUM,
    .pin_sccb_scl   = SIOC_GPIO_NUM,
    .pin_d7         = Y9_GPIO_NUM,
    .pin_d6         = Y8_GPIO_NUM,
    .pin_d5         = Y7_GPIO_NUM,
    .pin_d4         = Y6_GPIO_NUM,
    .pin_d3         = Y5_GPIO_NUM,
    .pin_d2         = Y4_GPIO_NUM,
    .pin_d1         = Y3_GPIO_NUM,
    .pin_d0         = Y2_GPIO_NUM,
    .pin_vsync      = VSYNC_GPIO_NUM,
    .pin_href       = HREF_GPIO_NUM,
    .pin_pclk       = PCLK_GPIO_NUM,

    .xclk_freq_hz   = CAM_XCLK_HZ,
    .ledc_timer     = LEDC_TIMER_0,
    .ledc_channel   = LEDC_CHANNEL_0,
    .pixel_format   = PIXFORMAT_JPEG,
    .frame_size     = CAM_FRAME_SIZE,
    .jpeg_quality   = CAM_JPEG_QUALITY,
    .fb_count       = CAM_FB_COUNT,
    .fb_location    = CAMERA_FB_IN_PSRAM,
    // We always want the most recent view of the world, not a queued backlog.
    .grab_mode      = CAMERA_GRAB_LATEST,
    // Unused here: the driver only consults this when pin_sccb_sda is -1, and
    // we give it real pins. Stated explicitly so the struct is fully initialised.
    .sccb_i2c_port  = 0
};

bool initializeCamera() {
    esp_err_t err = esp_camera_init(&camera_config);
    if (err != ESP_OK) {
        Serial.printf("!! Camera init failed with error 0x%x\n", err);
        return false;
    }

    sensor_t* s = esp_camera_sensor_get();
    if (!s) {
        Serial.println("!! Camera sensor handle unavailable");
        return false;
    }
    // The Sense normally ships an OV2640, but log it rather than assume: the
    // old code only applied settings when it saw an OV3660.
    Serial.printf("Camera sensor PID 0x%04x\n", s->id.PID);
    s->set_framesize(s, CAM_FRAME_SIZE);

    // Probe a frame so init failures surface here rather than mid-flight, and
    // hand it straight back -- holding it would starve the driver's fb pool.
    camera_fb_t* probe = esp_camera_fb_get();
    if (!probe) {
        Serial.println("!! Camera init: first frame grab failed");
        return false;
    }
    Serial.printf("First frame: %ux%u, %u bytes\n",
                  probe->width, probe->height, (unsigned)probe->len);
    esp_camera_fb_return(probe);
    return true;
}
