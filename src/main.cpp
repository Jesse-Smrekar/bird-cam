#include <Arduino.h>
#include <WiFi.h>
// #include "FS.h"
// #include "SD.h"
#include "./headers/camera.h"
#include "../lib/SeeedStudio/web_server.cpp"
#include "conf.h"

#define BAUD_RATE 9600
#define CAMERA_MODEL_XIAO_ESP32S3 // Has PSRAM



void initWifi() {
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  WiFi.setSleep(false);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  Serial.println("WiFi connected");
}

void setup() {

  Serial.begin(BAUD_RATE);
  while(!Serial); // wait for serial connection

  initWifi();
  
  camera_fb_t* frame_buffer = initializeCamera();
  if (!frame_buffer) {
    Serial.println("!! Failed to get camera frame buffer");
    return;
  }

  sensor_t * s = esp_camera_sensor_get();
  if (s->id.PID == OV3660_PID) {
    // s->set_vflip(s, 1);                   // flip vertical if needed
    s->set_framesize(s, FRAMESIZE_HD);  // default to 800 x 600 framesize for decent framerate
  }

  startCameraServer();

  Serial.print("Camera Ready! Use 'http://");
  Serial.print(WiFi.localIP());
  Serial.println("' to connect");


  setupLedFlash(22);
}

void loop() {
  // do nothing
}

