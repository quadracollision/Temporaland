# TempSamp sampler

TempSamp is a native Linux sampler with selectable dark and silver faceplates
and a shared waveform and piano-roll editor. It uses C and SDL2 with
software drawing, and stores projects locally.

## Build and launch

On Debian or Ubuntu, install `build-essential`, `pkg-config`, `libsdl2-dev`,
`python3-dev`, `cython3`, `python3-numpy`, and `python3-scipy`.
Step FX uses the bundled FigLib through a Cython bridge. An installation can
select another compatible FigLib checkout for both the sampler and FigSynth2
by setting `TEMPORAMAN_FIGLIB_SRC` to the source directory containing
`pySynth`. The existing `JOJOBEANS_FIGLIB_SRC` setting also works.
Hydrogen kit import also uses `python3` and `ffmpeg`.
From the repository root, run:

```sh
make tempsamp
./build/tempsamp/tempsamp
```

The sampler opens in the **Sample** editor. The command also accepts a WAV or a
sampler project path. SDL uses the system's default output and the input
selected under **Source**.

## Make a sample

On the **Sample** tab, select a pad and click **FigLib Sounds** to render a
FigLib54 oscillator or load a saved FigSynth2 `.fig` patch. The pad plays
chromatically and its audio is included when you save the sampler project.

- Click **Import**, drop a WAV onto the window, or click **Rec** to record into
  the selected pad. In **Import WAV**, **Ctrl-click** toggles individual files
  and **Shift-click** selects a range. Importing several WAVs loads one per
  empty pad in file-list order, searching from the selected pad and wrapping
  at the end. Hold an adjustment button to repeat it.
  Play pads with **1–8** and change banks with **A/B** and
  **C/D**. Right-click a pad to select it quietly. Click **Source** to choose an
  input. Recording uses temporary storage and keeps running until you stop it
  or storage runs out. **Hold** loops the selected pad and latches any other
  pad you play. Tap **Hold** again to release them.
- Click **Mark** or **Edit** to trim the waveform and adjust pitch, gain, pan,
  attack, and release. **Chop** places slices onto empty pads. Use **Cut** to
  choose equal slices or snap cuts to nearby transients. Right-click the
  waveform and select **Copy Trim to New Pad** to copy the region between
  the trim markers to one empty pad. Drag **Start** past **End** to play the
  tail of the sample first and then wrap to the beginning. Playback, copying,
  and WAV export follow that order.
  **Resample Mix** records the output, including effects, into the first empty
  pad. **Export Pad** writes the selected sample as a 48 kHz stereo WAV.
- In **Edit**, choose **Import Kit** to open an installed Hydrogen kit's
  `drumkit.xml` or an exported `.h2drumkit`. Instruments load in kit order
  with one sample per pad. For kits with more than 32 instruments, select
  the next **Part** to load the next group of pads.
- Click **Piano** to write pitches and chords for the selected pad. Drag a box
  around notes, then right-click and choose **Copy** or **Delete**. Right-click
  a destination and choose **Paste** to place the notes on the current pad,
  starting at that beat and keeping their pitches, velocities, and lengths.
  **Delete** and **Backspace** also remove highlighted notes.
  Click a placed note and use **VEL −/+** to change its volume.
  New notes use the current velocity. **Full** plays the entire trimmed sample, even past the end of a
  pattern. Use **Shift-click** on an existing note to apply the current length.
  **Live Notes** records key and pad presses to the current step
  during playback. **Keys** enables the chromatic keys beginning with Z.
  **Steps** sets the pattern length in sixteenths, up to 128. Use
  **−16 Steps** and **+16 Steps** to change it a bar at a time. The bottom arrows page through the
  pattern. Choose **1/32**, **1/64**, or **1/128** under **Grid** to place
  substeps within a sixteenth. **Len** counts cells of the selected grid.
  Click **Steps**, **Vel**, or **Len** to type a value and press **Enter**
  to apply it.
- Right-click a piano-roll cell and choose **Step FX**. Pick a FigLib effect
  and use the arrows to choose its numeric control. The effect applies to the
  selected pad for that grid cell, including notes already sounding on that
  pad. Click or drag in the graph to place markers. Right-click a marker to
  remove it, or click the value field to type an exact value. **Smooth** ramps
  to each marker and **Instant** holds the previous value until the marker.
  Press **Apply** to keep the change. The small strip on the roll shows which
  cells have effects. Playback and WAV exports use the same rendered effects.
  Step FX is confined to its cell, including any delay or reverb tails.
