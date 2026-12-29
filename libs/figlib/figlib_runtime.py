"""Find the shared FigLib engine in a checkout or installed workspace."""
import os
from pathlib import Path
FIGLIB_RELEASE = "FigLib54"


def figlib_source(root=None):
    override = os.environ.get("TEMPORAMAN_FIGLIB_SRC") or os.environ.get("JOJOBEANS_FIGLIB_SRC")
    root = Path(root) if root is not None else Path(__file__).resolve().parent
    if override:
        candidates = [Path(override).expanduser()]
    else:
        candidates = [root / "src", root / "figlib54/src", root / "figlib53/src", root / "figlib52/src"]
        for parent in (root, *root.parents):
            if (parent / "temporaland.toml").is_file():
                candidates.append(parent / "libs/figlib/src")
                break
        candidates.append(Path("/usr/local/share/temporaman/figlib-sampler/figlib54/src"))
    for directory in candidates:
        if (directory / "pySynth/routing.py").is_file():
            return str(directory.resolve())
    raise ImportError("FigLib source directory was not found: " + str(override or root))
