"""Interpret the Length field shared by playback and patch settings."""

import math


def parse_length(value):
    if isinstance(value, str) and value.strip().casefold() == "full":
        return None
    try:
        seconds = float(value)
    except (TypeError, ValueError):
        seconds = -1
    if not math.isfinite(seconds) or seconds < 0:
        raise ValueError("Enter a length in seconds or type full.")
    return seconds


def saved_length(value):
    seconds = parse_length(value)
    return "full" if seconds is None else seconds
