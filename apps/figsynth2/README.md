# FigSynth2

This directory contains the complete local FigLib54 program plus a small
instrument front-end used by Temporaman and runnable on its own.

The main screen is intentionally short: make a synth sound or load a sample,
play it from the on-screen/computer keyboard, shape it with knobs, and save a
WAV to a location chosen in the standard file dialog. The Effects screen provides a searchable,
ordered, bypassable rack backed by FigLib's
`EFFECT_DISPATCH`. FigLib's genre presets, FX recipes, oscillators, routing,
modulation, CLI, scripting engine, IDE modules, examples, and documentation are
available under `figlib54/`. The `figlib52/` path remains available for older
launchers.

Computer keys use the usual two-row layout: `Z` through `M` and `Q` through `I`.
The octave selector transposes that keyboard. Open **Chord Library** to browse
chord families or search by name or symbol. After choosing a shape, click a
key to place it at that root. In **Custom Chord**, keyboard notes
toggle into or out of the selection, including notes retained across octave
changes. The latest auditioned selection is what **Export audio** writes as WAV or MP3.
Set the arpeggiator's **BPM** and **Step** division to control the timing.
Enter a positive **Length** and click **Fit to Length** to calculate the BPM
for one pass of the completed note order at the current step division.
Type **full** in **Length** to render the full sample slice and include delay
and reverb tails. Numeric lengths are in seconds, with **0** meaning zero.
For a sample break, load a sample and set **Start** and **End** around a hit.
Right-click the waveform, choose **Assign chop to key**, then click a piano key.
The chop remembers the current **Pitch** setting. Assign the same range at
different pitches or use different ranges. Right-click an assigned key to clear it. Choose
**Single note**, enable **Arpeggiator**, and click **Set note order**. Click the
assigned keys in sequence, repeating keys as needed, then play or export the
arpeggio. Save the patch to keep the order, source file references, chop
boundaries, and pitches.

Right-click any knob in **Shape the sample**, choose an enabled effect, then
choose one of its numeric parameters to assign it. Choose **Default** from the
same menu to restore the knob's normal function. Base Shape knobs update the
currently playing preview as they move.

Use **Save patch…** to store the current sound as a versioned `.fig` file.
**Load patch…** restores oscillators, the effect rack and parameters, Shape
values, effect assignments, trim and LFO settings, or the referenced sample.
Sample audio is referenced rather than embedded so patch files remain small.

## Cached keyboard performance

Open **Keyboard** to turn computer keys into instant, polyphonic sample triggers.
Set up a sound in Instrument/Effects, select a letter, enter notes such as
`C4 Eb4 G4`, and click **Render & assign**. Q can play that whole chord; separate
assignments such as Q = C4, W = Eb4 and E = G4 work too. **Use current notes**
copies the current Instrument notes/chord into the editor.

**Chord Library…** lets you choose a root and a chord. On Instrument, choosing
a library chord selects its notes with **Edit notes** enabled: click the piano
keys to add/remove notes. **Set note order** switches to arpeggio ordering.
On Keyboard, the library fills the Notes field, which you can also edit directly.

While this tab is selected and **Play assigned keys** is enabled, pressing an
assigned key plays its complete cached sound. Multiple keys overlap. Holding a
key does not repeat it; release and press again to retrigger. **Stop all** or
Escape silences the voices. Typing in fields leaves playback alone.

The sound and active effects are baked once at assignment time. Editing or
loading another instrument does not change existing keys. Assignments live in
memory for this session, with a 64 MB bank limit and up to 32 overlapping voices.
They are not embedded in `.fig` patch files. Return to Instrument for the usual
render-on-keypress controls.

### Recording a live take

In Keyboard, press **Record take**, play the assigned keys, then press
**Stop recording**. The take captures this keyboard mix internally, including
overlapping sounds and pauses; it does not record other desktop applications.
**Play take** auditions it. **Export take…** writes WAV or MP3, and **Send take
to…** sends it to TempTape, TempSamp or TemporAcid. The top export/send buttons
also use the recorded take while Keyboard is selected.

Capture and playback stream through files in small blocks, so long takes do
not accumulate in RAM. Leaving Keyboard finishes the current recording. Takes
remain available until the app closes; export a take to keep it.

