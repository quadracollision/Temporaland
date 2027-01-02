# Source architecture

The optional local desktop entry point is `temporaland`, with session/process
management in `libs/runtime/local_workspace.py`. Applications uses the same
native PCManFM icon folder as the hosted desktop. Xephyr, Openbox and tint2 run a separate desktop
inside one host window; applications share a private local profile and IPC
helpers while using the computer's normal audio server. This mode does not
start the hosted web/collaboration/VNC services. See [local desktop](local-desktop.md).

The repository is a workspace of separate native applications and services.
Each application owns its interface and app-specific state. Libraries own
reusable audio, parameter and transfer code. Deployment files install these
components into the existing server layout.

## Applications and dependencies

- TempSamp and TemporAcid use `libs/native-common` and `libs/sample-transfer`.
  Their Cython bridge invokes `libs/figlib`; it does not import FigSynth's UI.
- TemporAcid's `.tacid` codec belongs to `apps/temporacid/project.c`. Shared
  binary primitives belong to `libs/native-common/binary_io.h`; the general
  WAV and sampler codecs no longer include TemporAcid headers.
- TempTape uses FigLib's shared parameter metadata and its own timeline,
  project, render-cache and effect-panel modules.
- FigSynth2 owns its Tk widgets, patch editor and performance workflow.
  `libs/figlib/src/pySynth/parameters.py` owns shared effect metadata. The
  FigSynth import facade preserves existing internal imports without copying
  the implementation.
- The Vintage browser reuses the downloader controller. Its browsing, caching
  and playback modules live together under `apps/vintage-obscura`.
- FM338 is a vendored source snapshot with upstream provenance and licenses.
  Its build layout remains self-contained.

## Source versus installed paths

`libs/runtime/temporaman_paths.py` locates the source workspace through
`temporaland.toml`. FigLib's locator supports a checkout, installed layout and
existing environment overrides. Python apps can run directly from this
checkout without requiring the retired `xpra/` directory.

The installer maps these logical directories onto existing locations such as
`/usr/local/share/temporaman/temporatape`, the FigSynth launcher path and the
native executable names. The installed `figlib-sampler.py` launcher is an alias
for the app's `main.py`; there is one engine under its installed `figlib54/`
folder. No deployed path migration is needed for this source change.

App-native sockets and retained audio files implement sample transfers.
TempTape owns its project/inbox format; `libs/sample-transfer` provides client
helpers for the other apps. Web endpoints and mobile native-control adapters
remain separate from the app interfaces.

## Build and validation

The root Makefile orchestrates app targets. `build-support/native.mk` compiles
shared objects once, tracks header dependencies and generates the Cython bridge.
Per-app Makefiles delegate to these targets. Outputs go under `build/`, with
FM338 retaining its upstream output directory.

`deploy/stage-assets.py` checks the source assets referenced by the installer
and can copy them into a disposable root for package/import checks. It performs
no package installation or service restarts. Native desktop tests use private
Xvfb displays and temporary homes instead of the live studio.
