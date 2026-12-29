# Shared workspace services

- `web/server.py`: login, file transfer and shared audio endpoints.
- `collaboration/server.py`: chat, presence and control handoff.
- `desktop/`: session startup, app launcher/API and active-window geometry.
- `midi/server.py`: browser MIDI connection.
- `mobile/server.py` and `mobile/mobile/`: authenticated adapters to native apps.

Installed entry points are mapped by `deploy/install.sh`. Systemd units are in
`deploy/systemd`; browser-side code is in `web`.
