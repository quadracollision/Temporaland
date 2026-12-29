"""Validate control values and constrain file access to studio folders."""
import math
import os
from pathlib import Path


def number(value, low, high, integer=False):
    result = float(value)
    if not math.isfinite(result) or not low <= result <= high:
        raise ValueError(f"Choose a value between {low} and {high}.")
    if integer and result != int(result):
        raise ValueError("Choose a whole number.")
    return int(result) if integer else result


def studio_path(value, suffixes=None):
    home = Path(os.environ.get("TEMPORAMAN_MOBILE_HOME", "/srv/audacity-studio")).resolve()
    path = (home / value).resolve()
    if not path.is_relative_to(home) or any(part.startswith(".") for part in path.relative_to(home).parts):
        raise ValueError("Choose a file in a studio folder.")
    if suffixes and path.suffix.lower() not in suffixes:
        raise ValueError("Choose a supported file format.")
    return path
