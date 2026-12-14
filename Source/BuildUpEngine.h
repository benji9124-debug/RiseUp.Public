// BuildUpEngine.h
// Self-contained build-up effect engine (no JUCE dependency).
// One "amount" macro (0..1) drives a different blend of effects per mode.

#pragma once
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstring>

namespace riseup
{
static constexpr float kPi = 3.14159265358979f;

inline float clampf (float v, float lo, float hi) { return std::min (hi, std::max (lo, v)); }
inline float lerpf  (float a, float b, float t)   { return a + (b - a) * t; }
// Exponential sweep between two frequencies (sounds even across the knob).
inline float expSweep (float from, float to, float t) { return from * std::pow (to / from, t); }

// Gentle safety saturation: transparent below ~0.7, smoothly limits to +-1.
inline float softClip (float x)
{
    const float a = std::fabs (x);
    if (a < 0.7f) return x;
    const float over = (a - 0.7f) / 0.3f;
    const float y = 0.7f + 0.3f * (over / (1.0f + over));
    return x < 0 ? -y : y;
}

//==============================================================================
// Mono delay line with fractional (linear-interpolated) reads.
class DelayLine
{
public:
    void prepare (int maxSamples)
    {
        int size = 1;
        while (size < maxSamples + 4) size <<= 1;
        buf.assign ((size_t) size, 0.0f);
        mask = size - 1;
        writePos = 0;
    }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); writePos = 0; }
    void push (float x) { buf[(size_t) writePos] = x; writePos = (writePos + 1) & mask; }
    // delay in samples, measured back from the most recently pushed sample
    float read (float delay) const
    {
        delay = clampf (delay, 0.0f, (float) (mask - 2));
        const float pos = (float) writePos - 1.0f - delay;
        const float fl  = std::floor (pos);
        const int i0 = ((int) fl) & mask;
        const int i1 = (i0 + 1) & mask;
        const float f = pos - fl;
        return buf[(size_t) i0] + (buf[(size_t) i1] - buf[(size_t) i0]) * f;
    }
private:
    std::vector<float> buf;
    int mask = 0, writePos = 0;
};

//==============================================================================
// Zavalishin / Cytomic TPT state-variable filter (stable under fast modulation).
struct SVF
{
    float ic1 = 0, ic2 = 0;
    void reset() { ic1 = ic2 = 0; }
    struct Coeffs { float a1, a2, a3, k; };
    static Coeffs make (float fc, float q, float sr)
    {
        fc = clampf (fc, 10.0f, 0.49f * sr);
        const float g = std::tan (kPi * fc / sr);
        const float k = 1.0f / std::max (0.3f, q);
        Coeffs c;
        c.a1 = 1.0f / (1.0f + g * (g + k));
        c.a2 = g * c.a1;
        c.a3 = g * c.a2;
        c.k = k;
        return c;
    }
    // returns low/high through references
    inline void tick (float v0, const Coeffs& c, float& low, float& high)
    {
        const float v3 = v0 - ic2;
        const float v1 = c.a1 * ic1 + c.a2 * v3;
        const float v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        low = v2;
        high = v0 - c.k * v1 - v2;
    }
};

//==============================================================================
// Delay-line pitch shifter: two crossfaded taps sweeping through a 60 ms window.
class PitchShifter
{
public:
    void prepare (float sampleRate)
    {
        sr = sampleRate;
        window = 0.06f * sr;
        line.prepare ((int) (window * 2.0f) + 8);
        reset();
    }
    void reset() { line.reset(); phase = 0.0f; }
    float process (float x, float ratio)
    {
        line.push (x);
        phase += (1.0f - ratio) / window;
        phase -= std::floor (phase);
        float p2 = phase + 0.5f; p2 -= std::floor (p2);
        const float g1 = 0.5f - 0.5f * std::cos (2.0f * kPi * phase);
        const float g2 = 0.5f - 0.5f * std::cos (2.0f * kPi * p2);
        return line.read (1.0f + phase * window) * g1
             + line.read (1.0f + p2 * window) * g2;
    }
private:
    DelayLine line;
    float sr = 44100.0f, window = 2646.0f, phase = 0.0f;
};

