"""Musical note and chord definitions used by FigSynth2."""

import math

KEY_NOTES = {
    "z": 48, "s": 49, "x": 50, "d": 51, "c": 52, "v": 53, "g": 54,
    "b": 55, "h": 56, "n": 57, "j": 58, "m": 59, ",": 60,
    "q": 60, "2": 61, "w": 62, "3": 63, "e": 64, "r": 65, "5": 66,
    "t": 67, "6": 68, "y": 69, "7": 70, "u": 71, "i": 72,
}

NOTE_NAMES = ("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")

# Keep chord names and intervals stable for saved .fig patches.
CHORD_GROUPS = {
    "Triads and power chords": (
        ("Major", "maj", (0, 4, 7)),
        ("Minor", "m", (0, 3, 7)),
        ("Diminished", "dim", (0, 3, 6)),
        ("Augmented", "aug", (0, 4, 8)),
        ("Power", "5", (0, 7, 12)),
    ),
    "Suspended and added tones": (
        ("Sus 2", "sus2", (0, 2, 7)),
        ("Sus 4", "sus4", (0, 5, 7)),
        ("Sus 2/4", "sus2sus4", (0, 2, 5, 7)),
        ("7 sus 2", "7sus2", (0, 2, 7, 10)),
        ("7 sus 4", "7sus4", (0, 5, 7, 10)),
        ("9 sus 4", "9sus4", (0, 5, 7, 10, 14)),
        ("13 sus 4", "13sus4", (0, 5, 7, 10, 14, 21)),
        ("Add 9", "add9", (0, 4, 7, 14)),
        ("Minor add 9", "madd9", (0, 3, 7, 14)),
        ("Add 11", "add11", (0, 4, 7, 17)),
        ("Minor add 11", "madd11", (0, 3, 7, 17)),
        ("Add sharp 11", "add#11", (0, 4, 7, 18)),
        ("Add 13", "add13", (0, 4, 7, 21)),
        ("Minor add 13", "madd13", (0, 3, 7, 21)),
    ),
    "Sixths and sevenths": (
        ("Major 6", "6", (0, 4, 7, 9)),
        ("Minor 6", "m6", (0, 3, 7, 9)),
        ("6/9", "6/9", (0, 4, 7, 9, 14)),
        ("Minor 6/9", "m6/9", (0, 3, 7, 9, 14)),
        ("Major 7", "maj7", (0, 4, 7, 11)),
        ("Minor 7", "m7", (0, 3, 7, 10)),
        ("Dominant 7", "7", (0, 4, 7, 10)),
        ("Minor major 7", "m(maj7)", (0, 3, 7, 11)),
        ("Diminished 7", "dim7", (0, 3, 6, 9)),
        ("Half-diminished 7", "m7b5", (0, 3, 6, 10)),
        ("Augmented 7", "7#5", (0, 4, 8, 10)),
        ("Augmented major 7", "maj7#5", (0, 4, 8, 11)),
    ),
    "Ninths, elevenths and thirteenths": (
        ("Major 9", "maj9", (0, 4, 7, 11, 14)),
        ("Minor 9", "m9", (0, 3, 7, 10, 14)),
        ("Dominant 9", "9", (0, 4, 7, 10, 14)),
        ("Minor major 9", "m(maj9)", (0, 3, 7, 11, 14)),
        ("Half-diminished 9", "m9b5", (0, 3, 6, 10, 14)),
        ("Augmented 9", "9#5", (0, 4, 8, 10, 14)),
        ("Major 11", "maj11", (0, 4, 7, 11, 14, 17)),
        ("Minor 11", "m11", (0, 3, 7, 10, 14, 17)),
        ("Dominant 11", "11", (0, 4, 7, 10, 14, 17)),
        ("Minor major 11", "m(maj11)", (0, 3, 7, 11, 14, 17)),
        ("Major 13", "maj13", (0, 4, 7, 11, 14, 21)),
        ("Minor 13", "m13", (0, 3, 7, 10, 14, 21)),
        ("Dominant 13", "13", (0, 4, 7, 10, 14, 21)),
        ("Minor major 13", "m(maj13)", (0, 3, 7, 11, 14, 21)),
    ),
    "Altered and Lydian chords": (
        ("Dominant 7 flat 5", "7b5", (0, 4, 6, 10)),
        ("Dominant 7 flat 9", "7b9", (0, 4, 7, 10, 13)),
        ("Dominant 7 sharp 9", "7#9", (0, 4, 7, 10, 15)),
        ("Dominant 7 sharp 11", "7#11", (0, 4, 7, 10, 18)),
        ("Dominant 7 flat 13", "7b13", (0, 4, 7, 10, 20)),
        ("Dominant 7 sharp 5 flat 9", "7#5b9", (0, 4, 8, 10, 13)),
        ("Dominant 7 sharp 5 sharp 9", "7#5#9", (0, 4, 8, 10, 15)),
        ("Dominant 7 flat 5 flat 9", "7b5b9", (0, 4, 6, 10, 13)),
        ("Dominant 7 flat 5 sharp 9", "7b5#9", (0, 4, 6, 10, 15)),
        ("Dominant 7 flat 9 sharp 11", "7b9#11", (0, 4, 7, 10, 13, 18)),
        ("Dominant 9 flat 5", "9b5", (0, 4, 6, 10, 14)),
        ("Dominant 9 sharp 11", "9#11", (0, 4, 7, 10, 14, 18)),
        ("Dominant 13 flat 9", "13b9", (0, 4, 7, 10, 13, 21)),
        ("Dominant 13 sharp 11", "13#11", (0, 4, 7, 10, 14, 18, 21)),
        ("Major 7 flat 5", "maj7b5", (0, 4, 6, 11)),
        ("Major 7 sharp 11", "maj7#11", (0, 4, 7, 11, 18)),
        ("Major 9 sharp 11", "maj9#11", (0, 4, 7, 11, 14, 18)),
        ("Major 13 sharp 11", "maj13#11", (0, 4, 7, 11, 14, 18, 21)),
    ),
    "Fourth and fifth stacks": (
        ("Quartal", "", (0, 5, 10, 15)),
        ("Quintal", "", (0, 7, 14, 21)),
    ),
}

