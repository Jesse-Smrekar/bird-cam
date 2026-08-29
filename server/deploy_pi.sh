#!/usr/bin/env bash
#
# Deploy the bird-cam ingest service on the Raspberry Pi.
#
#   ./deploy_pi.sh [TOKEN]        install, start, and test end to end
#   ./deploy_pi.sh --add-classifier   add YOLO and turn bird filtering on
#
# The classifier is deliberately left out of the first run: it pulls in torch,
# which is a long install, and everything else is easier to debug without it.
# With it off, every clip is kept -- which is what you want for the first test.
#
# Run from anywhere; the repo location is derived from this script's path.

set -euo pipefail

SERVER_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SERVER_DIR/.." && pwd)"
VENV="${VENV:-$REPO_DIR/venv}"
CONFIG_DIR=/etc/birdcam
CONFIG="$CONFIG_DIR/config.toml"
LIBRARY_ROOT="${LIBRARY_ROOT:-/external_drive/photos/birdcam}"
LOG_DIR=/var/log/birdcam
WORK_DIR=/var/tmp/birdcam
PORT="${PORT:-8080}"
USER_NAME="$(id -un)"

say()  { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
warn() { printf '\033[1;33m   warning: %s\033[0m\n' "$*"; }
die()  { printf '\n\033[1;31m!! %s\033[0m\n' "$*" >&2; exit 1; }

# --------------------------------------------------------------- classifier --
if [ "${1:-}" = "--add-classifier" ]; then
    [ -x "$VENV/bin/pip" ] || die "venv not found at $VENV -- run the install first"
    # Stage downloads on disk: /tmp is tmpfs on Debian, so a multi-hundred-MB
    # wheel can exhaust RAM while the SD card still looks empty.
    export TMPDIR="${TMPDIR_OVERRIDE:-/var/tmp/birdcam-pip}"
    mkdir -p "$TMPDIR"

    # torch MUST come from PyTorch's CPU index first. The default PyPI wheel
    # declares a dozen nvidia-* CUDA dependencies -- several GB of packages that
    # a Raspberry Pi has no GPU to use, and which will fill the disk trying.
    # Installing CPU torch up front satisfies ultralytics so they are never pulled.
    say "Installing CPU-only torch (avoids several GB of unused CUDA wheels)"
    "$VENV/bin/pip" install --quiet --index-url https://download.pytorch.org/whl/cpu         torch torchvision || die "torch install failed -- check df -h /tmp /var/tmp"

    say "Verifying torch has no CUDA dependencies"
    "$VENV/bin/pip" list 2>/dev/null | grep -i '^nvidia-' &&         warn "nvidia-* packages present; the CPU index was bypassed somewhere" ||         echo "   clean: no nvidia-* packages"

    say "Installing ultralytics"
    "$VENV/bin/pip" install --quiet --upgrade "ultralytics>=8.1"

    say "Enabling the classifier in $CONFIG"
    sudo "$VENV/bin/python" - "$CONFIG" <<'PYEOF'
import re, sys
path = sys.argv[1]
text = open(path).read()
# Section-aware: there is also an `enabled` key under [jellyfin].
def flip(m):
    return m.group(1) + "enabled = true"
text = re.sub(r"(\[classifier\][^\[]*?)enabled\s*=\s*false", flip, text, flags=re.S)
open(path, "w").write(text)
print("classifier enabled")
PYEOF

    say "Warming the model cache (first load downloads weights)"
    sudo -u "$USER_NAME" "$VENV/bin/python" -c "from ultralytics import YOLO; YOLO('yolov8n.pt')" || \
        warn "model warmup failed; it will retry on first clip"

    sudo systemctl restart birdcam
    sleep 3
    systemctl is-active --quiet birdcam && say "Done. Bird filtering is on." || \
        die "service failed to restart -- journalctl -u birdcam -n 50"
    exit 0
fi

# ------------------------------------------------------------------ install --
TOKEN="${1:-${BIRDCAM_TOKEN:-}}"
if [ -z "$TOKEN" ]; then
    TOKEN="$(openssl rand -hex 16)"
    GENERATED=1
fi

say "Checking the tree"
[ -f "$SERVER_DIR/app.py" ] || die "app.py not found in $SERVER_DIR"
echo "   repo:   $REPO_DIR"
echo "   user:   $USER_NAME"
echo "   port:   $PORT"

say "Installing system packages"
sudo apt-get update -qq
sudo apt-get install -y -qq ffmpeg python3-venv python3-pip curl

PYVER="$(python3 -c 'import sys; print("%d.%d" % sys.version_info[:2])')"
python3 -c 'import sys; sys.exit(0 if sys.version_info >= (3,11) else 1)' || \
    die "Python $PYVER found, but 3.11+ is required (tomllib). Debian bookworm ships 3.11."
echo "   python: $PYVER"
echo "   ffmpeg: $(ffmpeg -version 2>/dev/null | head -1 | cut -d' ' -f1-3)"

say "Checking the library location"
DRIVE="$(dirname "$(dirname "$LIBRARY_ROOT")")"
if ! mountpoint -q "$DRIVE" 2>/dev/null; then
    warn "$DRIVE is not a mountpoint -- if the external drive is not mounted,"
    warn "clips would silently land on the SD card instead. Check /etc/fstab."
fi
sudo mkdir -p "$LIBRARY_ROOT" "$LOG_DIR" "$WORK_DIR"
sudo chown -R "$USER_NAME" "$LIBRARY_ROOT" "$LOG_DIR" "$WORK_DIR"
df -h "$LIBRARY_ROOT" | tail -1

say "Creating the virtualenv"
[ -d "$VENV" ] || python3 -m venv "$VENV"
"$VENV/bin/pip" install --quiet --upgrade pip
# Only the light dependencies: ultralytics comes later via --add-classifier.
"$VENV/bin/pip" install --quiet "fastapi>=0.110" "uvicorn[standard]>=0.27"

say "Writing $CONFIG"
sudo mkdir -p "$CONFIG_DIR"
sudo tee "$CONFIG" >/dev/null <<TOML_EOF
# Written by deploy_pi.sh. auth_token must match UPLOAD_TOKEN in the
# firmware's include/conf.h.
auth_token   = "$TOKEN"
library_root = "$LIBRARY_ROOT"
work_dir     = "$WORK_DIR"
log_path     = "$LOG_DIR/birdcam-events.log"

max_frame_bytes = 1048576
max_clip_bytes  = 209715200

[classifier]
# Off for the first run. Turn on with: ./deploy_pi.sh --add-classifier
enabled       = false
model         = "yolov8n.pt"
confidence    = 0.35
imgsz         = 640
sample_frames = 10

[encode]
crf        = 23
preset     = "veryfast"
output_fps = 10

[rejects]
keep_thumbnails = false
thumbnail_dir   = "$LIBRARY_ROOT/.rejects"

[retention]
days = 183

[jellyfin]
enabled = false
url     = "http://localhost:8096"
api_key = ""
TOML_EOF
sudo chown "$USER_NAME" "$CONFIG"
sudo chmod 600 "$CONFIG"

say "Installing systemd units"
for unit in birdcam.service birdcam-retention.service; do
    sed -e "s|__USER__|$USER_NAME|g" \
        -e "s|__SERVER_DIR__|$SERVER_DIR|g" \
        -e "s|__CONFIG__|$CONFIG|g" \
        -e "s|__VENV__|$VENV|g" \
        -e "s|__PORT__|$PORT|g" \
        "$SERVER_DIR/$unit" | sudo tee "/etc/systemd/system/$unit" >/dev/null
done
sudo cp "$SERVER_DIR/birdcam-retention.timer" /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now birdcam.service >/dev/null
sudo systemctl enable --now birdcam-retention.timer >/dev/null

say "Waiting for the service"
for i in $(seq 1 20); do
    if curl -sf "http://127.0.0.1:$PORT/health" >/dev/null 2>&1; then break; fi
    sleep 1
done
curl -sf "http://127.0.0.1:$PORT/health" || die "service not responding -- journalctl -u birdcam -n 50"
echo

say "End-to-end test with a synthetic clip"
python3 "$SERVER_DIR/tools/make_test_clip.py" /tmp/birdcam-test.bin --count 60 | head -2
RESP="$(curl -sS -X POST "http://127.0.0.1:$PORT/ingest" \
        -H "X-Auth-Token: $TOKEN" -H "X-Cam-Id: deploytest" \
        --data-binary @/tmp/birdcam-test.bin)"
