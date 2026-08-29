"""Build a canned upload stream so the server can be tested without hardware.

    python tools/make_test_clip.py clip.bin              # synthetic frames
    python tools/make_test_clip.py clip.bin --from-dir d # your own JPEGs
"""
import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HEADER = struct.Struct("<4sII")


def synth(out_dir: Path, count: int) -> None:
    subprocess.run([
        "ffmpeg", "-hide_banner", "-loglevel", "error",
        "-f", "lavfi", "-i", f"testsrc=size=640x480:rate=10",
        "-frames:v", str(count), str(out_dir / "%06d.jpg"),
    ], check=True)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("output")
    ap.add_argument("--from-dir", help="directory of .jpg frames to use instead of synthetic ones")
    ap.add_argument("--count", type=int, default=100)
    ap.add_argument("--fps", type=float, default=10.0)
    args = ap.parse_args()

    with tempfile.TemporaryDirectory() as td:
        if args.from_dir:
            frames = sorted(Path(args.from_dir).glob("*.jpg"))
        else:
            synth(Path(td), args.count)
            frames = sorted(Path(td).glob("*.jpg"))

        if not frames:
            print("no frames found", file=sys.stderr)
            return 1

        step_ms = int(1000 / args.fps)
        with open(args.output, "wb") as fh:
            for i, path in enumerate(frames):
                jpeg = path.read_bytes()
                fh.write(HEADER.pack(b"BCF1", len(jpeg), i * step_ms))
                fh.write(jpeg)

    size = Path(args.output).stat().st_size
    print(f"wrote {args.output}: {len(frames)} frames, {size / 1024:.0f} KB")
    print("\nSend it with:\n"
          f"  curl -s -X POST http://PI_HOST:8080/ingest \\n"
          f"    -H 'X-Auth-Token: YOUR_TOKEN' -H 'X-Cam-Id: test' \\n"
          f"    -H 'Content-Type: application/x-bird-frames' \\n"
          f"    --data-binary @{args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
