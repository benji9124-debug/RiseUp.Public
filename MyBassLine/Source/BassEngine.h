// BassEngine.h - plays a Pattern with a built-in mono bass synth and house drums.
// No JUCE dependency. Timing is in 16th-note "steps" (1 beat = 4 steps).

#pragma once
#include "BassGen.h"
#include <cmath>
#include <cstdint>

namespace mbl
{
static constexpr float kPi = 3.14159265358979f;

//==============================================================================
struct SoundPreset
{
    const char* name;
    float saw, square, sine;     // oscillator mix
    float cutoff;                // base low-pass cutoff (Hz)
    float envAmt;                // filter envelope depth (octaves)
    float envDecay;              // filter envelope decay (s)
    float reso;                  // 0..1
    float ampDecay, ampSustain;  // amp envelope
    float drive;                 // saturation
    float glide;                 // seconds, 0 = off
    float gate;                  // fraction of note length the key is held
};

constexpr int kNumSounds = 5;
inline const SoundPreset& soundPreset (int i)
{
    static const SoundPreset p[kNumSounds] = {
        //  name       saw   sq    sine  cutoff envAmt dec    reso  aDec  aSus  drive glide gate
        { "Rubber",   0.55f, 0.35f, 0.6f, 180.f, 3.2f, 0.10f, 0.35f, 0.25f, 0.55f, 1.8f, 0.00f, 0.80f },
        { "Sub",      0.00f, 0.00f, 1.0f, 900.f, 0.0f, 0.10f, 0.00f, 0.40f, 0.90f, 1.2f, 0.00f, 0.90f },
        { "Organ",    0.00f, 0.55f, 0.8f, 700.f, 1.2f, 0.06f, 0.10f, 0.30f, 0.70f, 1.3f, 0.00f, 0.92f },
        { "Pluck",    0.85f, 0.00f, 0.8f, 140.f, 4.0f, 0.07f, 0.45f, 0.22f, 0.45f, 2.2f, 0.00f, 0.70f },
        { "Slide",    0.70f, 0.20f, 0.6f, 350.f, 2.0f, 0.20f, 0.30f, 0.50f, 0.80f, 1.6f, 0.06f, 1.00f },
    };
    return p[(i >= 0 && i < kNumSounds) ? i : 0];
}

//==============================================================================
class BassVoice
{
public:
    void prepare (float sampleRate) { sr = sampleRate; reset(); }
    void reset()
    {
        phase = subPhase = 0; ic1 = ic2 = 0; amp = 0; fenv = 0; gateOn = false;
        curFreq = targetFreq = 55.0f; noteId = -1;
    }

    void noteOn (int midi, float velocity, int id, const SoundPreset& p)
    {
        targetFreq = 440.0f * std::pow (2.0f, (midi - 69) / 12.0f);
        const bool legato = gateOn && amp > 0.3f && p.glide > 0.0f;
        if (! legato) curFreq = targetFreq;
        vel = velocity;
        fenv = 1.0f;
        if (! legato) { attackPos = 0.0f; }
        gateOn = true;
        noteId = id;
    }

    void noteOff (int id) { if (id == noteId) gateOn = false; }
    void allOff() { gateOn = false; }

