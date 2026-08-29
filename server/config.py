"""Config loading. Python 3.11+ (Debian bookworm default) for tomllib."""
import os
import tomllib
from pathlib import Path


class Config:
    def __init__(self, data: dict):
        self.auth_token      = data["auth_token"]
        self.library_root    = Path(data["library_root"])
        self.work_dir        = Path(data.get("work_dir", "/var/tmp/birdcam"))
        self.log_path        = Path(data.get("log_path", "/var/log/birdcam/birdcam-events.log"))
        self.max_frame_bytes = int(data.get("max_frame_bytes", 1 << 20))
        self.max_clip_bytes  = int(data.get("max_clip_bytes", 200 << 20))

        c = data.get("classifier", {})
        self.classifier_enabled = bool(c.get("enabled", True))
        self.model              = c.get("model", "yolov8n.pt")
        self.confidence         = float(c.get("confidence", 0.35))
        self.imgsz              = int(c.get("imgsz", 640))
        self.sample_frames      = int(c.get("sample_frames", 10))

        e = data.get("encode", {})
        self.crf        = int(e.get("crf", 23))
        self.preset     = e.get("preset", "veryfast")
        self.output_fps = float(e.get("output_fps", 10))

        r = data.get("rejects", {})
        self.keep_thumbnails = bool(r.get("keep_thumbnails", False))
        self.thumbnail_dir   = Path(r.get("thumbnail_dir", "/var/tmp/birdcam-rejects"))

        self.retention_days = int(data.get("retention", {}).get("days", 183))

        j = data.get("jellyfin", {})
        self.jellyfin_enabled = bool(j.get("enabled", False))
        self.jellyfin_url     = j.get("url", "").rstrip("/")
        self.jellyfin_api_key = j.get("api_key", "")


def load() -> Config:
    path = Path(os.environ.get("BIRDCAM_CONFIG", Path(__file__).parent / "config.toml"))
    with open(path, "rb") as fh:
        return Config(tomllib.load(fh))
