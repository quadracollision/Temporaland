# Shared sample transfers

`sample_share.py` is the Python/native-desktop transfer client. `sample_share.c`
launches it from C apps; `tape_send.c` wraps TempTape's sender. Native app IDs,
empty-slot checks and retained audio files preserve existing transfer behavior.

TempTape owns the inbox/project schema and placement dialog in
`apps/temptape`. Runtime sockets, imported audio and exported files live in the
studio home/runtime directories, not here.