//==============================================================================
// Freeverb-style stereo reverb (Schroeder/Moorer comb + allpass network).
class Reverb
{
public:
    void prepare (float sampleRate)
    {
        const float s = sampleRate / 44100.0f;
        static const int combT[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        static const int apT[4]   = { 556, 441, 341, 225 };
        const int spread = 23;
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < 8; ++i) combs[ch][i].prepare ((int) ((combT[i] + ch * spread) * s));
            for (int i = 0; i < 4; ++i) aps[ch][i].prepare ((int) ((apT[i] + ch * spread) * s));
        }
    }
    void reset()
    {
        for (auto& c : combs) for (auto& x : c) x.clear();
        for (auto& c : aps)   for (auto& x : c) x.clear();
    }
    // size 0..1, damp 0..1. Input is mono-summed send, output stereo wet.
    void process (float in, float size, float damp, float& outL, float& outR)
    {
        const float fb = 0.70f + 0.28f * clampf (size, 0.0f, 1.0f);
        const float d = clampf (damp, 0.0f, 1.0f) * 0.4f;
        const float input = in * 0.015f;
        float o[2] = { 0, 0 };
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < 8; ++i) o[ch] += combs[ch][i].process (input, fb, d);
            for (int i = 0; i < 4; ++i) o[ch] = aps[ch][i].process (o[ch]);
        }
        outL = o[0];
        outR = o[1];
    }
private:
    struct Comb
    {
        std::vector<float> b; int idx = 0; float store = 0;
        void prepare (int n) { b.assign ((size_t) std::max (1, n), 0.0f); idx = 0; store = 0; }
        void clear() { std::fill (b.begin(), b.end(), 0.0f); store = 0; }
        float process (float x, float fb, float damp)
        {
            const float out = b[(size_t) idx];
            store = out * (1.0f - damp) + store * damp;
            b[(size_t) idx] = x + store * fb;
            if (++idx >= (int) b.size()) idx = 0;
            return out;
        }
    };
    struct Allpass
    {
        std::vector<float> b; int idx = 0;
        void prepare (int n) { b.assign ((size_t) std::max (1, n), 0.0f); idx = 0; }
        void clear() { std::fill (b.begin(), b.end(), 0.0f); }
        float process (float x)
        {
            const float bo = b[(size_t) idx];
            const float out = -x + bo;
            b[(size_t) idx] = x + bo * 0.5f;
            if (++idx >= (int) b.size()) idx = 0;
            return out;
        }
    };
    Comb combs[2][8];
    Allpass aps[2][4];
};

//==============================================================================
enum Mode
{
    XPAND = 0, NOVA, ORBIT, VOID_MODE, SHIFT, TUNNEL,
    ASCEND, INFINITY_MODE, PULSE, PHOTON, VACUUM, CRITICAL,
    NumModes
};

inline const char* modeName (int m)
{
    static const char* names[NumModes] = { "XPAND", "NOVA", "ORBIT", "VOID", "SHIFT", "TUNNEL",
                                           "ASCEND", "INFINITY", "PULSE", "PHOTON", "VACUUM", "CRITICAL" };
    return (m >= 0 && m < NumModes) ? names[m] : "?";
}