    float render (const SoundPreset& p, float toneMul)
    {
        // glide
        if (p.glide > 0.0f)
        {
            const float g = std::exp (-1.0f / (p.glide * sr));
            curFreq = targetFreq + (curFreq - targetFreq) * g;
        }
        else curFreq = targetFreq;

        // amp envelope: 3 ms attack, decay to sustain while held, 25 ms release
        if (gateOn)
        {
            if (attackPos < 1.0f) { attackPos += 1.0f / (0.003f * sr); amp = std::max (amp, std::min (1.0f, attackPos)); }
            else
            {
                const float k = std::exp (-1.0f / (p.ampDecay * sr));
                amp = p.ampSustain + (amp - p.ampSustain) * k;
            }
        }
        else amp *= std::exp (-1.0f / (0.025f * sr));
        if (amp < 1.0e-5f && ! gateOn) { amp = 0; return 0.0f; }

        fenv *= std::exp (-1.0f / (p.envDecay * sr));

        // oscillators (polyBLEP saw + square, pure sine)
        const float dt = curFreq / sr;
        phase += dt; if (phase >= 1.0f) phase -= 1.0f;
        float saw = 2.0f * phase - 1.0f - polyBlep (phase, dt);
        float ph2 = phase + 0.5f; if (ph2 >= 1.0f) ph2 -= 1.0f;
        float sq = (phase < 0.5f ? 1.0f : -1.0f) + polyBlep (phase, dt) - polyBlep (ph2, dt);
        const float sine = std::sin (2.0f * kPi * phase);
        float x = p.saw * saw + p.square * sq + p.sine * sine;

        // resonant low-pass (TPT state variable)
        float fc = p.cutoff * toneMul * std::pow (2.0f, p.envAmt * fenv * (0.5f + 0.5f * vel));
        fc = std::min (fc, 0.45f * sr);
        const float g = std::tan (kPi * fc / sr);
        const float k = 2.0f - 1.9f * p.reso;
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        float y = v2;

        y = std::tanh (y * p.drive) / std::tanh (p.drive);
        return y * amp * (0.55f + 0.45f * vel) * 0.6f;
    }

private:
    static float polyBlep (float t, float dt)
    {
        if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
        if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
        return 0.0f;
    }
    float sr = 44100.0f, phase = 0, subPhase = 0, ic1 = 0, ic2 = 0;
    float amp = 0, fenv = 0, attackPos = 1.0f, vel = 0.8f;
    float curFreq = 55.0f, targetFreq = 55.0f;
    bool gateOn = false;
    int noteId = -1;
};

//==============================================================================
class Drums
{
public:
    void prepare (float sampleRate) { sr = sampleRate; reset(); }
    void reset() { kickT = clapT = hatT = 1e9f; kickPhase = 0; hpState = 0; bp1 = bp2 = 0; hatHp = 0; }

    void trigger (int stepInBar)
    {
        if (stepInBar % 4 == 0) { kickT = 0; kickPhase = 0; }
        if (stepInBar == 4 || stepInBar == 12) clapT = 0;
        if (stepInBar % 4 == 2) { hatT = 0; hatOpen = true; }
        else if (stepInBar % 2 == 1) { hatT = 0; hatOpen = false; }
    }

    float render()
    {
        float out = 0.0f;
        const float inv = 1.0f / sr;

        // kick: pitch-swept sine
        if (kickT < 0.6f)
        {
            const float f = 48.0f + 120.0f * std::exp (-kickT / 0.03f);
            kickPhase += f * inv;
            if (kickPhase >= 1.0f) kickPhase -= 1.0f;
            const float env = std::exp (-kickT / 0.28f);
            const float click = std::exp (-kickT / 0.002f) * 0.3f;
            out += (std::sin (2.0f * kPi * kickPhase) * env + click) * 0.9f;
            kickT += inv;
        }

        // noise source
        rngState = rngState * 1664525u + 1013904223u;
        const float noise = ((rngState >> 9) * (1.0f / 8388608.0f)) * 2.0f - 1.0f;

        // clap: band-passed noise, three quick bursts then a tail
        if (clapT < 0.4f)
        {
            float env;
            if (clapT < 0.03f) env = std::exp (-std::fmod (clapT, 0.01f) / 0.003f);
            else env = std::exp (-(clapT - 0.03f) / 0.12f);
            const float g = std::tan (kPi * 1300.0f * inv);
            const float k = 1.0f / 1.6f;
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float v3 = noise - bp2;
            const float v1 = a1 * bp1 + a2 * v3;
            const float v2 = bp2 + a2 * bp1 + a3 * v3;
            bp1 = 2.0f * v1 - bp1; bp2 = 2.0f * v2 - bp2;
            out += v1 * env * 0.9f;
            clapT += inv;
        }

        // hats: high-passed noise
        if (hatT < 0.3f)
        {
            const float decay = hatOpen ? 0.12f : 0.025f;
            const float env = std::exp (-hatT / decay);
            const float hp = noise - hatHp;
            hatHp += (noise - hatHp) * 0.35f;
            out += hp * env * (hatOpen ? 0.22f : 0.12f);
            hatT += inv;
        }
        return out;
    }

private:
    float sr = 44100.0f;
    float kickT = 1e9f, clapT = 1e9f, hatT = 1e9f, kickPhase = 0, hpState = 0;
    float bp1 = 0, bp2 = 0, hatHp = 0;
    bool hatOpen = false;
    uint32_t rngState = 22222u;
};

//==============================================================================
struct EngineSettings
{
    int key = 9;          // A
    int sound = 0;
    int octave = 0;       // -2..+2 shift of the preview sound
    float tone = 0.5f;    // 0..1 -> cutoff x0.25 .. x4
    float swing = 0.0f;   // 0..1
    float bassVol = 0.8f;
    float drumVol = 0.6f;
    bool drumsOn = true;
};

// Swing delays every odd 16th by up to a third of a step.
inline double swungStep (int step, float swing) { return step + ((step & 1) ? swing * 0.33 : 0.0); }

class Engine
{
public:
    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        voice.prepare (sr);
        drums.prepare (sr);
        lastEnd = -1.0;
    }