### Playing alongside the other apps

Right-click **Play arpeggio**, **Play assigned keys**, **Play selected**, or
**Play take** for **TempTape**, **TemporAcid** and **TempSamp** playback controls.
Start a backing app there, then play FigSynth normally over the shared output.
TempTape plays from its cursor; TemporAcid offers sequence/page playback and
TempSamp offers pattern/song playback. Each submenu also has Stop. Play opens
the selected app if needed, and leaves an already-playing source running.
The usual left-click actions stay unchanged. Live takes capture the FigSynth
part, so they can be placed alongside the backing tracks afterward.

## Source layout

`main.py` is the executable entry point and application
coordinator. Reusable behavior lives in the `figsynth/` package:

- `audio_logic.py` handles rendering, PulseAudio playback, and WAV/MP3 export.
- `effect_rack.py`, `knob.py`, and `waveform.py` contain the active UI widgets.
- `music.py` and `parameters.py` contain pure definitions and value mappings.
- `patches.py` reads, validates, writes, and applies `.fig` patch files.
- `piano_roll.py` and `piano_logic.py` retain the disabled piano-roll feature
  outside the active application file so it can be restored without rebuilding it.

Install and run:

```bash
python3 -m pip install -r libs/figlib/requirements.txt
python3 apps/figsynth2/main.py
```

PulseAudio/PipeWire playback and `ffmpeg` for MP3 export are optional system
dependencies. On a standalone machine, set `TEMPORAMAN_IMPORTS`,
`TEMPORAMAN_EXPORTS`, and `TEMPORAMAN_PATCHES` to writable directories.

Run the headless characterization suite after changing these boundaries:

```bash
python3 -m unittest discover -s tests/figsynth2 -v
```

## Recording an input

Use **Input…** to select a connected microphone or interface. For browser
inputs, connect the device in the Temporaman toolbar first. Click **Record In**
to start and **Stop Rec** to load the take in Sample mode. FigSynth2 stores
the take as a WAV in Imports so saved sample patches can reopen it.

## Keiko effects

The FigLib rack includes 68 additional Keiko effect models, covering the
additional DSP models.
They reuse the workstation Keiko algorithms and their original parameter
ranges. The headless worker starts only when one of these effects renders.
The installed package uses Java 17 or newer. A source checkout can compile
the worker with the JDK. The DSP sources and their upstream notices are in
[keiko_java](../../libs/figlib/src/pySynth/effects/keiko_java).

## Pure Data exchange

In **Effects**, select **Pure Data effect** and click **Add**. Choose a Vanilla
`.pd` file or a ZIP with `main.pd` at the root. A patch can use stereo
`inlet~` and `outlet~` objects or Keiko-style `adc~ 1 2` and `dac~ 1 2`.
FigSynth embeds the patch and its bundle in the saved `.fig`. The effect
renders offline on Linux in a restricted Pd process. The import worker needs
Pure Data Vanilla, Landlock and libseccomp. Bundles can contain Vanilla
abstractions and audio data.

**Save patch…** offers FigSynth2 (`.fig`) and Pure Data (`.pd`). The Pure Data option writes an editable patch plus a sibling assets directory.
Keep them together. The export exposes the source and each enabled effect as
separate Pd objects, with editable `param` messages for numeric and selector
controls. It uses the FigLib companion to render the source and individual
effects with the original DSP. Synth sources regenerate on demand at the
selected MIDI note. Sample-mode exports include their source audio file.
The exported audition graph renders one note at a time. The companion
processes each note or effect as an offline buffer.

Open the patch in Pd, enable DSP, and click **Play** or send a MIDI note.
To export a saved file from a source checkout:

```sh
PYTHONPATH=libs/figlib/src:apps/figsynth2 \
  python3 -m figsynth.pd_export sound.fig sound.pd
```

The Temporaman installation adds the companion under
`/usr/local/lib/temporaman/pd`. For a local Linux build, install the Pure
Data development headers and run `make -C integrations/puredata`. Put
`figlib_pd.pd_linux` on Pd’s search path. Set `FIGLIB_SAMPLER_ROOT` to the
absolute path of `apps/figsynth2` and `FIGLIB_PD_RENDERER` to the
absolute path of `integrations/puredata/figlib-pd-render` before starting Pd.