echo "   response: $RESP"

FILE="$(printf '%s' "$RESP" | python3 -c 'import sys,json; print(json.load(sys.stdin).get("file") or "")' 2>/dev/null || true)"
if [ -n "$FILE" ] && [ -f "$LIBRARY_ROOT/$FILE" ]; then
    say "SUCCESS -- clip written"
    ls -lh "$LIBRARY_ROOT/$FILE"
    ffprobe -v error -show_entries format=duration,size -show_entries stream=codec_name,width,height \
            -of default=noprint_wrappers=1 "$LIBRARY_ROOT/$FILE" || true
    rm -f "$LIBRARY_ROOT/$FILE"
    echo "   (test clip removed)"
else
    die "no clip was written. Check: journalctl -u birdcam -n 50"
fi

PI_IP="$(hostname -I | awk '{print $1}')"
cat <<SUMMARY

========================================================================
 Ingest service is running on ${PI_IP}:${PORT}

 Put these in the firmware's include/conf.h, then reflash:

   #define SERVER_HOST   "${PI_IP}"
   #define SERVER_PORT   ${PORT}
   #define UPLOAD_TOKEN  "${TOKEN}"

 Next:
   1. Reflash the camera, press 't' over serial for a real clip.
   2. Add bird filtering:  $SERVER_DIR/deploy_pi.sh --add-classifier
   3. Add a Jellyfin library at $LIBRARY_ROOT
      with content type "Home Videos & Photos".

 Logs:    journalctl -u birdcam -f
 Events:  tail -f $LOG_DIR/birdcam-events.log
========================================================================
SUMMARY
if [ "${GENERATED:-}" = "1" ]; then
    warn "The token above was generated. Your firmware conf.h has a different"
    warn "one -- either copy this into conf.h, or re-run with your existing"
    warn "token: ./deploy_pi.sh YOUR_TOKEN"
fi