// Every effect setting. Defaults = completely neutral (dry signal passes untouched).
struct Settings
{
    float dry = 1.0f;
    float hpHz = 10.0f, hpQ = 0.707f;
    float lpHz = 22000.0f, lpQ = 0.707f;
    float pitchSemis = 0.0f, pitchMix = 0.0f;
    float flangerMix = 0.0f, flangerRate = 0.3f, flangerDepth = 0.5f, flangerFb = 0.3f;
    float crushMix = 0.0f, crushBits = 16.0f, crushHold = 1.0f;
    float gateDepth = 0.0f, gateBeats = 0.25f;
    float pumpDepth = 0.0f;
    float delaySend = 0.0f, delayBeats = 0.5f, delayFb = 0.35f, delayHpHz = 150.0f;
    float reverbSend = 0.0f, reverbSize = 0.7f, reverbDamp = 0.4f, shimmer = 0.0f;
    float width = 1.0f;
    float panDepth = 0.0f, panRate = 0.5f;
    float wet = 1.0f;

    static constexpr int numFloats = 29;
    float* data() { return &dry; }
    const float* data() const { return &dry; }
};
static_assert (sizeof (Settings) == sizeof (float) * Settings::numFloats, "Settings must be plain floats");

// The heart of the plugin: what each mode does as the knob goes from 0 to 1.
inline Settings settingsFor (int mode, float a)
{
    a = clampf (a, 0.0f, 1.0f);
    Settings s;
    const float fadeIn = clampf (a * 8.0f, 0.0f, 1.0f); // quick fade so 0% is truly dry

    switch (mode)
    {
        case XPAND: // wider, airier, thinner
            s.hpHz = expSweep (10.0f, 800.0f, a);
            s.width = 1.0f + 1.0f * a;
            s.reverbSend = 0.6f * a;
            s.reverbSize = 0.55f + 0.35f * a;
            s.delaySend = 0.25f * a; s.delayBeats = 0.75f; s.delayFb = 0.35f;
            break;

        case NOVA: // shimmering reverb bloom
            s.hpHz = expSweep (10.0f, 500.0f, a);
            s.reverbSend = 0.7f * a;
            s.reverbSize = 0.8f + 0.18f * a;
            s.reverbDamp = 0.25f;
            s.shimmer = 0.9f * a;
            s.dry = 1.0f - 0.35f * a;
            break;

        case ORBIT: // swirling flanger + auto-pan
            s.hpHz = expSweep (10.0f, 300.0f, a);
            s.flangerMix = 0.7f * fadeIn;
            s.flangerRate = 0.15f + 1.5f * a;
            s.flangerDepth = 0.3f + 0.7f * a;
            s.flangerFb = 0.3f + 0.35f * a;
            s.panDepth = 0.9f * a;
            s.panRate = 0.2f + 3.0f * a * a;
            s.reverbSend = 0.25f * a;
            break;

        case VOID_MODE: // dry disappears into a huge, thin wash
            s.dry = 1.0f - a;
            s.hpHz = expSweep (10.0f, 3000.0f, a);
            s.reverbSend = 1.2f * a;
            s.reverbSize = 0.88f + 0.11f * a;
            s.reverbDamp = 0.15f;
            s.width = 1.0f + 0.6f * a;
            break;

        case SHIFT: // straight pitch rise up to an octave
            s.pitchSemis = 12.0f * a;
            s.pitchMix = fadeIn;
            s.hpHz = expSweep (10.0f, 250.0f, a);
            break;

        case TUNNEL: // resonant band-pass that climbs
        {
            const float close  = clampf (a * 4.0f, 0.0f, 1.0f);
            const float centre = expSweep (250.0f, 7000.0f, a);
            s.hpHz = expSweep (10.0f, centre / 1.4f, close);
            s.lpHz = expSweep (22000.0f, centre * 1.4f, close);
            s.hpQ = s.lpQ = 0.707f + 3.0f * a;
            s.delaySend = 0.3f * a; s.delayBeats = 0.5f; s.delayFb = 0.4f;
            s.reverbSend = 0.2f * a;
            break;
        }

        case ASCEND: // classic riser: pitch up, thin out, echoes build
            s.pitchSemis = 12.0f * std::pow (a, 1.5f);
            s.pitchMix = fadeIn;
            s.hpHz = expSweep (10.0f, 1000.0f, a);
            s.delaySend = 0.5f * a; s.delayBeats = 0.5f; s.delayFb = 0.3f + 0.45f * a;
            s.reverbSend = 0.35f * a;
            break;

        case INFINITY_MODE: // echoes that pile up towards endless feedback
            s.delaySend = 1.0f * a;
            s.delayBeats = 0.75f;
            s.delayFb = 0.35f + 0.6f * a;
            s.delayHpHz = expSweep (150.0f, 1500.0f, a);
            s.dry = 1.0f - 0.5f * a;
            s.reverbSend = 0.25f * a;
            s.hpHz = expSweep (10.0f, 200.0f, a);
            break;

        case PULSE: // tempo gate that speeds up: 1/4 > 1/8 > 1/16 > 1/32
        {
            const int step = std::min (3, (int) (a * 4.0f));
            static const float beats[4] = { 1.0f, 0.5f, 0.25f, 0.125f };
            s.gateBeats = beats[step];
            s.gateDepth = clampf (a * 2.0f, 0.0f, 1.0f);
            s.hpHz = expSweep (10.0f, 400.0f, a);
            s.reverbSend = 0.15f * a;
            break;
        }

        case PHOTON: // lo-fi crush + fast metallic flange
            s.crushMix = fadeIn * (0.4f + 0.6f * a);
            s.crushBits = 14.0f - 10.0f * a;
            s.crushHold = 1.0f + 15.0f * a * a;
            s.flangerMix = 0.5f * fadeIn;
            s.flangerRate = 3.0f + 5.0f * a;
            s.flangerDepth = 0.5f;
            s.flangerFb = 0.7f;
            s.hpHz = expSweep (10.0f, 300.0f, a);
            break;

        case VACUUM: // low-pass closes down with quarter-note pumping
            s.lpHz = expSweep (22000.0f, 350.0f, a);
            s.lpQ = 0.707f + 2.0f * a;
            s.pumpDepth = 0.9f * a;
            s.reverbSend = 0.2f * a;
            break;

        case CRITICAL: // everything at once
        {
            const int step = std::min (3, (int) (a * 4.0f));
            static const float beats[4] = { 1.0f, 0.5f, 0.25f, 0.125f };
            s.hpHz = expSweep (10.0f, 600.0f, a);
            s.pitchSemis = 12.0f * a; s.pitchMix = fadeIn * 0.7f;
            s.flangerMix = 0.4f * a; s.flangerRate = 0.5f + 2.0f * a; s.flangerFb = 0.5f;
            s.delaySend = 0.4f * a; s.delayBeats = 0.5f; s.delayFb = 0.45f + 0.3f * a;
            s.reverbSend = 0.6f * a; s.reverbSize = 0.85f; s.shimmer = 0.5f * a;
            s.gateDepth = clampf ((a - 0.25f) * 1.0f, 0.0f, 0.7f); s.gateBeats = beats[step];
            s.width = 1.0f + a;
            s.dry = 1.0f - 0.3f * a;
            break;
        }
        default: break;
    }
    return s;
}

