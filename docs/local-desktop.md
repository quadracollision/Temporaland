# Local desktop in one window (Linux)

`./temporaland` opens a launcher with **Open local desktop**, **Connect**, and
**Host your own workspace** options. The local desktop opens inside one resizable
native window. Xephyr supplies the nested display; Openbox and tint2 supply the same
style of desktop/taskbar used by the hosted workspace. The custom programs run
on your own computer, inside that window. No website login, VNC connection,
remote machine, container or virtual machine is required.

## Set up once

Ubuntu 24.04 / Linux Mint 22 and compatible Debian-based desktops:

```sh
./deploy/install-local.sh --dependencies   # system packages; asks sudo
./deploy/install-local.sh                  # build the custom apps
./temporaland
```

The base setup includes Audacity, a file manager, notepad and archive tools.
The dependency step also installs Hydrogen, Pure Data, eSpeak and yt-dlp. The build step installs the pinned SunVox, Shuriken, patched Hydrogen/OpenRB and Piper speech engines under `build/local-deps`; Applications uses the same native icon folder as the hosted desktop. No system account, nginx, VNC or background service is created
by the local installer. Core synthesis/editing works offline after installation;
the online downloaders still need internet when you use them.

Choose **Open local desktop**; it starts with Applications open. The taskbar and right-click desktop
menu open the programs. Move, minimize and resize app windows inside the outer
window as on a normal desktop. Resize the outer window to resize the desktop.
Xephyr's Ctrl+Shift shortcut releases/toggles its keyboard grab when needed.
Close and save your work in the apps before closing the outer workspace window.

## Files, audio and inputs

Files default to `~/.local/share/temporaland/`, with imports, exports, projects,
logs and a private application home. `./temporaland where` prints the exact path.
Your original HOME and desktop preferences are not changed. In the nested file
browser, **Computer** links to your ordinary home folder; **Imports**,
**Exports** and **Projects** open the workspace directories.

```sh
./temporaland --data-dir /path/to/my-workspace
./temporaland --data-dir /path/to/my-workspace desktop --size 1440x900 --app figsynth2
./temporaland --data-dir /path/to/my-workspace launch temporacid
./temporaland doctor
```

Audio goes straight to your computer's default PulseAudio/PipeWire output.
There is no Listen button or browser audio bridge in local mode. Recording
sources are your local interfaces/microphones. The existing sample transfers,
FigSynth backing-app controls and TempTape inbox use private local Unix sockets
and launcher helpers. They do not contact the hosted service.

Audacity's supplied Nyquist tools are copied into the private workspace user
plug-in folders. Enable them in Audacity's plug-in manager if needed. Its
Send-to-Tape handoff is watched by the desktop process, without systemd.
Third-party programs use the same pinned sources and patches as the hosted workspace. Their local builds and speech voices remain inside the checkout.

## Optional hosting

### Connect to an existing workspace

Enter its address in the launcher and click **Connect**, or run:

```sh
./temporaland connect https://your-workspace/temporaman/
```

Chrome or Chromium opens the existing site in an application-style window.
The normal workspace login and shared audio/input controls remain available.
Each address has its own persistent browser profile under the local data folder;
passwords are not stored in the launcher configuration. Use the startup chooser or the command above to connect.

### Host your own

The source also retains the existing hosted browser workspace installer. On an
Ubuntu 24.04 host with an HTTPS website configured:

```sh
sudo ./temporaland host --url https://your-site/temporaman/
```

See [workspace operation](workspace.md) for nginx and server setup. This is an
explicit administrator installation into the existing `/srv/audacity-studio`
layout; starting the local window never enables hosting or opens network ports.
Local profiles remain separate from the server installation. Copy projects you
want to move between them. The startup chooser has hosting instructions.

## Developer checks

```sh
./scripts/validate-repository.sh
make all check-native
./scripts/test-local-desktop.sh
```

`tests/integration/local_desktop_window.py` exercises the complete nested
window, four custom programs and local transfers. Run it under a private parent
Xvfb with PulseAudio available; use a disposable HOME/XDG runtime and a private
null audio sink. It never needs the public website or a live studio session.
