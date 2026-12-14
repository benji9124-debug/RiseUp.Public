RISEUP - BUILD-UP PROCESSOR (VST3 for FL Studio, Windows)
==========================================================

One big knob (0-100%) drives a build-up, and 12 mode buttons pick which
effects the knob pushes. At 0% the sound passes through untouched.
Delays, gates and pumping lock to FL Studio's tempo.

  XPAND     high-pass, stereo widening, reverb, dotted-1/8 echoes
  NOVA      shimmer reverb (octave-up) that blooms in
  ORBIT     flanger + auto-pan that speeds up
  VOID      dry sound dissolves into a huge, thin reverb wash
  SHIFT     pitch rises up to +12 semitones
  TUNNEL    resonant band-pass that sweeps upwards
  ASCEND    classic riser: pitch up, high-pass, building 1/8 echoes
  INFINITY  dotted-1/8 echoes with feedback climbing towards endless
  PULSE     tempo gate: 1/4 > 1/8 > 1/16 > 1/32 as you turn up
  PHOTON    bitcrush / sample-rate reduction + fast flanger
  VACUUM    low-pass closes down with quarter-note pumping
  CRITICAL  everything at once

The small OUT knob is an output trim (-24 to +6 dB; double-click resets it).


BUILDING IT (one time, about 15 minutes)
----------------------------------------
1. Install the free Visual Studio Community from
   https://visualstudio.microsoft.com/
   In the installer, tick "Desktop development with C++" and install.

2. Unzip this folder somewhere with a short path, e.g.  C:\RiseUp
   (very long folder paths can break the build on Windows).

3. Right-click build.bat > "Run as administrator".
   The first run downloads JUCE (the plugin framework) and compiles.
   It then copies RiseUp.vst3 into C:\Program Files\Common Files\VST3

4. In FL Studio: Options > Manage plugins > Find installed plugins.
   Tick the star next to RiseUp so it shows in your effects list.

If the build fails, copy the first line that says "error" and send it
to Claude.


USING IT IN FL STUDIO
---------------------
- Put RiseUp on a mixer insert (or on the master for a whole-track build).
- Pick a mode, then automate the big knob from 0% to 100% across the build:
  move the knob once, then Tools > Last tweaked > Create automation clip.
- Draw the clip back to 0% at the drop so the sound comes back clean.
- Mode can be automated too (it's a parameter called "Mode").


CHANGING THE SOUND
------------------
Everything each mode does is in Source/BuildUpEngine.h, in the function
settingsFor(). Each mode is a few lines like:

    s.hpHz = expSweep (10.0f, 800.0f, a);   // high-pass from 10 Hz to 800 Hz
    s.reverbSend = 0.6f * a;                // reverb grows with the knob

where "a" is the knob (0 to 1). Change the numbers, run build.bat again.