//==============================================================================
class BuildUpEngine
{
public:
    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        for (int ch = 0; ch < 2; ++ch)
        {
            pitch[ch].prepare (sr);
            flanger[ch].prepare ((int) (0.02f * sr));
            delay[ch].prepare ((int) (4.0f * sr)); // room for 1 beat at 15 BPM
        }
        shimmerShift.prepare (sr);
        reverb.prepare (sr);
        smoothCoef = std::exp (-1.0f / (0.04f * sr)); // ~40 ms parameter glide
        reset();
    }

    void reset()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            pitch[ch].reset(); flanger[ch].reset(); delay[ch].reset();
            hp[ch].reset(); lp[ch].reset(); delayHp[ch].reset();
            crushHeld[ch] = 0.0f;
        }
        shimmerShift.reset();
        reverb.reset();
        shimmerFb = 0.0f;
        crushCounter = 0.0f;
        lfoFlanger = lfoPan = 0.0f;
        cur = settingsFor (mode, amount);
    }

    void setMode (int m)        { mode = std::max (0, std::min ((int) NumModes - 1, m)); }
    void setAmount (float a)    { amount = clampf (a, 0.0f, 1.0f); }
    void setTempo (double bpm)  { if (bpm > 1.0) tempo = (float) bpm; }
    // Call at the start of each block while the host is playing (ppq = position in beats).
    void syncToHost (double ppq) { beatPos = ppq; }

    int getMode() const { return mode; }

    void process (float* L, float* R, int numSamples)
    {
        const Settings target = settingsFor (mode, amount);
        float* c = cur.data();
        const float* t = target.data();
        const float beatsPerSample = tempo / (60.0f * sr);

        for (int n = 0; n < numSamples; ++n)
        {
            // --- smooth every setting towards its target
            for (int i = 0; i < Settings::numFloats; ++i)
                c[i] = t[i] + (c[i] - t[i]) * smoothCoef;
            const Settings& s = cur;

            const float inL = L[n], inR = R[n];
            float x[2] = { inL, inR };

            // --- pitch shift (crossfaded with dry path inside the chain)
            if (s.pitchMix > 1.0e-4f)
            {
                const float ratio = std::pow (2.0f, s.pitchSemis / 12.0f);
                for (int ch = 0; ch < 2; ++ch)
                    x[ch] = lerpf (x[ch], pitch[ch].process (x[ch], ratio), s.pitchMix);
            }
            else
            {
                for (int ch = 0; ch < 2; ++ch) pitch[ch].process (x[ch], 1.0f);
            }

            // --- filters
            const auto hpC = SVF::make (s.hpHz, s.hpQ, sr);
            const auto lpC = SVF::make (s.lpHz, s.lpQ, sr);
            const bool lpActive = s.lpHz < 0.45f * sr;
            // fade the high-pass in from fully bypassed, so 0% is bit-transparent
            const float hpBlend = clampf ((s.hpHz - 10.0f) / 20.0f, 0.0f, 1.0f);
            for (int ch = 0; ch < 2; ++ch)
            {
                float lo, hi;
                hp[ch].tick (x[ch], hpC, lo, hi);
                x[ch] = lerpf (x[ch], hi, hpBlend);
                lp[ch].tick (x[ch], lpC, lo, hi);
                if (lpActive) x[ch] = lo;
            }

            // --- flanger
            lfoFlanger += s.flangerRate / sr;
            lfoFlanger -= std::floor (lfoFlanger);
            for (int ch = 0; ch < 2; ++ch)
            {
                float ph = lfoFlanger + (ch == 0 ? 0.0f : 0.25f);
                ph -= std::floor (ph);
                const float lfo = 0.5f - 0.5f * std::cos (2.0f * kPi * ph);
                const float dMs = 0.3f + 6.0f * s.flangerDepth * lfo;
                const float wet = flanger[ch].read (dMs * 0.001f * sr);
                flanger[ch].push (softClip (x[ch] + wet * s.flangerFb));
                x[ch] = x[ch] * (1.0f - 0.5f * s.flangerMix) + wet * s.flangerMix;
            }

            // --- bitcrush / sample-rate reduction
            if (s.crushMix > 1.0e-4f)
            {
                crushCounter += 1.0f;
                const bool grab = crushCounter >= s.crushHold;
                if (grab) crushCounter -= std::max (1.0f, s.crushHold);
                const float levels = std::pow (2.0f, s.crushBits);
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (grab) crushHeld[ch] = std::round (x[ch] * levels) / levels;
                    x[ch] = lerpf (x[ch], crushHeld[ch], s.crushMix);
                }
            }

            // --- tempo gate and pump
            float gain = 1.0f;
            if (s.gateDepth > 1.0e-4f)
            {
                double g = beatPos / std::max (0.03125f, s.gateBeats);
                const float ph = (float) (g - std::floor (g));
                // smooth-edged square: on for first half
                const float edge = 0.04f;
                float on;
                if (ph < 0.5f - edge)      on = 1.0f;
                else if (ph < 0.5f)        on = (0.5f - ph) / edge;
                else if (ph < 1.0f - edge) on = 0.0f;
                else                       on = (ph - (1.0f - edge)) / edge;
                gain *= 1.0f - s.gateDepth * (1.0f - on);
            }
            if (s.pumpDepth > 1.0e-4f)
            {
                const float ph = (float) (beatPos - std::floor (beatPos));
                const float duck = std::exp (-ph * 6.0f);  // hit on every beat, recover
                const float attack = clampf (ph * 60.0f, 0.0f, 1.0f); // avoid click
                gain *= 1.0f - s.pumpDepth * duck * attack;
            }
            x[0] *= gain; x[1] *= gain;

            // --- tempo-synced ping-pong-ish delay (send)
            float dl = 0, dr = 0;
            {
                const float dSamples = s.delayBeats * 60.0f / tempo * sr;
                dl = delay[0].read (dSamples);
                dr = delay[1].read (dSamples);
                const auto dhC = SVF::make (s.delayHpHz, 0.6f, sr);
                float lo, hiL, hiR;
                delayHp[0].tick (dl, dhC, lo, hiL);
                delayHp[1].tick (dr, dhC, lo, hiR);
                // cross feedback gives a gentle ping-pong spread
                delay[0].push (softClip (x[0] * s.delaySend + hiR * s.delayFb));
                delay[1].push (softClip (x[1] * s.delaySend + hiL * s.delayFb));
            }

            // --- reverb (send) with optional shimmer feedback
            float rl = 0, rr = 0;
            {
                const float send = 0.5f * (x[0] + x[1]) * s.reverbSend + shimmerFb;
                reverb.process (send, s.reverbSize, s.reverbDamp, rl, rr);
                const float shifted = shimmerShift.process (0.5f * (rl + rr), 2.0f);
                shimmerFb = softClip (shifted * s.shimmer * 0.25f);
            }

            // --- mix: processed dry + effect returns
            float outL = x[0] * s.dry + (dl + rl * 3.0f) * s.wet;
            float outR = x[1] * s.dry + (dr + rr * 3.0f) * s.wet;

            // --- stereo width (mid/side)
            const float mid = 0.5f * (outL + outR);
            const float side = 0.5f * (outL - outR) * s.width;
            outL = mid + side;
            outR = mid - side;

            // --- auto-pan (equal power)
            if (s.panDepth > 1.0e-4f)
            {
                lfoPan += s.panRate / sr;
                lfoPan -= std::floor (lfoPan);
                const float p = s.panDepth * std::sin (2.0f * kPi * lfoPan); // -1..1
                const float ang = (p + 1.0f) * 0.25f * kPi;
                outL *= std::cos (ang) * 1.41421356f;
                outR *= std::sin (ang) * 1.41421356f;
            }

            // safety only: catches runaway levels, leaves normal audio untouched
            L[n] = clampf (outL, -4.0f, 4.0f);
            R[n] = clampf (outR, -4.0f, 4.0f);

            beatPos += beatsPerSample;
        }
    }

private:
    float sr = 44100.0f, tempo = 120.0f, smoothCoef = 0.999f;
    double beatPos = 0.0;
    int mode = XPAND;
    float amount = 0.0f;
    Settings cur;

    PitchShifter pitch[2], shimmerShift;
    DelayLine flanger[2], delay[2];
    SVF hp[2], lp[2], delayHp[2];
    Reverb reverb;
    float shimmerFb = 0.0f, crushCounter = 0.0f, crushHeld[2] = { 0, 0 };
    float lfoFlanger = 0.0f, lfoPan = 0.0f;
};

} // namespace riseup
