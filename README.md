# Bird Cam

A bird camera for my lovely wife. Utilizing the [Seeed Studio - XIAO ESP32S3](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started) with the [camera module](https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/#getting-started) and corresponding camera libraries found [HERE](https://github.com/limengdu/SeeedStudio-XIAO-ESP32S3-Sense-camera/tree/main)

The camera sits at a feeder and waits for motion. When something moves near the
perch it streams a clip to a Raspberry Pi, which decides whether it was actually
a bird before filing it into Jellyfin.

I know that this is a complicated project to solve a $60, solved problem from Amazon, but the point is to learn.

## How it works

The hard part is recording birds and *not* squirrels, neighbours, or foliage
moving in the wind. That question is split across the two devices, because each
can only afford part of it:

- **ESP32-S3** answers the cheap question: did something change inside a
  hand-drawn region around the perch, in a compact enough patch, for long enough
  to not be a gust? It keeps the last ~3 seconds of frames in PSRAM, because a
  landing takes about 200ms and any trigger necessarily fires after it -- without
  that pre-roll every clip would open on an already-perched bird.
- **Raspberry Pi** answers the expensive one: run a real object detector over
  the clip and throw it away if there is no bird in it.

Clips stream straight to the Pi rather than going via the SD card. Both devices
are on the same LAN, a missed clip is not a big deal, and buffering to
SD-over-SPI would push every byte through the slowest path twice.

## Layout

    src/          firmware: camera, motion trigger, pre-roll ring, uploader
    include/      config.h (tuning, committed) and conf_dist.h (secrets template)
    server/       the Pi side -- ingest, classify, encode, retention

## Setup

Firmware: copy `include/conf_dist.h` to `include/conf.h`, fill in the wifi
credentials and the Pi's address, then `pio run -t upload`. Serial is 115200; it
accepts `t` to force a clip, `r` to relearn the background, and `s` for stats.

Server: see [server/README.md](server/README.md).

Tuning the motion trigger is the part that needs real iteration. Set
`MOTION_DEBUG_LOG` to 1 in `include/config.h`, watch the changed-block count
over serial, and set the ROI to cover only the perch.
