#!/usr/bin/python3
"""Queue a WAV for TempTape, then open or focus it on the shared desktop."""
import argparse
import os
from fractions import Fraction
from pathlib import Path
import subprocess
import sys

from tape_project import editor_cursor, editor_is_open, send_files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav", nargs="?")
    parser.add_argument("--stems", nargs="+", metavar="WAV")
    parser.add_argument("--sequence", nargs="+", metavar="WAV")
    parser.add_argument("--page-beats", help="Comma-separated beat counts for sequential clips")
    parser.add_argument("--name")
    parser.add_argument("--bpm", type=int)
    parser.add_argument("--beats", type=Fraction)
    parser.add_argument("--queue-only", action="store_true")
    parser.add_argument("--focus-if-open", action="store_true")
    parser.add_argument("--at-cursor", action="store_true", help="Place audio at the live TempTape cursor")
    parser.add_argument("--track", type=int, help="Append to this track number (stems use consecutive tracks)")
    args = parser.parse_args()
    if sum(bool(value) for value in (args.wav, args.stems, args.sequence)) != 1:
        parser.error("Choose a WAV, --stems, or --sequence")
    try:
        sources = args.stems or args.sequence or [args.wav]
        page_beats = [Fraction(value) for value in args.page_beats.split(",")] if args.page_beats else None
        if bool(args.sequence) != bool(page_beats):
            parser.error("--sequence requires --page-beats")
        destinations = None
        insert_tick = editor_cursor() if args.at_cursor and (args.track is not None or args.queue_only) else None
        if args.track is not None:
            if args.track < 1:
                parser.error("Track numbers start at 1")
            destinations = list(range(args.track - 1, args.track - 1 + (1 if args.sequence else len(sources))))
        elif not args.queue_only:
            from tape_destination import choose_tracks
            placement = choose_tracks(sources[:1] if args.sequence else sources, args.name,
                                      with_position=True, at_cursor=args.at_cursor)
            if placement is None:
                return 0
            destinations, insert_tick = placement
        send_files(sources, args.name, args.bpm, args.beats, stems=bool(args.stems),
                   append_tracks=destinations, sequence_beats=page_beats, insert_tick=insert_tick)
    except (OSError, ValueError, EOFError) as error:
        parser.exit(1, f"Could not send to TempTape: {error}\n")
    launch = not args.queue_only and (not args.focus_if_open or editor_is_open())
    launcher = os.environ.get("TEMPORATAPE_LAUNCHER", "/usr/local/libexec/audacity-studio-open-app")
    if launch and Path(launcher).is_file():
        subprocess.Popen([launcher, "tape"],
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL, start_new_session=True)


if __name__ == "__main__":
    sys.exit(main())
