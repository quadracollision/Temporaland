# Shared sample transfers

`sample_share.py` is the Python/native-desktop transfer client. `sample_share.c`
launches it from C apps; `tape_send.c` wraps TempTape's sender. Native app IDs,
empty-slot checks and retained audio files preserve existing transfer behavior.

TempTape owns the inbox/project schema and placement dialog in
`apps/temptape`. Runtime sockets, imported audio and exported files live in the
studio home/runtime directories, not here.

External applications with a rendered WAV can send it without another dialog:

```bash
temporaman-send-sample --file rendered.wav --target sampler --name "Hydrogen song" --direct
```

Use `--target acid` for TemporAcid. `--direct` requires an explicit file and
destination; it returns a failing exit code and an error on stderr if the
receiver cannot accept the audio. Existing `--source` interactive calls retain
their selection dialog.
