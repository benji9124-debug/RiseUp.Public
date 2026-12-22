# ChronoBeat

A real-time time and volume manipulation effect (VST3, Windows) for stutters, repeats,
reverses, tape stops, half-speed, scratching, gates and sidechain pumping, all synced to the beat.

## How it works
ChronoBeat keeps the last 2 bars of audio in a rolling buffer.

- **Time envelopes** (36 green slots) set how far back in that buffer to play from at each point of the bar.
  Top of the editor = live audio; lower = further back, down to 8 beats (2 bars).
  Flat = normal. Steps down = jump back (repeat). Rising lines = slow down / pitch down.
  Steeper than the guides = reverse.
- **Volume envelopes** (36 orange slots) shape the level: gates, pumps, fades.

## Main controls
- **Slots**: click to play/edit. Right-click for rename, move, copy/paste, reset, clear, link, key-held, one-shot.
  Ctrl+click swaps with the slot you're editing. Middle-click renames.
- **TIME / VOLUME knobs**: how much of the time / volume effect you hear.
- **ATT / REL / TNS**: smooth the volume envelopes (attack 0-500 ms, release 0-1000 ms, tension).
- **TIME OFFSET clock**: drag up/down to scratch (push playback back in time). Double-click resets.
- **HOLD**: repeats a bar while on: the *Last bar* or the *Next bar* that plays.

## Editing envelopes
- Left-click empty space or right-click: add a point. Drag points to move them.
- Alt+click a point: delete. Right-click a point: choose its curve type or delete it.
- Curve types: Single, Double, Alt single, Alt double, Hold, Stairs, Smooth stairs, Pulse, Wave, Half sine.
- Drag the small circle in the middle of a segment to change its tension (Ctrl = fine). Double-click/right-click resets it.
- Shift = move only sideways, Ctrl = move only up/down, Alt = ignore snap.
- **Snap**: off, 1/16 beat to 1 beat. **DRAW**: drag to paint steps (Shift for pulses).
  **SLIDE**: moving a point moves the points after it. **FREEZE**: lock editing.
  **PITCH SNAP**: time slopes snap to whole semitones.
- **TOOLS**: flip, scale, normalize, decimate, smooth abrupt changes, turn all smooth, create sequence,
  analyze an audio file into an envelope, copy/paste/reset/clear slot. **UNDO** undoes edits.
- Per slot: **Link**, **Key-held**, **One-shot**, **Trigger sync** and **Position sync** (Off to 4 beats).

## MIDI triggering
With *Options > Trigger slots from MIDI notes* on, notes switch slots (FL Studio note names):
- **Volume slots 1-36: C1 to B3**
- **Time slots 1-36: C4 to B6**

In FL Studio, give ChronoBeat a MIDI input port in its wrapper settings and send notes to it,
or automate the *Time Slot* / *Volume Slot* parameters with automation clips.

## Options menu
Trigger slots from MIDI notes, click reduction, remove DC offset, HQ resampling, compact mode,
save/load state files, copy/paste state, reset all slots.
