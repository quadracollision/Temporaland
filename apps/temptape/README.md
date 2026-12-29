# TempTape

A standalone Python/GTK timeline editor.

```bash
make run-temptape
# or: python3 apps/temptape/main.py
```

- `tape_editor.py`: main window and timeline interaction.
- `tape_project.py`: project data, edits and file inbox.
- `tape_audio.py`: shared playback and recording transport.
- `tape_automation.py`: render stages and caching.
- `tape_clip_fx.py`, `tape_fx_*`, `tape_effect_*`: slice effect cards and curves.
- `tape_multiselect.py`: aligned clip and track groups.
- `tape_send.py`, `tape_destination.py`: incoming transfer CLI and placement UI.

FigLib is loaded from `libs/figlib`, not from another application's directory.
See [timeline automation](../../docs/temptape-automation.md) and
[workspace operation](../../docs/workspace.md).
