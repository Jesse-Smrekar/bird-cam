# bird-cam ingest server

Receives clips from the camera, decides whether each one actually contains a
bird, and files the keepers into a Jellyfin library.

The camera only answers the cheap question -- "did something change near the
perch?" -- because that is all an ESP32 can do well. Everything that separates
a bird from a squirrel, a cat, or someone refilling the feeder happens here,
where a real object detector is affordable.

## Pipeline

1. `POST /ingest` receives a framed JPEG stream (see `frames.py` for the wire
   format) and writes frames to a scratch directory as they arrive.
2. `classify.py` samples ~10 frames and runs YOLOv8n. COCO class 14 is `bird`.
3. Not a bird: the scratch directory is deleted outright. Nothing is kept
   except one line in the event log.
4. A bird: `encode.py` muxes the frames to H.264 using each frame's real
   timestamp, so a clip captured over a slow network still plays at the right
   speed, then files it under `library_root/YYYY-MM-DD/`.

## Install

Requires Python 3.11+ (Debian bookworm default) and `ffmpeg`.

    sudo apt install ffmpeg python3-venv
    sudo mkdir -p /opt/birdcam /etc/birdcam /var/log/birdcam
    sudo cp -r server /opt/birdcam/
    sudo python3 -m venv /opt/birdcam/venv
    sudo /opt/birdcam/venv/bin/pip install -r /opt/birdcam/server/requirements.txt

`ultralytics` pulls in torch, which is a large install. To bring the pipeline up
without it, set `classifier.enabled = false` -- every clip is then kept, which is
also the right setting for the first end-to-end test.

    sudo cp server/config.example.toml /etc/birdcam/config.toml
    sudo useradd -r -s /usr/sbin/nologin birdcam
    sudo chown -R birdcam:birdcam /var/log/birdcam /external_drive/photos/birdcam

Set `auth_token` in `/etc/birdcam/config.toml` to match `UPLOAD_TOKEN` in the
firmware's `conf.h`.

    sudo cp server/birdcam.service server/birdcam-retention.* /etc/systemd/system/
    sudo systemctl enable --now birdcam.service birdcam-retention.timer

## Testing without hardware

Build a canned upload and send it:

    python tools/make_test_clip.py /tmp/clip.bin
    curl -s -X POST http://localhost:8080/ingest -H 'X-Auth-Token: YOUR_TOKEN' -H 'X-Cam-Id: test' --data-binary @/tmp/clip.bin

The response is the same JSON record that gets appended to the event log. With
the classifier on, synthetic test frames contain no bird and should be rejected
-- that is the expected result, not a failure. Use `--from-dir` with real feeder
stills to test the keep path.

## Tuning

Rejected clips are hard-deleted, so `birdcam-events.log` is the only surviving
record of what the camera triggered on. One JSON object per event:

    {"ts": "...", "frames": 330, "verdict": "reject", "bird_confidence": 0.0,
     "classes": {"cat": 0.51}, "clip_s": 33.1, "processing_s": 11.2}

`classes` is the useful field. If rejected clips keep showing `cat` or `dog`,
something four-legged is visiting and the filter is doing its job. If they show
nothing at all, the camera is triggering on wind or light and the fix belongs in
the firmware's ROI, not here.

To see what is actually triggering, set `rejects.keep_thumbnails = true` for a
week. One JPEG per rejected clip lands in `rejects.thumbnail_dir`. Turn it off
afterwards.

If real birds are being rejected, lower `classifier.confidence`. COCO's bird
class was not trained on close-up feeder shots, so it may need to go lower than
feels comfortable.

## Jellyfin

Add a library pointing at `library_root` with content type
**Home Videos & Photos**; the date folders present as albums. Enable real-time
monitoring, or set `[jellyfin] enabled = true` with an API key so the server
triggers a scan as soon as a clip is filed.

## Retention

`birdcam-retention.timer` runs daily and deletes clips older than
`retention.days` (default 183, about 6 months), then prunes empty date folders.
Rejected clips never reach the library, so it only ever touches kept birds.
