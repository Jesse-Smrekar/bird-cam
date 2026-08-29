"""Bird / not-bird verdict for a received clip.

This is the half of the problem the microcontroller cannot do. The camera only
answers "did something change near the perch?"; everything that separates a
bird from a squirrel, a cat, or someone refilling the feeder happens here.
"""
import logging

log = logging.getLogger("birdcam.classify")

# COCO class index for "bird".
BIRD_CLASS = 14

_model = None


def _get_model(cfg):
    global _model
    if _model is None:
        from ultralytics import YOLO
        log.info("loading model %s", cfg.model)
        _model = YOLO(cfg.model)
    return _model


def sample(paths: list, n: int) -> list:
    """Evenly spaced frames across the clip."""
    if len(paths) <= n:
        return list(paths)
    step = len(paths) / n
    return [paths[int(i * step)] for i in range(n)]


def classify(paths: list, cfg) -> tuple[float, dict]:
    """Returns (best bird confidence, {class_name: best confidence}).

    Every detected class is reported, not just birds: when something keeps
    triggering the camera, seeing what the model thought it was is the fastest
    route to a fix.
    """
    model = _get_model(cfg)
    frames = sample(paths, cfg.sample_frames)

    results = model.predict(
        [str(p) for p in frames],
        imgsz=cfg.imgsz,
        conf=cfg.confidence,
        verbose=False,
    )

    best_bird = 0.0
    seen: dict[str, float] = {}
    for r in results:
        names = r.names
        for box in r.boxes:
            cls = int(box.cls)
            conf = float(box.conf)
            label = names.get(cls, str(cls))
            seen[label] = max(seen.get(label, 0.0), conf)
            if cls == BIRD_CLASS:
                best_bird = max(best_bird, conf)

    return best_bird, seen