    void setPattern (const Pattern& p) { pattern = p; voice.allOff(); }
    const Pattern& getPattern() const { return pattern; }

    void stop() { voice.allOff(); lastEnd = -1.0; }

    // Render n samples. startStep = song position in 16ths, stepsPerSample from tempo.
    // If playing is false, notes are released and only tails ring out.
    void render (float* L, float* R, int n, double startStep, double stepsPerSample, bool playing,
                 const EngineSettings& s)
    {
        const SoundPreset& preset = soundPreset (s.sound);
        const float toneMul = std::pow (4.0f, (s.tone - 0.5f) * 2.0f);

        int numEv = 0;
        if (playing && pattern.num > 0)
        {
            const double a = startStep, b = startStep + n * stepsPerSample;
            if (lastEnd >= 0.0 && std::fabs (a - lastEnd) > 0.5) voice.allOff(); // jumped
            const double Lsteps = pattern.lengthSteps();
            auto addEvent = [&] (double t, double period, int type, int data)
            {
                double k = std::ceil ((a - t) / period);
                double tt = t + k * period;
                while (tt < b && numEv < kMaxEvents)
                {
                    int off = (int) ((tt - a) / stepsPerSample);
                    off = std::max (0, std::min (n - 1, off));
                    events[numEv++] = { off, type, data };
                    tt += period;
                }
            };
            for (int i = 0; i < pattern.num; ++i)
            {
                const Note& nt = pattern.notes[i];
                const double on = swungStep (nt.step, s.swing);
                addEvent (on, Lsteps, 0, i);                         // note on
                addEvent (on + nt.len * preset.gate, Lsteps, 1, i);  // note off
            }
            if (s.drumsOn)
                for (int st = 0; st < 16; ++st)
                    addEvent (swungStep (st, s.swing), 16.0, 2, st);
            lastEnd = b;

            // ons before offs at the same sample, so legato slides glide
            std::sort (events, events + numEv, [] (const Event& x, const Event& y)
                       { return x.offset != y.offset ? x.offset < y.offset : x.type < y.type; });
        }
        else
        {
            if (wasPlaying) voice.allOff();
            lastEnd = -1.0;
        }
        wasPlaying = playing;

        int e = 0;
        for (int i = 0; i < n; ++i)
        {
            while (e < numEv && events[e].offset == i)
            {
                const Event& ev = events[e++];
                if (ev.type == 1) voice.noteOff (ev.data);
                else if (ev.type == 0)
                {
                    const Note& nt = pattern.notes[ev.data];
                    const int midi = std::max (0, std::min (127, 36 + s.key + nt.semi + 12 * s.octave));
                    voice.noteOn (midi, nt.vel / 127.0f, ev.data, preset);
                }
                else drums.trigger (ev.data);
            }
            const float bass = voice.render (preset, toneMul) * s.bassVol;
            const float dr = drums.render() * (s.drumsOn ? s.drumVol : 0.0f);
            float l = bass + dr, r = bass + dr;
            l = std::tanh (l * 0.9f) / 0.9f; r = l;
            L[i] = l; R[i] = r;
        }
    }

private:
    struct Event { int offset, type, data; };
    static constexpr int kMaxEvents = 1024;
    Event events[kMaxEvents];
    float sr = 44100.0f;
    double lastEnd = -1.0;
    bool wasPlaying = false;
    Pattern pattern;
    BassVoice voice;
    Drums drums;
};

} // namespace mbl
