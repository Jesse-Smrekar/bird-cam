"""Mux the received JPEGs into an H.264 mp4."""
import subprocess
from pathlib import Path
from statistics import median

# Frames arrive at whatever rate the camera and network managed, so each one
# carries its own timestamp. Feeding those to ffmpeg as concat durations is
# what stops a slow-network clip from playing back too fast.
MIN_FRAME_S = 0.005
MAX_FRAME_S = 2.0


def _durations(timestamps: list[int], fallback_fps: float) -> list[float]:
    default = 1.0 / fallback_fps
    out = []
    for i in range(len(timestamps) - 1):
        d = (timestamps[i + 1] - timestamps[i]) / 1000.0
        out.append(default if not (MIN_FRAME_S <= d <= MAX_FRAME_S) else d)
    # The last frame has no successor to measure against.
    out.append(median(out) if out else default)
    return out


def write_concat(paths: list[Path], timestamps: list[int], dest: Path, fallback_fps: float) -> Path:
    durations = _durations(timestamps, fallback_fps)
    lines = ["ffconcat version 1.0"]
    for path, d in zip(paths, durations):
        lines.append(f"file '{path.name}'")
        lines.append(f"duration {d:.4f}")
    # Repeating the final entry is the documented way to make the concat
    # demuxer honour the last frame's duration instead of dropping it.
    if paths:
        lines.append(f"file '{paths[-1].name}'")
    dest.write_text("\n".join(lines) + "\n")
    return dest


def encode(paths: list[Path], timestamps: list[int], work_dir: Path, out_path: Path, cfg) -> None:
    concat = write_concat(paths, timestamps, work_dir / "frames.ffconcat", cfg.output_fps)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    cmd = [
        "ffmpeg", "-hide_banner", "-loglevel", "error",
        "-f", "concat", "-safe", "0", "-i", concat.name,
        # Even dimensions are required by yuv420p.
        "-vf", "scale=trunc(iw/2)*2:trunc(ih/2)*2",
        # Resample to constant frame rate: real elapsed time is preserved, but
        # seeking in Jellyfin behaves far better than with a VFR file.
        "-r", str(cfg.output_fps),
        "-c:v", "libx264", "-preset", cfg.preset, "-crf", str(cfg.crf),
        "-pix_fmt", "yuv420p", "-movflags", "+faststart",
        "-y", str(out_path),
    ]
    subprocess.run(cmd, cwd=work_dir, check=True, capture_output=True)
