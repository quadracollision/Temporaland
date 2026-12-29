# TemporAcid

A standalone C/SDL sample and oscillator sequencer. UI code starts in
`acid_ui.c`; synthesis is in `acid.c` and optional clean stereo playback in
`acid_clean.c`. Project encoding is in `project.c`, file work in `acid_media.c`,
FX integration in `acid_fx.c`, and recovery in `acid_session.c`.

```bash
make -C apps/temporacid
make run-temporacid
```

The app uses shared native audio/codec helpers and the FigLib bridge under
`libs/`. Its executable and generated oscillator bank are in
`build/temporacid/`. Existing `.tacid` files and installed paths are unchanged.
