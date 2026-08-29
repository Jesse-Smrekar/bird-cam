"""Ingest service for the bird cam.

The camera streams a clip here on every motion trigger. This service decides
whether it actually contains a bird, and only then spends time encoding it and
filing it into the Jellyfin library.
"""
import json
import logging
import secrets
import shutil
import tempfile
import time
import urllib.parse
import urllib.request
from datetime import datetime
from pathlib import Path

from fastapi import FastAPI, HTTPException, Request
from starlette.concurrency import run_in_threadpool
from starlette.requests import ClientDisconnect

import config
import encode as encoder
import frames as frames_mod

logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
log = logging.getLogger("birdcam")

CFG = config.load()
app = FastAPI(title="bird-cam ingest")


@app.get("/health")
def health():
    return {"ok": True, "classifier": CFG.classifier_enabled}


def _judge(paths: list[Path]):
    if not CFG.classifier_enabled:
        return "bird", None, {}
    import classify
    conf, seen = classify.classify(paths, CFG)
    return ("bird" if conf >= CFG.confidence else "reject"), conf, seen


def _log_event(record: dict) -> None:
    # Rejected clips are hard-deleted, so this log is the only surviving record
    # of what the camera triggered on. It is what you tune the ROI against.
    try:
        CFG.log_path.parent.mkdir(parents=True, exist_ok=True)
        with open(CFG.log_path, "a") as fh:
            fh.write(json.dumps(record) + "\n")
    except OSError as e:
        log.warning("could not write event log: %s", e)


def _keep_thumbnail(paths: list[Path], cam: str, stamp: str) -> None:
    try:
        CFG.thumbnail_dir.mkdir(parents=True, exist_ok=True)
        shutil.copy(paths[len(paths) // 2], CFG.thumbnail_dir / f"{cam}_{stamp}.jpg")
    except OSError as e:
        log.warning("could not save reject thumbnail: %s", e)


def _notify_jellyfin() -> None:
    if not (CFG.jellyfin_enabled and CFG.jellyfin_url and CFG.jellyfin_api_key):
        return
    url = f"{CFG.jellyfin_url}/Library/Refresh?" + urllib.parse.urlencode({"api_key": CFG.jellyfin_api_key})
    try:
        urllib.request.urlopen(urllib.request.Request(url, method="POST"), timeout=5).close()
    except Exception as e:  # best effort; Jellyfin's own scan will catch up
        log.warning("jellyfin refresh failed: %s", e)


@app.post("/ingest")
async def ingest(request: Request):
    if not secrets.compare_digest(request.headers.get("x-auth-token", ""), CFG.auth_token):
        raise HTTPException(status_code=401, detail="bad token")
    cam = request.headers.get("x-cam-id", "unknown")

    started = time.monotonic()
    CFG.work_dir.mkdir(parents=True, exist_ok=True)
    tmp = Path(tempfile.mkdtemp(dir=CFG.work_dir, prefix="clip-"))

    try:
        parser = frames_mod.FrameParser(tmp, CFG.max_frame_bytes, CFG.max_clip_bytes)
        truncated = False
        try:
            async for chunk in request.stream():
                if chunk:
                    parser.feed(chunk)
        except frames_mod.ProtocolError as e:
            raise HTTPException(status_code=400, detail=str(e))
        except ClientDisconnect:
            # Wi-Fi dropped mid-clip. Whatever arrived is still worth judging.
            truncated = True
            log.warning("%s disconnected after %d frames", cam, len(parser.paths))

        if parser.finish():
            truncated = True
        if not parser.paths:
            raise HTTPException(status_code=400, detail="no frames received")

        verdict, bird_conf, seen = await run_in_threadpool(_judge, parser.paths)

        now = datetime.now()
        stamp = now.strftime("%Y-%m-%dT%H-%M-%S")
        rel = None

        if verdict == "bird":
            rel = f"{now.strftime('%Y-%m-%d')}/{cam}_{stamp}.mp4"
            dest = CFG.library_root / rel
            await run_in_threadpool(encoder.encode, parser.paths, parser.timestamps, tmp, dest, CFG)
            _notify_jellyfin()
            log.info("kept %s (%d frames, bird=%.2f)", rel, len(parser.paths), bird_conf or 0.0)
        else:
            if CFG.keep_thumbnails:
                _keep_thumbnail(parser.paths, cam, stamp)
            log.info("rejected clip from %s (%d frames, saw %s)", cam, len(parser.paths), seen or "nothing")

        record = {
            "ts": now.isoformat(timespec="seconds"),
            "cam": cam,
            "frames": len(parser.paths),
            "bytes": parser.total_bytes,
            "clip_s": round(parser.duration_s, 2),
            "verdict": verdict,
            "bird_confidence": round(bird_conf, 3) if bird_conf is not None else None,
            "classes": {k: round(v, 3) for k, v in seen.items()},
            "truncated": truncated,
            "file": rel,
            "processing_s": round(time.monotonic() - started, 2),
        }
        _log_event(record)
        return record

    finally:
        # Rejected clips leave nothing behind, per the retention policy.
        shutil.rmtree(tmp, ignore_errors=True)
