"""Select the same FigLib source tree for both Temporaman front ends."""

import os
from pathlib import Path

FIGLIB_RELEASE = "FigLib54"


def figlib_source(root):
    override = os.environ.get("TEMPORAMAN_FIGLIB_SRC") or os.environ.get("JOJOBEANS_FIGLIB_SRC")
    root = Path(root)
    candidates = (Path(override).expanduser(),) if override else (
        root / FIGLIB_RELEASE.lower() / "src",
        root / "figlib53" / "src",
        root / "figlib52" / "src",
    )
    for directory in candidates:
        if (directory / "pySynth" / "routing.py").is_file():
            return os.path.abspath(directory)
    if override:
        raise ImportError(f"FigLib source directory is invalid: {override}")
    raise ImportError(f"FigLib source directory not found in {root}")
