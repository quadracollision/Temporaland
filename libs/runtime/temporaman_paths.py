"""Resolve development paths without changing installed studio locations."""
from pathlib import Path
import sys


def repository_root(anchor):
    path = Path(anchor).resolve()
    for parent in (path, *path.parents):
        if (parent / "temporaland.toml").is_file():
            return parent
    return None


def configure(anchor, apps=()):
    root = repository_root(anchor)
    if root:
        paths = [root / "libs/runtime", root / "libs/figlib", root / "libs/figlib/src",
                 root / "libs/sample-transfer", root / "services/mobile"]
        paths.extend(root / "apps" / app for app in apps)
    else:
        base = Path(__file__).resolve().parent
        paths = [base, base / "figlib-sampler/figlib54", base / "figlib-sampler/figlib54/src",
                 base / "figlib-sampler"]
    for directory in reversed(paths):
        value = str(directory)
        if value not in sys.path:
            sys.path.insert(0, value)
    return root
