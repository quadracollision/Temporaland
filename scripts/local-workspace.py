#!/usr/bin/python3
"""Temporaland's local desktop entry point."""
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'libs/runtime'))
from local_workspace import main
if __name__ == '__main__':
    raise SystemExit(main())
