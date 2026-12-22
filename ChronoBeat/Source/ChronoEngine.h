// ChronoEngine.h - real-time time & volume manipulation engine (no JUCE dependency).
//
// Audio goes into a rolling buffer (at least 2 bars). The active Time envelope says how far
// back in that buffer to play from at each point of the bar, so slopes change speed/pitch,
// steps repeat or jump, and rising slopes play in reverse. The active Volume envelope then
// shapes the level.

#pragma once
#include "ChronoEnvelope.h"
#include <atomic>
#include <cmath>
#include <vector>

namespace cb
{
struct EngineParams
{
    int timeSlot = 0, volSlot = 0;      // slots chosen from the UI / automation (0-based)
    float timeMix = 1.0f, volMix = 1.0f;
    float attackMs = 0.0f, releaseMs = 0.0f, tension = 0.0f; // -1..1
    float scratchBeats = 0.0f;          // extra time offset from the scratch clock (0..8)
    bool hold = false;
    int holdMode = 0;                   // 0 = Last bar, 1 = Next bar
    bool triggerFromMidi = true;
    bool clickReduction = true;
    bool removeDC = false;
    bool hq = false;
};

struct MidiEvent { int offset; int note; bool on; };

class Engine
{
public:
    // MIDI note numbers (FL Studio names: C1 = 12, C4 = 48)
    static constexpr int kVolNoteBase = 12;
    static constexpr int kTimeNoteBase = 48;

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        // 2 bars at 40 BPM = 12 s, plus room for scratching
        int size = 1;
        while (size < (int) (sr * 16.0f)) size <<= 1;
        for (auto& b : ring) b.assign ((size_t) size, 0.0f);
        mask = size - 1;
        for (auto& b : holdBuf) b.assign ((size_t) (sr * 8.0f) + 8, 0.0f);
        reset();
    }

    void reset()
    {
        for (auto& b : ring) std::fill (b.begin(), b.end(), 0.0f);
        writePos = 0; filled = 0;
        gain = 1.0f;
        xfade = 0; prevOffset = 0.0;
        dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.0f;
        holdState = HoldOff; holdWasOn = false;
        time.reset(); vol.reset();
        internalBeat = 0.0;
    }

    void setBank (const Bank& b) { bank = b; }
    const Bank& getBank() const { return bank; }

    // for the UI
    std::atomic<int> activeTimeSlot { 0 }, activeVolSlot { 0 };
    std::atomic<int> pendingTimeSlot { -1 }, pendingVolSlot { -1 };
    std::atomic<float> timeX { -1.0f }, volX { -1.0f };

