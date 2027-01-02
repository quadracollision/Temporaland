#!/usr/bin/python3
"""Open the native application chooser inside the local desktop."""
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'libs/runtime'))
from local_workspace import Workspace
from local_desktop_ui import applications
if __name__ == '__main__':
    applications(Workspace())
