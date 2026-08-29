"""Incremental parser for the camera's upload stream.

Wire format, repeated per frame:
    b"BCF1" | uint32 le jpeg_len | uint32 le t_ms_relative | jpeg bytes

uvicorn de-chunks the HTTP body for us, so this only ever sees the reassembled
payload. Frames are written to disk as they arrive rather than held in memory.
"""
import struct
from pathlib import Path

MAGIC = b"BCF1"
HEADER = struct.Struct("<4sII")


class ProtocolError(Exception):
    pass


class FrameParser:
    def __init__(self, out_dir: Path, max_frame_bytes: int, max_clip_bytes: int):
        self.out_dir = out_dir
        self.max_frame_bytes = max_frame_bytes
        self.max_clip_bytes = max_clip_bytes
        self._buf = bytearray()
        self.paths: list[Path] = []
        self.timestamps: list[int] = []
        self.total_bytes = 0

    def feed(self, chunk: bytes) -> None:
        self._buf += chunk
        while True:
            if len(self._buf) < HEADER.size:
                return

            magic, length, t_ms = HEADER.unpack_from(self._buf, 0)
            if magic != MAGIC:
                raise ProtocolError(f"bad frame magic {magic!r} after {len(self.paths)} frames")
            if length == 0 or length > self.max_frame_bytes:
                raise ProtocolError(f"implausible frame length {length}")

            total = HEADER.size + length
            if len(self._buf) < total:
                return  # frame still in flight

            jpeg = bytes(self._buf[HEADER.size:total])
            del self._buf[:total]

            self.total_bytes += length
            if self.total_bytes > self.max_clip_bytes:
                raise ProtocolError("clip exceeded max_clip_bytes")

            path = self.out_dir / f"{len(self.paths):06d}.jpg"
            path.write_bytes(jpeg)
            self.paths.append(path)
            self.timestamps.append(t_ms)

    def finish(self) -> int:
        """Returns bytes of trailing partial frame, if the stream was cut off."""
        return len(self._buf)

    @property
    def duration_s(self) -> float:
        if len(self.timestamps) < 2:
            return 0.0
        return (self.timestamps[-1] - self.timestamps[0]) / 1000.0