CHORDS = {
    name: intervals
    for group in CHORD_GROUPS.values()
    for name, _, intervals in group
}

ARP_DIVISIONS = ("1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T")
ARP_BEATS = dict(zip(ARP_DIVISIONS, (1, .5, .25, .125, 1 / 3, 1 / 6)))
ARP_TEMPO_RANGE = (15, 600)


def arp_tempo(value):
    try:
        bpm = float(value)
    except (TypeError, ValueError):
        return 120.0
    if not math.isfinite(bpm):
        return 120.0
    low, high = ARP_TEMPO_RANGE
    return float(max(low, min(high, bpm)))


def arp_step_seconds(bpm, division):
    return 60 * ARP_BEATS.get(division, .5) / arp_tempo(bpm)


def arp_bpm_for_length(steps, division, seconds):
    if not steps:
        raise ValueError("Set the arpeggio note order first.")
    if seconds is None or seconds <= 0:
        raise ValueError("Enter a positive Length in seconds to fit the arpeggio.")
    bpm = 60 * ARP_BEATS.get(division, .5) * steps / seconds
    low, high = ARP_TEMPO_RANGE
    if not low <= bpm <= high:
        raise ValueError(f"That would take {bpm:.1f} BPM. Change the step division or Length to fit {low}–{high} BPM.")
    return bpm


def saved_arp_timing(settings):
    if "arp_bpm" in settings:
        division = settings.get("arp_division")
        return arp_tempo(settings["arp_bpm"]), division if division in ARP_DIVISIONS else "1/8"
    try:
        step = float(settings.get("arp_step", .25))
    except (TypeError, ValueError):
        step = .25
    step = max(.05, min(2.0, step)) if math.isfinite(step) else .25
    return 30 / step, "1/8"


def note_name(midi):
    return f"{NOTE_NAMES[midi % 12]}{midi // 12 - 1}"


def notes_label(notes):
    return " + ".join(note_name(int(round(note))) for note in notes)
