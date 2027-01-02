# Temporaland

A Linux music workspace with two modes: a complete local desktop inside one
native window, or an optional shared desktop accessed through a browser.

## Run the local desktop

```bash
./deploy/install-local.sh --dependencies
./deploy/install-local.sh
./temporaland
```

Choose **Open local desktop** to open the Linux desktop, taskbar and apps inside a resizable window, using
your computer's audio devices and a private local workspace folder. No remote
server or website login is required. See [local desktop setup](docs/local-desktop.md).
The setup includes the third-party applications and restores the same native Applications folder and taskbar as the hosted desktop. Hosting remains optional; the server instructions below still apply.

The same launcher offers **Connect** for an existing workspace (Chrome/Chromium
application window) and self-hosting instructions. You can also use
`./temporaland connect https://your-workspace/temporaman/` or install your own
host with `sudo ./temporaland host --url https://your-site/temporaman/`.

## Where the code lives

```text
apps/                 Individual programs
  temptape/           Python/GTK timeline editor
  tempsamp/           C/SDL sample pads and piano roll
  temporacid/         C/SDL sample/oscillator sequencer
  figsynth2/          Python/Tk instrument and patch editor
  fm338/              Vendored native FM338 desktop
  downloader/         yt-dlp desktop frontend
  vintage-obscura/    Cached track browser
  speech/             eSpeak/Piper frontend

libs/                 Code shared by programs
  figlib/             One canonical FigLib engine, presets and parameter metadata
  native-common/      C sample engine, codecs, UI helpers and Cython FX bridge
  sample-transfer/    Python/C sample and Tape handoff helpers
  runtime/            Source and installed path resolution

web/                  Login, chat, browser audio/MIDI and mobile controls
services/             Server-side web, collaboration, desktop, MIDI and mobile helpers
integrations/         Audacity, Hydrogen, OpenRB-338 and Pure Data integrations
deploy/               Installer, nginx, systemd, desktop icons and launchers
tests/                Native, Python and desktop integration tests
docs/                 Usage, architecture and release documentation
build-support/        Shared native build rules
```

Start with an app's `README.md` or `main.py`. C app entry points are
`apps/tempsamp/main.c` and `apps/temporacid/acid_ui.c`. TempTape's main window is
`apps/temptape/tape_editor.py`. Shared code has one implementation under `libs/`;
applications consume it instead of keeping private copies.

## Build individual programs

Ubuntu native build dependencies include `build-essential`, `pkg-config`,
`libsdl2-dev`, `python3-dev`, `cython3`, NumPy and SciPy. Python UIs additionally
need Tk or GTK/PyGObject; FM338's asset generator uses Pillow. The Pure Data
companion requires `puredata-dev`. Java-backed effects need a JDK.

```bash
make                         # TempSamp and TemporAcid
make run-tempsamp
make run-temporacid
make run-temptape
make run-figsynth2
make fm338
```

You can also build each C app with `make -C apps/tempsamp` or
`make -C apps/temporacid`. Generated native executables and objects go under
`build/`. FM338 retains its upstream `apps/fm338/build/` output directory.

## Install the shared workspace

On an Ubuntu 24.04 server:

```bash
sudo env STUDIO_URL=https://studio.example.com/temporaman/ ./deploy/install.sh
```

Include `/etc/nginx/snippets/temporaman.conf` in the site's HTTPS nginx server
block and reload nginx. Certificates and other virtual hosts are managed
separately. Passwords are generated or retained outside the repository.
See [workspace operation](docs/workspace.md) and [architecture](docs/architecture.md).

The source reorganization does not move installed applications or user data.
Existing launchers, service names and `/srv/audacity-studio` projects remain
compatible. Historical executable names such as `jojobeans` are retained only
at installed interfaces; the source application is `apps/tempsamp`.

## Validate

```bash
./scripts/validate-repository.sh
make check-native
make fm338
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy apps/fm338/build/fm338/desktop/fm338 --smoke-test
./scripts/test-native-ui.sh
python3 deploy/stage-assets.py       # Check installer source paths without root
./scripts/build-release.sh
```

Tests use disposable files and sessions. Browser profiles, passwords, chat
history, uploaded audio and session backups are runtime data and stay out of
Git. Third-party source licenses and notices remain with their components.
The older Kasm proof of concept is retained under `deploy/kasm/`.