    void process (float* L, float* R, int n, double ppqAtStart, double beatsPerSample, bool hostPlaying,
                  const MidiEvent* events, int numEvents, const EngineParams& p)
    {
        if (hostPlaying) internalBeat = ppqAtStart;
        double beat = internalBeat;
        const double samplesPerBeat = 1.0 / beatsPerSample;
        const float attK = p.attackMs > 0.01f ? std::exp (-1.0f / (p.attackMs * 0.001f * sr)) : 0.0f;
        const float relK = p.releaseMs > 0.01f ? std::exp (-1.0f / (p.releaseMs * 0.001f * sr)) : 0.0f;
        const float tensExp = std::pow (2.0f, -p.tension * 2.0f);
        const int holdLen = std::max (16, std::min ((int) holdBuf[0].size() - 4, (int) std::lround (4.0 * samplesPerBeat)));

        // slot choice from the UI/automation
        if (p.timeSlot != time.base) { time.base = p.timeSlot; requestSlot (time, true, p.timeSlot, beat, -1); }
        if (p.volSlot != vol.base)   { vol.base = p.volSlot;   requestSlot (vol, false, p.volSlot, beat, -1); }

        // hold button edges
        if (p.hold && ! holdWasOn)
        {
            holdPos = 0;
            if (p.holdMode == 0)
            {
                // Last: copy the bar that just played
                for (int i = 0; i < holdLen; ++i)
                    for (int c = 0; c < 2; ++c)
                        holdBuf[c][(size_t) i] = ring[c][(size_t) ((writePos - holdLen + i) & mask)];
                holdState = filled >= holdLen ? HoldLoop : HoldOff;
            }
            else holdState = HoldRecord;
        }
        if (! p.hold) holdState = HoldOff;
        holdWasOn = p.hold;

        int e = 0;
        for (int i = 0; i < n; ++i)
        {
            // ---- MIDI
            while (e < numEvents && events[e].offset <= i)
            {
                handleMidi (events[e], beat, p);
                ++e;
            }

            // ---- pending slot changes / one-shots
            updateSlot (time, true, beat);
            updateSlot (vol, false, beat);

            // ---- input (or the held bar)
            float in[2] = { L[i], R != nullptr ? R[i] : L[i] };
            if (holdState == HoldRecord)
            {
                holdBuf[0][(size_t) holdPos] = in[0];
                holdBuf[1][(size_t) holdPos] = in[1];
                if (++holdPos >= holdLen) { holdPos = 0; holdState = HoldLoop; }
            }
            else if (holdState == HoldLoop)
            {
                in[0] = holdBuf[0][(size_t) holdPos];
                in[1] = holdBuf[1][(size_t) holdPos];
                if (++holdPos >= holdLen) holdPos = 0;
            }

            ring[0][(size_t) writePos] = in[0];
            ring[1][(size_t) writePos] = in[1];
            const int newest = writePos;
            writePos = (writePos + 1) & mask;
            if (filled < mask) ++filled;

            // ---- where we are inside each slot's bar
            const float xt = envX (time, true, beat);
            const float xv = envX (vol, false, beat);

            // ---- time stage
            float offBeats = (1.0f - bank.time[time.active].eval (xt)) * kTimeRangeBeats;
            offBeats = std::min (16.0f, offBeats + p.scratchBeats);
            double offSamples = offBeats * samplesPerBeat;
            offSamples = std::min (offSamples, (double) (mask - 8));

            if (p.clickReduction && std::fabs (offSamples - prevOffset) > 48.0)
            {
                xfadeFrom = prevOffset;  // keep the old read head going while we fade
                xfade = xfadeLen();
            }
            prevOffset = offSamples;

            float out[2];
            for (int c = 0; c < 2; ++c)
            {
                float wet = read (c, newest, offSamples, p.hq);
                if (xfade > 0)
                {
                    const float g = (float) xfade / (float) xfadeLen();
                    wet = wet * (1.0f - g) + read (c, newest, xfadeFrom, p.hq) * g;
                }
                out[c] = in[c] + (wet - in[c]) * p.timeMix;
            }
            if (xfade > 0) --xfade;
            // the old head keeps playing forward at normal speed during the fade (offset stays fixed)

            // ---- volume stage
            float target = clamp01 (bank.vol[vol.active].eval (xv));
            target = std::pow (target, tensExp);
            const float k = target > gain ? attK : relK;
            gain = target + (gain - target) * k;
            const float vg = 1.0f - p.volMix + p.volMix * gain;
            out[0] *= vg; out[1] *= vg;

            // ---- DC removal
            if (p.removeDC)
                for (int c = 0; c < 2; ++c)
                {
                    const float y = out[c] - dcX[c] + 0.9995f * dcY[c];
                    dcX[c] = out[c]; dcY[c] = y; out[c] = y;
                }

            L[i] = out[0];
            if (R != nullptr) R[i] = out[1];

            beat += beatsPerSample;
            lastTX = xt; lastVX = xv;
        }
        while (e < numEvents) handleMidi (events[e++], beat, p);

        internalBeat = beat;
        activeTimeSlot = time.active; activeVolSlot = vol.active;
        pendingTimeSlot = time.pending; pendingVolSlot = vol.pending;
        timeX = lastTX; volX = lastVX;
    }

private:
    struct SlotState
    {
        int base = 0;          // from UI / automation
        int active = 0;        // what is playing
        int pending = -1;      // waiting for trigger sync
        double pendingAt = 0;  // beat the pending slot starts
        double startBeat = 0;  // when the active slot started
        double oneShotEnd = -1;
        int heldNote = -1;     // MIDI note holding a key-held slot
        void reset() { active = base; pending = -1; startBeat = 0; oneShotEnd = -1; heldNote = -1; }
    };

