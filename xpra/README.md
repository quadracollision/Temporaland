# Temporaman shared music workspace

Temporaman runs native music applications on one shared Linux desktop. noVNC
carries the desktop and controls; PulseAudio playback is streamed to connected
visitors. Browser microphone/interface input and MIDI are separate inputs.
The authenticated workspace is `/temporaman/shrine.html`.

## Install on Ubuntu 24.04

```bash
sudo env STUDIO_URL=https://studio.example.com/temporaman/ ./xpra/install-lightweight-studio.sh
```

The installer builds the custom native applications and installs the desktop,
audio helpers, app launchers, systemd units and nginx snippets. Downloads of
third-party software are pinned and checked where specified by the installer.
A password is generated in `/etc/audacity-studio/password`; existing passwords
are retained. Source code contains no deployed passwords or browser profiles.

Configure a valid HTTPS nginx server for your domain and include:

```nginx
include /etc/nginx/snippets/temporaman.conf;
```

Then run `sudo nginx -t` and reload nginx. The installer leaves other virtual
hosts and certificate management to the server operator. The public URL is
stored in `/etc/audacity-studio/url`. Secure session cookies and browser input
require HTTPS. After configuring the public entry:

```bash
sudo ./xpra/verify-lightweight-studio.sh
sudo /usr/local/sbin/audacity-studio-password
```

## Desktop and audio

The compact desktop bar contains Audacity, Applications, Files and transfer
arrows. Applications includes TempTape, TempSamp, TemporAcid, FigSynth2, FM338,
Hydrogen, OpenRB-338, SunVox, Shuriken, Pure Data, Vintage Obscura, the downloader,
Speech and Notepad. Browser-based external shortcuts appear when Chrome is
installed separately. Closing a native app releases its process; its launcher
remains available to reopen it.

Listen plays the shared environment. If the browser blocks autoplay, click
Listen once. Audacity's playback device should be the studio PulseAudio sink.
Input connects a microphone, mixer or USB interface on the visitor's computer.
In Audacity, rescan audio devices, then select the named recording input. Keep
the originating browser tab connected while recording. Input is independent
of shared playback. MIDI uses the corresponding browser connection control.

The browser toolbar and chat adapt to phones. Fullscreen can show the entire
Linux desktop or focus an active window, with fit/zoom and touch pointer modes.
The native applications and ordinary desktop remain available.

## Files and sample handoff

The shared home is `/srv/audacity-studio`. Imports, exports and projects persist
in its `imports`, `exports` and `projects` folders. Files opens PCManFM at home.
The browser upload arrow accepts local files; the download arrow saves a
selected shared file to the visitor's own computer.

Sample handoff connects TempTape, TempSamp, TemporAcid and FigSynth2 through
retained audio files. Incoming samples use empty pads/channels and do not
silently overwrite occupied ones. TempTape's clip context menu sends the
selected slice, including its local processing, to another app. FigSynth2's
Send to… menu lists destinations. Native waveform menus provide sample sends.

Send to Tape controls appear while TempTape is open. Choose a destination
track and Append to track or At cursor. Existing clips stay in place. Aligned
stems keep their timing; TemporAcid pages arrive as separate sequential clips.
FM338 exports sequences, patterns and individual machine stems. OpenRB-338
also offers machine stems, and Hydrogen includes a Tape export integration.
Audacity's Send to Tape tool is described in `../docs/audacity-send-to-tape.md`.

## TempTape

TempTape supports waveform/range editing, adjustable snap through 1/256,
scroll-wheel zoom, visible overflow scrollbars, and Space for play/stop.
Ctrl-click track names or clips to build a group; Shift-click track names
selects a track range. Copy/paste and dragging preserve relative timing and
track spacing. Ctrl+I splits and Ctrl+J joins. Undo restores edits.

Right-click a slice to add or edit FX. Effect cards contain knobs/encoders,
dropdowns and enable checkboxes. Each numeric control has a Modulate… graph;
Effect amount automates the whole effect. Multiple effects can be reordered,
collapsed or bypassed. Smooth and instant curves stay local to the slice and
survive copy, trim, split and project saves. Track automation lanes can also
be collapsed and edited. See `../docs/temptape-automation.md`.

Playback renders enabled processing before starting. Cached unchanged stages
are reused between playback, sample transfer and export. Press Space again
while preparing playback to cancel starting it after the render.

## TempSamp, TemporAcid and FigSynth2

TempSamp supplies sample pads, chopping, Hydrogen-kit imports, pad groups,
a granular piano roll and modulation. Multiple imported files fill separate
pads. Its Sample view is the default; alternate front panels remain available.

TemporAcid is a small two-channel sample/oscillator sequencer with per-step
slides, accents, sample end modes, slice assignments and FX. Pages can have
1–16 steps, be copied, deleted or rearranged, and loop individually. It restores
the last session, including unsaved edits, both channels, slices, effects and
automation. Waveform labels identify S01, S02, etc.

Right-click its waveform for Clean Sample. This per-channel option defaults
off, preserving the usual 303 character. Clean mode bypasses automatic 303
colouring and mono conversion while keeping FigLib effect racks available.
Tape/Acid transfers use floating-point WAVs, and high-precision source audio
survives project saves. A neutral C2 / FULL round trip preserves the sample
values; intentional pitch, timing and FX edits still change the sound.

FigSynth2 exposes the FigLib54 engine, editable oscillators, sample chops,
chords, custom chords and ordered arpeggios. In custom-chord arpeggio mode,
click piano keys directly in the desired order; repeats are allowed. Its FX
rack and knob assignments remain available. Save patches as `.fig` or export
with the Pure Data companion library. The top Send to… menu includes TempTape.

OpenRB-338 keeps its stock sounds and supports generated FigLib drum kits and
sample sources for its 303s. Its Mods → FigLib Kit editor owns that integration;
the normal FigSynth2 editor remains separate.

## Other tools

Vintage Obscura caches encountered subreddit/link metadata in SQLite and
supports flair browsing, full-track playback, shuffle and continuous play.
Its saved audio goes to `~/vintage_obscura`. The separate yt-dlp downloader
supports optional start/end times and keeps whole-track downloads available.
Speech uses eSpeak NG or Piper with preview and WAV output. Pure Data and its
patch folder are available from Applications.

## Operations and validation

```bash
systemctl status audacity-studio audacity-studio-apps audacity-studio-collab
journalctl -u audacity-studio -f
./scripts/validate-repository.sh
make -C jojobeans check
sh fm338-desktop/desktop/build.sh
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy fm338-desktop/build/fm338/desktop/fm338 --smoke-test
```

Projects and audio belong to the shared studio account. Cookies, passwords,
chat databases, uploads, browser profiles and session backups are runtime data,
not release sources. The installer does not install the retired FM-1 emulator,
WebSynth, Tiny-LV2, Helio, Chipwave, Giada or Koala launchers.