- Open **Modulation** at the bottom of **Piano Roll**. Under **Pad Groups**,
  choose one of eight groups, then click the pads to assign. Right-click a
  pad to clear its group. Click **Add Lane**, choose an effect and control,
  and select its group with the arrows. A lane covers the whole pattern.
  Hold **Shift** to snap markers to the roll grid, or type an exact step and
  value. The first marker stays at the pattern start. Each lane is an effect
  on the combined audio of its group, after individual Step FX. The lanes
  process from top to bottom and save with the project. Loop and song
  exports include the group effects.
- Use **Song** to arrange patterns and **Mix** for low-pass, echo, bit crushing,
  and swing. On the faceplate, select an effect and drag the **Control** knob
  vertically. The faceplate also controls high-pass, ring modulation, and tempo.
- Save a `.jbs` project to keep the samples, notes, arrangement, and effects
  together. **Export Loop** and **Export Song** write to the exact tempo-grid
  length, rounded once to the nearest WAV sample. **Export Pad** writes the
  trimmed playback length. Turn **Tails On** in the export dialog to keep audio
  that extends past the endpoint, including echo and full-length notes.
  **Dark** and **Silver** return to either faceplate. You can also switch from the
  button on either faceplate. The app remembers your choice when it reopens.
  On the silver panel, **Patt Select** changes the numbered pads to pattern
  selectors. Press it again to play samples from the pads.

A project has four banks of eight pads, eight patterns, and up to 32 arrangement
entries. Long samples use temporary disk storage. The WAV format and available
storage determine the maximum file size. Set `JOJOBEANS_AUDIO_DIR` and `JOJOBEANS_PROJECT_DIR` to
choose where the corresponding file dialogs start.
In **Settings → File Defaults**, choose the import and export folders and an
optional WAV export name prefix. For example, `Break` gives `Break-001.wav`,
`Break-002.wav`, and so on. Numbering follows the files in the export folder.

## TempSamp

Open **Applications** from the bottom taskbar and click **TempSamp**. To use this
computer’s mic or audio interface, open **Input** in the browser toolbar, pick
the device, and click **Connect to Audacity**. That control makes the input
available to studio apps. In the sampler, click **Source**, choose the device
named for your guest or nickname, and click **Done**. Select a pad and press
**Rec** to start and stop recording. Use **Listen** for the shared playback.

## TemporAcid

Open **TemporAcid** from **Applications**, or run
`./build/temporacid/temporacid` after building. Press **Play** to hear the
starter pattern. Left-click an empty cell to place a note. Click a note
to select it, then click it again to erase it. Turn
the mouse wheel over a note to change its pitch, or use Left/Right to select
a step and Up/Down to pitch it. Right-click a step to add, change, or remove
its FigLib effects. Each step can run up to four effects, from top to bottom.
Click an effect's title to show or hide its controls. Check a setting to override its default, then drag its
knob up or down or choose a value from its dropdown. Unchecking a setting
restores its default and keeps your edited value for later. The effect
applies to that step on its channel and is included in WAV exports.
Click **Notes** at the left of the sequencer to apply an effect rack to
every page on the selected channel. The rack runs after step effects and is
saved in the project and included in WAV exports.
Press Delete or Ctrl+right-click a note to erase it. Mark **Slide** on the source note and the pitch glides
into the next played note. Rests between the two notes stay silent.
When a sample is the oscillator, linked notes sustain the trimmed region
through the glide with the inherited default setting. Explicitly selecting
**Step Stop** keeps the slice boundary even during a slide.

**−OCT / +OCT** shift every placed note across all pages of the selected channel
by one octave. Right-click either button to choose **Half step** (1 semitone),
**Whole step** (2 semitones), or **Octave** (12 semitones), and **Current step** or
**All steps**. Both buttons share these settings; their labels show the chosen
amount. The default is Octave / All steps. Rests and the other channel are left
alone. A sequence shift that would exceed the pitch range is refused as a whole,
so its intervals stay intact. The small **− / +** controls still edit one note.

