# FM338 desktop source snapshot

Imported from https://github.com/quadracollision/fm338/tree/desktop
on 2026-12-22.

- Branch: `desktop`
- Commit: `1969b9db306d2cc161d45436685ef72d476166af`
- Desktop entry point: `desktop/main.c`
- Desktop build script: `desktop/build.sh`

Pinned dependencies are included as source:

- `firmware/engines`: hugelton/Felucca-Engines,
  commit `9a304aac5b2c29b14f38b8c7777f2dea5531bb92`.
- `firmware/bsp`: hugelton/felucca-bsp,
  commit `34a15b91507691be3cec026fb39f41b902e8379a`.

This folder is a source snapshot without nested Git metadata. Upstream licenses
and notices are retained. See `README.md`, `BUILDING.md`, and `LICENSING.md`.

## Temporaman integration

Open **Applications → FM338**. Its current project and key mappings are saved
in `~/projects/FM338/` in the shared environment. The application launcher
reopens or focuses one shared instance. The main installer builds the native
Linux executable using `sh desktop/build.sh`.

Local desktop changes remove the attribution from the window title and add
direct rack/instrument/effect control hit regions, fader and knob dragging,
drum-grid editing, and song-cell editing. Upstream licensing notices remain
in the source. Mouse regressions run as part of `--smoke-test`.

The desktop window now shows only the canonical FM338 display, with no sidebar,
encoder wrapper, or onscreen piano. Its default size is 480×480 and it remains
resizable. The musical keyboard and saved keymap loading are retained; the
number row provides Step/Sound/Envelope and section navigation as documented in
README.md. Old unmodified default keymaps migrate automatically. Esc returns to
Rack. Desktop mouse hit regions use the existing artwork.

The optional To Tape footer button and Ctrl+T launch a separate native export
dialog only while TempTape is open. `desktop/tape_render.c` renders unsaved
snapshots with the existing engine, while `desktop/tape_export.py` uses the shared
TempTape track picker and atomic file handoff. The desktop-only stem mask leaves
other machines running as PCF trigger sources. The installer includes the dialog;
no Python or GTK runtime is added to the main C application.
