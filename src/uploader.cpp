#include <WiFi.h>
#include <esp_task_wdt.h>

#include "./headers/uploader.h"
#include "./headers/framebuf.h"
#include "esp_camera.h"
#include "config.h"
#include "conf.h"

// Wire format, repeated per frame:
//   "BCF1" | uint32 le jpeg_len | uint32 le t_ms_relative | jpeg bytes
// Timestamps are relative to the first frame sent, so the server never has to
// trust this device's wall clock.
#define FRAME_HEADER_BYTES 12

static void packHeader(uint8_t* h, uint32_t len, uint32_t tMs) {
    h[0] = 'B'; h[1] = 'C'; h[2] = 'F'; h[3] = '1';
    h[4] = len         & 0xFF;
    h[5] = (len >> 8)  & 0xFF;
    h[6] = (len >> 16) & 0xFF;
    h[7] = (len >> 24) & 0xFF;
    h[8]  = tMs         & 0xFF;
    h[9]  = (tMs >> 8)  & 0xFF;
    h[10] = (tMs >> 16) & 0xFF;
    h[11] = (tMs >> 24) & 0xFF;
}

static bool writeAll(WiFiClient& client, const uint8_t* buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        if (!client.connected()) return false;
        size_t n = client.write(buf + sent, len - sent);
        if (n == 0) return false;   // socket timeout
        sent += n;
    }
    return true;
}

// One HTTP chunk per frame: header and JPEG travel together.
static bool writeChunk(WiFiClient& client, const uint8_t* hdr, const uint8_t* body, size_t bodyLen) {
    char sizeLine[16];
    int n = snprintf(sizeLine, sizeof(sizeLine), "%X\r\n", (unsigned)(FRAME_HEADER_BYTES + bodyLen));
    if (!writeAll(client, (const uint8_t*)sizeLine, n))      return false;
    if (!writeAll(client, hdr, FRAME_HEADER_BYTES))          return false;
    if (!writeAll(client, body, bodyLen))                    return false;
    return writeAll(client, (const uint8_t*)"\r\n", 2);
}

static bool sendRequestHead(WiFiClient& client) {
    char head[512];
    int n = snprintf(head, sizeof(head),
        "POST /ingest HTTP/1.1\r\n"
        "Host: %s:%d\r\n"
        "X-Auth-Token: %s\r\n"
        "X-Cam-Id: %s\r\n"
        "Content-Type: application/x-bird-frames\r\n"
        "Transfer-Encoding: chunked\r\n"
        "Connection: close\r\n"
        "\r\n",
        SERVER_HOST, SERVER_PORT, UPLOAD_TOKEN, CAM_ID);
    return writeAll(client, (const uint8_t*)head, n);
}

static void logResponse(WiFiClient& client) {
    uint32_t deadline = millis() + 3000;
    String   line;
    while ((int32_t)(millis() - deadline) < 0 && client.connected()) {
        if (!client.available()) { delay(10); continue; }
        char c = client.read();
        if (c == '\n') break;
        if (c != '\r') line += c;
    }
    if (line.length()) Serial.printf("   server: %s\n", line.c_str());
}

bool uploadClip(uint32_t triggerMs) {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("!! Upload skipped: wifi down");
        return false;
    }

    WiFiClient client;
    if (!client.connect(SERVER_HOST, SERVER_PORT, UPLOAD_CONNECT_MS)) {
        Serial.printf("!! Upload: cannot reach %s:%d\n", SERVER_HOST, SERVER_PORT);
        return false;
    }
    // Must follow connect(): setTimeout only applies SO_SNDTIMEO/SO_RCVTIMEO
    // when a socket already exists, so calling it beforehand silently does
    // nothing and a stalled write would block until the watchdog fires.
    // The argument is in SECONDS, not milliseconds.
    client.setTimeout(UPLOAD_SOCKET_TO_S);
    if (!sendRequestHead(client)) {
        Serial.println("!! Upload: request head failed");
        client.stop();
        return false;
    }

    uint8_t  hdr[FRAME_HEADER_BYTES];
    uint32_t frames = 0;
    uint32_t bytes  = 0;
    bool     ok     = true;

    // Timestamps run from the oldest buffered frame, so the clip starts at zero
    // and the pre-roll keeps its true spacing relative to the live portion.
    size_t   buffered = prerollCount();
    uint32_t t0 = triggerMs;
    PrerollFrame first;
    if (buffered && prerollGet(0, &first)) t0 = first.t_ms;

    for (size_t i = 0; i < buffered && ok; i++) {
        PrerollFrame f;
        if (!prerollGet(i, &f) || !f.len) continue;
        packHeader(hdr, (uint32_t)f.len, f.t_ms - t0);
        ok = writeChunk(client, hdr, f.data, f.len);
        frames++;
        bytes += f.len;
    }
    if (!ok) Serial.println("!! Upload: failed during pre-roll");

    // Live portion.
    uint32_t recordUntil = triggerMs + RECORD_MS;
    uint16_t grabFails   = 0;
    while (ok && (int32_t)(millis() - recordUntil) < 0) {
        esp_task_wdt_reset();

        camera_fb_t* fb = esp_camera_fb_get();
        if (!fb) {
            if (++grabFails > MAX_FRAME_FAILURES) {
                Serial.println("!! Upload: camera stopped delivering frames");
                ok = false;
            }
            continue;
        }
        grabFails = 0;

        packHeader(hdr, (uint32_t)fb->len, millis() - t0);
        ok = writeChunk(client, hdr, fb->buf, fb->len);
        frames++;
        bytes += fb->len;
        esp_camera_fb_return(fb);
    }

    // Terminating zero-length chunk. Without it the server waits for more body.
    if (ok) ok = writeAll(client, (const uint8_t*)"0\r\n\r\n", 5);

    if (ok) {
        uint32_t span = millis() - triggerMs;
        Serial.printf("Uploaded %u frames, %u KB in %u ms (%.1f fps, %u KB/s)\n",
                      (unsigned)frames, (unsigned)(bytes / 1024), (unsigned)span,
                      span ? (frames * 1000.0f / span) : 0.0f,
                      span ? (unsigned)(bytes / span) : 0u);
        logResponse(client);
    } else {
        Serial.printf("!! Upload aborted after %u frames, %u KB\n",
                      (unsigned)frames, (unsigned)(bytes / 1024));
    }

    client.stop();
    return ok;
}