    enum HoldState { HoldOff, HoldRecord, HoldLoop };

    int xfadeLen() const { return std::max (16, (int) (0.004f * sr)); }

    SlotSettings& settingsFor (bool isTime, int slot) { return isTime ? bank.timeSet[slot] : bank.volSet[slot]; }

    void requestSlot (SlotState& s, bool isTime, int slot, double beat, int note)
    {
        slot = std::max (0, std::min (kNumSlots - 1, slot));
        const auto& set = settingsFor (isTime, slot);
        const float q = syncBeats (set.triggerSync);
        double at = beat;
        if (q > 0.0f) at = std::ceil (beat / q - 1.0e-9) * q;
        s.pending = slot;
        s.pendingAt = at;
        s.heldNote = (note >= 0 && set.keyHeld) ? note : -1;

        // linked slots pull their partner along
        if (set.link)
        {
            SlotState& other = isTime ? vol : time;
            other.pending = slot;
            other.pendingAt = at;
            other.heldNote = -1;
        }
    }

    void updateSlot (SlotState& s, bool isTime, double beat)
    {
        if (s.pending >= 0 && beat >= s.pendingAt)
        {
            s.active = s.pending;
            s.pending = -1;
            const auto& set = settingsFor (isTime, s.active);
            const float ps = syncBeats (set.positionSync);
            s.startBeat = ps > 0.0f ? std::floor (beat / ps + 1.0e-9) * ps : beat;
            s.oneShotEnd = set.oneShot ? s.startBeat + kBarBeats : -1.0;
        }
        if (s.oneShotEnd >= 0 && beat >= s.oneShotEnd)
        {
            s.oneShotEnd = -1;
            s.active = 0; // one-shots fall back to slot 1
            s.startBeat = beat;
        }
    }

    float envX (const SlotState& s, bool isTime, double beat)
    {
        const auto& set = settingsFor (isTime, s.active);
        double x;
        if (set.positionSync == 0) x = std::fmod (beat, (double) kBarBeats);
        else x = std::fmod (beat - s.startBeat, (double) kBarBeats);
        if (x < 0) x += kBarBeats;
        return (float) x;
    }

    void handleMidi (const MidiEvent& ev, double beat, const EngineParams& p)
    {
        if (! p.triggerFromMidi) return;
        const bool isVol = ev.note >= kVolNoteBase && ev.note < kVolNoteBase + kNumSlots;
        const bool isTime = ev.note >= kTimeNoteBase && ev.note < kTimeNoteBase + kNumSlots;
        if (! isVol && ! isTime) return;
        SlotState& s = isTime ? time : vol;
        const int slot = ev.note - (isTime ? kTimeNoteBase : kVolNoteBase);
        if (ev.on) requestSlot (s, isTime, slot, beat, ev.note);
        else if (s.heldNote == ev.note)
        {
            s.heldNote = -1;
            requestSlot (s, isTime, s.base, beat, -1); // key released: back to the chosen slot
            s.pendingAt = beat;
        }
    }

    float read (int c, int newest, double offSamples, bool hq) const
    {
        const double pos = (double) newest - offSamples;
        const double fl = std::floor (pos);
        const float f = (float) (pos - fl);
        const int i0 = (int) fl;
        const auto& b = ring[c];
        auto at = [&] (int k) { return b[(size_t) ((i0 + k) & mask)]; };
        if (! hq) return at (0) + (at (1) - at (0)) * f;
        // 4-point Hermite
        const float xm1 = at (-1), x0 = at (0), x1 = at (1), x2 = at (2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    float sr = 44100.0f;
    std::vector<float> ring[2], holdBuf[2];
    int mask = 0, writePos = 0, filled = 0;
    float gain = 1.0f;
    int xfade = 0;
    double xfadeFrom = 0, prevOffset = 0;
    float dcX[2] = { 0, 0 }, dcY[2] = { 0, 0 };
    HoldState holdState = HoldOff;
    bool holdWasOn = false;
    int holdPos = 0;
    double internalBeat = 0;
    float lastTX = 0, lastVX = 0;
    SlotState time, vol;
    Bank bank;
};

} // namespace cb
