# MyBassLine

A house bassline generator (VST3 instrument for FL Studio, Windows).
Roll basslines until one grooves, lock the notes you like, then drag the MIDI into FL,
or play it straight from the plugin with its built-in bass sound.

## Install
1. Download `MyBassLine-Windows-VST3.zip` from the Releases page of this repository.
2. Unzip it and move the `MyBassLine.vst3` folder into `C:\Program Files\Common Files\VST3`.
3. In FL Studio: Options > Manage plugins > Find installed plugins. Add MyBassLine to the Channel rack as an instrument.

## Use
- **Style / Key / Scale / Bars**: set these, then press **ROLL**. Bars (1-16) applies straight away: a longer length repeats your current line, then ROLL writes a fresh one at that length.
- **ROLL**: writes a new bassline. **MUTATE**: a variation of the current one. **< >**: step through previous rolls.
- **Click a note** to lock it (it turns white). Locked notes stay put when you roll again. **UNLOCK** clears them.
- **PLAY**: preview with drums while FL is stopped. When FL plays, the plugin follows the song in time.
- **DRAG MIDI**: drag this box onto the FL playlist, a pattern or the piano roll.
- **IMPORT MIDI**: load your own bassline, then MUTATE it. **SAVE MIDI**: save it as a file.
- **MIDI OCTAVE**: which octave dragged/saved MIDI lands in (separate from the preview Octave knob).
- Turn **Drums** off if you use MyBassLine as the actual bass sound in your track.

### Generate controls
| Knob | What it does |
|---|---|
| Density | how busy the line is |
| Movement | how far it moves from the root (and chord changes in Deep House) |
| Octaves | how often it jumps an octave |
| Length | short and punchy vs long and legato |
| Fills | end-of-phrase fills on the last bar |
| Swing | shuffle on the off-beat 16ths (also applied to dragged MIDI) |

### Sounds
Rubber, Sub, Organ, Pluck, Slide, plus Tone, Octave and volume.

The bassline rules live in `Source/BassGen.h`; the preview synth and drums in `Source/BassEngine.h`.
