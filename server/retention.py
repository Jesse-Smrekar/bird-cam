"""Delete clips older than the retention window and prune empty day folders.

Rejected clips were already hard-deleted at ingest, so this only ever touches
kept bird clips.
"""
import logging
import time

import config

logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s: %(message)s")
log = logging.getLogger("birdcam.retention")


def main() -> None:
    cfg = config.load()
    cutoff = time.time() - cfg.retention_days * 86400
    root = cfg.library_root
    if not root.is_dir():
        log.warning("library root %s does not exist", root)
        return

    removed = 0
    for path in root.rglob("*.mp4"):
        try:
            if path.stat().st_mtime < cutoff:
                path.unlink()
                removed += 1
        except OSError as e:
            log.warning("could not remove %s: %s", path, e)

    pruned = 0
    for day in sorted(root.iterdir(), reverse=True):
        if day.is_dir() and not any(day.iterdir()):
            try:
                day.rmdir()
                pruned += 1
            except OSError:
                pass

    log.info("removed %d clips older than %d days, pruned %d empty folders",
             removed, cfg.retention_days, pruned)


if __name__ == "__main__":
    main()
