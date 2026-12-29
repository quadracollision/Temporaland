# FM338 Controls

## Home

| Control | Action |
| --- | --- |
| ALGORITHM | Select 303 A, 303 B, 808, or 909 |
| SELECT | Select the machine’s pattern |
| PRESETS | Select an 808 or 909 drum. On a 303 with LFO on, select Saw, Square, Triangle, or Sine |
| Keys | Play the selected 303. Hold one note while pressing another to slide. On the 808 and 909, each white key plays one drum |
| OCT− / OCT+ | Transpose live notes or drum hits |
| HOME + OCT− / OCT+ | Change pattern bank A–D |
| LFO | Toggle rack editing. On a 303, knob 1 scrolls through controls and knobs 2–4 edit the three shown. On a drum machine, knobs 2–4 adjust the shown voice levels |
| SCL | Toggle the selected machine’s mixer channel |
| HOME + EDIT | Copy the selected pattern while stopped |
| HOME + REC | Paste into the selected pattern on the same machine while stopped |
| HOME + SAVE twice | Clear the entire project while stopped |
| PLAY / STOP | Start or stop playback |
| REC | Arm or disarm song recording |
| SAVE | Save the selected pattern bank and project settings while stopped |

## 303

| Control | Action |
| --- | --- |
| ARP | Open Step Edit |
| ALGORITHM in Step Edit or ENV | Select a step |
| Keys in Step Edit or ENV | Write the pressed pitch into the selected step and advance |
| OCT− / OCT+ in Step Edit or ENV | Transpose the note-entry keyboard |
| Knobs 1–4 in Step Edit | Note, Accent, Slide, and Rest/Note |
| LFO in Step Edit | Switch knob 4 between Rest/Note and pattern length |
| ENV | Cutoff, Resonance, Envelope Modulation, and Decay on knobs 1–4 |
| EDIT | Tune, Accent amount, and Waveform on knobs 1–3 |

## 808 and 909

| Control | Action |
| --- | --- |
| EDIT / ENV | Open the selected drum’s sound controls |
| ARP | Open the drum step grid |
| ALGORITHM | Select a drum voice or the 808 Accent lane |
| White keys on the grid | Toggle 808 hits. On the 909, cycle Low, High, and Off |
| 909 grid knobs 1–2 | Set flam timing and switch the white keys between hit and flam editing |
| Grid knob 4 | Set pattern length |

## Effects and Step FX

| Control | Action |
| --- | --- |
| FX | Open Mixer |
| ALGORITHM or white keys 1–6 | Select Mixer, Master, PCF, Delay, Distortion, or Compressor |
| SELECT | Select the affected track |
| SCL | Toggle the current module or route |
| PCF knobs 1–4 | Frequency, Q, Amount, and Decay |
| LFO on PCF | Open Pattern, Rate, LP/BP mode, and Source on knobs 1–4. Choose the trigger track with knob 4 |
| LFO on Delay | Open the straight/triplet timing option |
| LFO on EDIT, ENV, Mixer, or Distortion | Toggle Step FX |
| ALGORITHM with Step FX on | Select the step. On a drum voice screen, the white keys also select a step |
| PRESETS in the FX rack with Step FX on | Select the effect module |
| Knobs 1–4 with Step FX on | Set the selected step’s parameter overrides. Mixer includes Level, Pan, Delay Send, and Drive. Distortion includes Amount and Shape |
| LFO + REC with Step FX on | Clear the selected step’s overrides |

## Song and Transport

| Control | Action |
| --- | --- |
| SEQ | Open the Song screen. Opens Song mode while stopped |
| ALGORITHM or white keys on Song | Select a bar. The white keys select bars on the current 16-bar page |
| OCT− / OCT+ on Song | Jump back or ahead one 16-bar page |
| Knobs 1–4 on Song | Assign patterns for 303 A, 303 B, 808, and 909 |
| LFO on Song | Open Song Options. While stopped, knob 1 sets song length from 1 to 256 bars. OCT− / OCT+ changes it by 16 bars |
| First white key twice in Song Options | Clear the selected bar’s recorded moves while stopped |
| REC + playback in Song mode | Record up to 4,096 moves per song. Turn SELECT on Home to queue and record a pattern launch for the next bar |
| GLO | Open Transport. Knob 1 sets tempo, knob 2 sets swing, and knob 4 selects Pattern or Song while stopped |

## Desktop

The window displays only the original 240×240 FM338 interface, scaled to a
resizable 480×480 window. There is no sidebar or onscreen keyboard. Existing
keyboard bindings (including a saved `--keymap` file) remain supported.

| Control | Default keyboard input |
| --- | --- |
| Step / Sound / Envelope of current instrument | 1 / 2 / 3 |
| Mixer / FX / Song / Transport | 4 / 5 (6 also opens FX) / 7 / 8 |
| Instruments (Rack) | Home, Esc, or F1 |
| Select machine in Rack | Up / Down |
| Change selected machine’s pattern in Rack | Left / Right |
| Open selected machine’s Step page | Enter or 1 |
| Options / Step FX | 9 |
| Save project | 0 |
| Send to TempTape | Ctrl+T, or To Tape in the footer while TempTape is open |
| Toggle selected channel/effect | F2 |
| Play / Stop | Space or minus |
| Record | Equals |
| Octave down / up | Left bracket / right bracket |
| Select / Algorithm navigation | Up and Down / Left and Right |
| Next / previous pattern bank (wrap A–D, preserve pattern number) | Tab / Shift+Tab |
| Turn selected encoder | Page Up or Page Down |
| Play notes | Original Z and Q keyboard rows, with sharps on the row above |

Click machines, patterns, switches, drum steps, and song cells in the original
interface. Drag or scroll the actual knobs and faders directly. Close the window
to quit. Project and keymap paths are unchanged.

## Send to TempTape

Open TempTape, then click **To Tape** in FM338’s footer or press **Ctrl+T**.
Choose **Current patterns** or **Full sequence**, then the selected machine or
all machines. **Separate machine stems** creates a stereo WAV for each selected
machine (303 A, 303 B, 808, 909); turn it off for a mix. Repeats renders complete
cycles. A selected pattern uses its actual step length; all current patterns
render one bar per repeat. A sequence includes every song bar from the start.

The existing TempTape destination picker chooses where to append each file.
Stems are equal in length and stay aligned. Tempo and musical length accompany
the handoff. Rendering reads an immutable snapshot of unsaved patterns, sound
settings, Step FX, and recorded song automation in a separate headless C worker;
it does not change the live sequencer or require saving first. WAVs are stereo
16-bit PCM at 44.1 kHz, using the existing FM338 DSP.

Stems isolate each machine’s contribution while keeping every sequencer running
for PCF trigger routing. Each pass includes that machine’s shared effects;
shared master compression can make their sum differ from the combined mix.
Renders end at the requested musical duration rather than appending an FX tail.

The installer places `desktop/tape_export.py` at
`/usr/local/libexec/temporaman-fm338-tape`. GTK and TempTape’s existing Python
modules are loaded only by this on-demand dialog, not by FM338 itself.
`FM338_TAPE_HELPER` and `TEMPORATAPE_MODULE_DIR` can override those paths.
`--smoke-test` checks WAV timing, isolated stems, snapshots, and song automation.
