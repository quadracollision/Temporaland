"""Use the shared Temporaman chooser, with the local Tk dialogs as a fallback."""

import json
import os
from pathlib import Path
import subprocess
from tkinter import filedialog as tk_dialog


PICKER = Path(os.environ.get("TEMPORAMAN_FILE_PICKER", "/usr/local/libexec/temporaman-acid-picker"))


def shared_pick(**options):
    if not PICKER.is_file():
        return None
    groups = [
        (label, [item.removeprefix("*.") for item in (filters.split() if isinstance(filters, str) else filters)])
        for label, filters in options.get("filetypes", ())
    ]
    request = {
        "title": options.get("title", "Choose a file"),
        "directory": options.get("initialdir") or str(Path.home()),
        "patterns": (),
        "name": options.get("initialfile", ""),
        "extension": options.get("defaultextension", ""),
        "filetypes": groups or [("All files", ("*",))],
    }
    try:
        process = subprocess.run(
            ["/usr/bin/python3", str(PICKER), "--request", json.dumps(request)],
            stdout=subprocess.PIPE, check=True,
        )
        if process.stdout.endswith(b"\0") and process.stdout.count(b"\0") == 1:
            return os.fsdecode(process.stdout[:-1])
    except (OSError, subprocess.SubprocessError):
        pass
    return None


def askopenfilename(**options):
    result = shared_pick(**options)
    return tk_dialog.askopenfilename(**options) if result is None else result


def asksaveasfilename(**options):
    result = shared_pick(**options)
    return tk_dialog.asksaveasfilename(**options) if result is None else result