Choose channel **A** or **B**, then click oscillator **1** or **2** to search
the FigLib54 catalog. **Mix** adjusts the selected channel’s level, including
any sample assigned to it.
FigLib54's extended oscillators use pre-rendered default sounds with live
sequencer pitch and slide. Import or drop a WAV or MP3, or select a
source from the **Input** menu and press **Record**.
Drag the waveform markers to trim, and set **Root** to the sample's note.
Click the waveform to add a slice marker. Click a marker to remove it, or
drag it to reposition it. Use the label above a sequencer step to pick its
slice. The assignment is highlighted on the waveform until you play
or interact with the editor again.
Right-click the waveform and choose **Crop to Start/End** to keep the audio
between the trim markers in the project. Slice markers move with the audio.
Select a step and click **Step Stop** to cycle through its boundary modes.
**Step Loop** returns to the start of the slice. **Step Thru** starts at the assigned slice
and plays across later markers until the gate or the trimmed sample end.
Use **Audition** to hear the selected mode. Use **Prev** and **Next** to
change pages. Open **Pages** to see both channels and drag a page to its new
position, or select it and use the move arrows. **Copy Next** duplicates the
selected page and **Delete Page** removes it. Click **Back** to return to the
sequencer.

Press **Z X C V B N M , .** to switch visual themes. **Z** selects the
original blue palette. Press **/** to mix a new palette. TemporAcid restores
the last palette on launch, including randomized combinations.
**Export WAV** writes the whole loop. Hold an adjustment button to repeat it.

Click **Save** or press **Ctrl+S** to save an editable `.tacid` project. Use
**Open** or **Ctrl+O** to pick up where you left off. The project includes
the sample audio, trim and root note, all pattern steps, oscillator settings,
and recorded automation.
Click **Clear All** twice to reset both channels and start an empty project.
**Full** plays the step's assigned slice past the step gate, ending at the
slice boundary with **Step Stop**. **Step Thru** lets a FULL hit continue
past later slice markers to the trimmed sample end. **Step Loop** repeats
the slice during its step, then lets the final pass finish. When the step uses
**Whole Sample**, its boundary is the sample's trimmed end.

Right-click the waveform to switch to a **Live Line** or **Live Spectrogram**
of the output. Return to **Waveform** to edit slices. Use **Remove Nearest
Marker** to delete the highlighted marker. **Ctrl** + right-click edits a
marker directly.

Mark **Accent** under a note, then adjust the **Accent** slider to make
accented steps louder and brighter. Cutoff, resonance, envelope amount,
decay, glide, and accent update while playing.
Turn on **A.Rec**, press **Play**, and move a slider to record its changes.
Turn **A.Rec** off to hear the recorded moves repeat. **A.Clr** clears
automation. WAV exports include recorded automation from the current session.

## TempTape

Open **TempTape** from **Applications**. Drop audio on a track or use
**Add audio**. Click the ruler to place the playhead. The timeline snaps to
beats by default. Choose Bar, Beat, 1/8, 1/16, or Off. Hold Alt to bypass snap
during a mouse edit. Drag the body of a clip to move it and its edges to trim.
**Fit bars** trims or pads the selection to an exact number of bars at its
original speed. **Split** uses the playhead. **Ctrl+D** duplicates the
selection directly after itself. **Ctrl+Z** undoes edits.

Choose **Input** and **Record** to capture through the studio sound server
after a one-bar count-in. Adjust recording offset in the input dialog if
takes consistently land late or early. **Export WAV** exports the selected
number of bars starting at bar 1. Projects are autosaved locally and can also
be named with **Save as**. Project files reference the studio's local audio
library. Use WAV export to take the mix elsewhere.

Open **TempTape** to show the send controls in the other apps.
**To Tape** in TemporAcid sends all pages as separate clips in order on the chosen track.
Shift-click sends the current page. **Tape** or **Ctrl+T** in the Sampler sends the current pad, pattern,
or arrangement. **Send to Tape** in FigSynth2 sends the current sound or
arpeggio. Choose a destination track in the shared send dialog. Tape appends after its last clip. Stem sends can target separate tracks and stay aligned after the latest clip on those tracks.

Other tools can call `temporatape-send sample.wav --name "Bass loop" --bpm 120 --beats 16`.
Tempo and beat count are optional. Use `--queue-only` to send without opening
the editor. Use `--stems "303 A.wav" "303 B.wav" 808.wav 909.wav` in place
of the single WAV to place an aligned set on separate tracks. The sender
copies the audio before publishing the manifest.

Drag anywhere in a clip to move it. Hold Shift while dragging or turn on
**Select range** to highlight audio. With **Select range** off, drag inside a
highlight to move that piece to another time or track. **Ctrl+C** copies the selection and
**Ctrl+V** pastes at the playhead. Pasting over a highlighted range replaces
that range. **Ctrl+I** splits at the playhead or both selection boundaries.
**Ctrl+J** joins highlighted clips on one track, keeping any gaps as silence.
Press **G** to toggle snap off and back to the previous grid. The **Edit**
menu also has Copy, Paste, Split, and Join.

For **PeteShift**, start a highlight within a clip and drag to the desired
end. **Keep pitch** changes the duration and **Tape speed** changes duration
and pitch together. Both modes fit the complete clip to the highlighted range.

Select a track and click **Add FX lane** to choose a FigLib effect and a
numeric control. Click the lane to add points and drag them to set their
position and value. Right-click a point to remove it. Right-click the lane
label to switch between smooth and stepped changes, bypass the lane, or
remove it. Lanes run in top-to-bottom order and are saved with the project.
Playback, recording playback, and WAV export use the same background render
of the automated tracks. Replaying an unchanged track reuses its render.

### Slice FX in TempTape

Right-click an audio clip and choose **Add FX…**, then choose the effect and
parameter. The slice FX dialog has an initial value and a local modulation
curve: click to add points, drag to move them, and right-click a point to delete
it. **Smooth changes** ramps between points; turn it off for instant changes.
Use **Edit FX / modulation…** to revisit the slice. Apply commits one undoable
edit; Cancel leaves it unchanged. The `[FX]` marker identifies affected clips.

Slice FX run before track FX. Their points are relative to the slice, so moving
or copying audio carries its modulation with it. Splitting and trimming retain
the relevant part of each curve. Project saves, playback, joins, PeteShift and
WAV export include slice effects. The source file and neighboring clips remain
unchanged. Unchanged stages share the existing bounded render cache.

### Samples between applications

TempTape clips have **Send to TemporAcid**, **Send to TempSamp**, and **Send to
FigSynth2** in the right-click menu. This sends the audible slice, including
slice FX and fades, without including track-wide effects.

In TempSamp or TemporAcid, right-click the waveform and choose **Send sample…**.
FigSynth2's waveform menu has **Send to…** destinations. **Ctrl+Shift+S** opens
the same send dialog in those three instruments. Choose a destination and Send.
TemporAcid can send the current slice, a rendered page, or all rendered pages;
TempSamp sends the selected pad, and FigSynth2 renders the current sound/chord/
arpeggio with its usual export settings. Existing dedicated Send to Tape
controls remain available for patterns, songs and tempo-aware exports.

Receivers open automatically. TempSamp allocates the first empty pad.
TemporAcid allocates an unused channel (both oscillators off and no sample);
occupied pads/channels are never replaced by a transfer. FigSynth2 loads the
received sample and first saves its previous sound as a `.previous.fig` patch.
Transfers are durable WAVs in `~/imports/shared_samples/`, so sample-based
FigSynth patches keep working after the sender exits.

The shared implementation is `libs/sample-transfer/sample_share.py`, installed as
`temporaman-send-sample` in libexec and `sample_share.py` in the Temporaman
Python library. It reuses the existing private native-app sockets; it does not
add a server or a network endpoint. Python callers can use
`sample_share.send_file(path, 'acid' | 'sampler' | 'figsynth' | 'tape', name)`.
`TEMP_SUITE_SEND` overrides the dialog path for testing.

TempTape uses **Space** to play or stop from the timeline and toolbar controls.
Text entry still accepts ordinary spaces. Holding Space does not repeatedly
toggle transport; a second press during FX preparation cancels the forthcoming
playback. Stop also wakes a blocked output pipe.

FigSynth2's **Send to…** button lists TemporAcid, TempSamp and TempTape. Its
oscillator names are alphabetized without changing patch waveform identifiers.
With Custom chord and Arpeggiator enabled, click keys directly in playback order
(repeated keys are allowed), then Done ordering and Play arpeggio. There is no
separate requirement to preselect the custom chord's notes.
