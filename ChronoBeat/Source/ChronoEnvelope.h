// ChronoEnvelope.h - envelope model, slot bank and factory presets (no JUCE dependency).
//
// Every envelope spans 1 bar (x = 0..4 beats). y is normalised 0..1:
//   Time envelopes:   y = 1 is real time, y = 0 is 8 beats (2 bars) in the past.
//   Volume envelopes: y = 1 is full volume, y = 0 is silence.
// A segment's shape belongs to the point it ends on (point i shapes the line i-1 -> i).

#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>

namespace cb
{
constexpr int kNumSlots = 36;
constexpr int kMaxPoints = 128;
constexpr float kBarBeats = 4.0f;
constexpr float kTimeRangeBeats = 8.0f;

enum CurveType
{
    Single = 0, Double, AltSingle, AltDouble, Hold, Stairs, SmoothStairs, Pulse, Wave, HalfSine, NumCurves
};

inline const char* curveName (int c)
{
    static const char* n[NumCurves] = { "Single curve", "Double curve", "Alt single curve", "Alt double curve",
                                        "Hold", "Stairs", "Smooth stairs", "Pulse", "Wave", "Half sine" };
    return (c >= 0 && c < NumCurves) ? n[c] : "?";
}

struct Point
{
    float x = 0, y = 1, tension = 0; // tension -1..1
    int type = Single;
};

inline float clamp01 (float v) { return std::min (1.0f, std::max (0.0f, v)); }

// exponential bend: a = 0 is a straight line
inline float bend (float t, float tension)
{
    const float a = tension * 10.0f;
    if (std::fabs (a) < 1.0e-3f) return t;
    return (std::exp (a * t) - 1.0f) / (std::exp (a) - 1.0f);
}

inline int stepsFor (float tension) { return 2 + (int) std::lround ((tension + 1.0f) * 7.0f); } // 2..16

// shape 0..1 -> 0..1 for each curve type
inline float shape (int type, float t, float k)
{
    t = clamp01 (t);
    switch (type)
    {
        case Single:    return bend (t, k);
        case AltSingle: return 1.0f - bend (1.0f - t, k);
        case Double:
            return t < 0.5f ? 0.5f * bend (t * 2.0f, k) : 0.5f + 0.5f * (1.0f - bend (2.0f - t * 2.0f, k));
        case AltDouble:
            return t < 0.5f ? 0.5f * (1.0f - bend (1.0f - t * 2.0f, k)) : 0.5f + 0.5f * bend (t * 2.0f - 1.0f, k);
        case Hold:      return t >= 1.0f ? 1.0f : 0.0f;
        case Stairs:
        {
            const int n = stepsFor (k);
            return std::min (1.0f, std::floor (t * n) / (float) (n - 1 > 0 ? n - 1 : 1));
        }
        case SmoothStairs:
        {
            const int n = stepsFor (k);
            const float u = t * n;
            const float fl = std::floor (u);
            float fr = u - fl;
            fr = fr * fr * (3.0f - 2.0f * fr);
            return std::min (1.0f, (fl + fr) / (float) n);
        }
        case Pulse:
        {
            const int n = stepsFor (k);
            if (t >= 1.0f) return 1.0f;
            return std::fmod (t * n, 1.0f) < 0.5f ? 1.0f : 0.0f;
        }
        case Wave:
        {
            const int n = stepsFor (k) / 2;
            return 0.5f - 0.5f * std::cos (3.14159265f * t * (2 * n + 1));
        }
        case HalfSine:
        {
            const float s = std::sin (t * 3.14159265f * 0.5f);
            return k >= 0 ? std::pow (s, 1.0f + k * 3.0f) : 1.0f - std::pow (1.0f - s, 1.0f - k * 3.0f);
        }
        default: return t;
    }
}

//==============================================================================
struct Envelope
{
    int num = 2;
    Point pts[kMaxPoints];

    Envelope() { setFlat (1.0f); }

    void setFlat (float y)
    {
        num = 2;
        pts[0] = { 0.0f, y, 0.0f, Single };
        pts[1] = { kBarBeats, y, 0.0f, Single };
    }

    // keep points ordered, inside the bar, first at 0 and last at 4 beats
    void tidy()
    {
        num = std::max (2, std::min (num, kMaxPoints));
        std::stable_sort (pts, pts + num, [] (const Point& a, const Point& b) { return a.x < b.x; });
        for (int i = 0; i < num; ++i)
        {
            pts[i].x = std::min (kBarBeats, std::max (0.0f, pts[i].x));
            pts[i].y = clamp01 (pts[i].y);
            pts[i].tension = std::min (1.0f, std::max (-1.0f, pts[i].tension));
            if (pts[i].type < 0 || pts[i].type >= NumCurves) pts[i].type = Single;
        }
        pts[0].x = 0.0f;
        pts[num - 1].x = kBarBeats;
    }

    float eval (float x) const
    {
        if (num <= 0) return 1.0f;
        if (x <= pts[0].x) return pts[0].y;
        for (int i = 1; i < num; ++i)
        {
            if (x < pts[i].x)
            {
                const Point& a = pts[i - 1];
                const Point& b = pts[i];
                const float w = b.x - a.x;
                if (w <= 1.0e-6f) return b.y;
                return a.y + (b.y - a.y) * shape (b.type, (x - a.x) / w, b.tension);
            }
        }
        return pts[num - 1].y;
    }

    bool addPoint (const Point& p)
    {
        if (num >= kMaxPoints) return false;
        pts[num++] = p;
        tidy();
        return true;
    }

    void removePoint (int i)
    {
        if (i <= 0 || i >= num - 1) return; // the two end points stay
        for (int k = i; k < num - 1; ++k) pts[k] = pts[k + 1];
        --num;
    }
};

struct SlotSettings
{
    bool link = false, keyHeld = false, oneShot = false;
    int triggerSync = 0;   // index into kSyncBeats
    int positionSync = 0;
    char name[32] = { 0 };

    void setName (const char* s)
    {
        std::strncpy (name, s, sizeof (name) - 1);
        name[sizeof (name) - 1] = 0;
    }
};

// Off, 1/4, 1/2, 1, 2, 4 beats
constexpr int kNumSync = 6;
inline float syncBeats (int i)
{
    static const float b[kNumSync] = { 0.0f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f };
    return b[(i >= 0 && i < kNumSync) ? i : 0];
}
inline const char* syncName (int i)
{
    static const char* n[kNumSync] = { "Off", "1/4 beat", "1/2 beat", "1 beat", "2 beats", "4 beats" };
    return n[(i >= 0 && i < kNumSync) ? i : 0];
}

struct Bank
{
    Envelope time[kNumSlots];
    Envelope vol[kNumSlots];
    SlotSettings timeSet[kNumSlots];
    SlotSettings volSet[kNumSlots];
};

//==============================================================================
// Factory presets
namespace presets
{
// y for a time offset in beats (0 = real time)
inline float off (float beats) { return 1.0f - beats / kTimeRangeBeats; }

struct Builder
{
    Envelope& e;
    explicit Builder (Envelope& env) : e (env) { e.num = 0; }
    Builder& p (float x, float y, int type = Single, float tension = 0.0f)
    {
        if (e.num < kMaxPoints) e.pts[e.num++] = { x, y, tension, type };
        return *this;
    }
    // jump: a hold step at x to y
    Builder& jump (float x, float y) { return p (x, y, Hold); }
    void done() { e.tidy(); }
};

// repeat the chunk that starts at `from` every `len` beats until `to`
inline void repeatChunk (Builder& b, float from, float to, float len)
{
    for (float x = from; x < to - 1.0e-4f; x += len)
        b.jump (x, off (x - from));
}

inline void timePreset (int i, Envelope& e, SlotSettings& s)
{
    Builder b (e);
    switch (i)
    {
        case 0:  s.setName ("Normal"); b.p (0, off (0)).p (4, off (0)); break;
        case 1:  s.setName ("Half speed"); b.p (0, off (0)).p (2, off (1)).jump (2, off (0)).p (4, off (1)); break;
        case 2:  s.setName ("Half time (bar)"); b.p (0, off (0)).p (4, off (2)); break;
        case 3:  s.setName ("Tape stop"); b.p (0, off (0)).p (2, off (0)).p (4, off (1), Single, 0.2f); break;
        case 4:  s.setName ("Reverse beats");
                 b.p (0, off (0));
                 for (int k = 0; k < 4; ++k) { b.jump ((float) k, off (0)); b.p (k + 1.0f, off (2)); }
                 break;
        case 5:  s.setName ("Repeat half bar"); b.p (0, off (0)).p (2, off (0)).jump (2, off (2)).p (4, off (2)); break;
        case 6:  s.setName ("Repeat beat 1"); b.p (0, off (0)); repeatChunk (b, 0, 4, 1.0f); b.p (4, off (3)); break;
        case 7:  s.setName ("Stutter 1/8 end"); b.p (0, off (0)).p (2, off (0)); repeatChunk (b, 2, 4, 0.5f); b.p (4, off (1.5f)); break;
        case 8:  s.setName ("Roll 1/16 end"); b.p (0, off (0)).p (3, off (0)); repeatChunk (b, 3, 4, 0.25f); b.p (4, off (0.75f)); break;
        case 9:  s.setName ("Triplet stutter"); b.p (0, off (0)).p (2, off (0)); repeatChunk (b, 2, 4, 1.0f / 3.0f); b.p (4, off (5.0f / 3.0f)); break;
        case 10: s.setName ("Build roll");
                 b.p (0, off (0));
                 repeatChunk (b, 0, 2, 0.5f);
                 for (float x = 2; x < 3 - 1e-4f; x += 0.25f) b.jump (x, off (x - 2));
                 for (float x = 3; x < 4 - 1e-4f; x += 0.125f) b.jump (x, off (x - 3));
                 b.p (4, off (0.875f));
                 break;
        case 11: s.setName ("Slow down"); b.p (0, off (0)).p (4, off (2), Single, 0.2f); break;
        case 12: s.setName ("Speed up"); b.p (0, off (1)).p (4, off (0)); break;
        case 13: s.setName ("Backspin"); b.p (0, off (0)).p (3, off (0)).p (4, off (2.0f), Single, 0.3f); break;
        case 14: s.setName ("Scratch"); b.p (0, off (0)).p (2, off (0)).p (4, off (0.5f), Wave, 0.0f); break;
        case 15: s.setName ("Glitch");
                 b.p (0, off (0)).jump (0.75f, off (0.75f)).jump (1.0f, off (0)).jump (1.5f, off (0.5f)).jump (1.75f, off (0.75f))
                  .jump (2.0f, off (0)).jump (2.5f, off (0.5f)).p (3.0f, off (0.5f)).jump (3.0f, off (1.0f)).jump (3.25f, off (1.25f))
                  .jump (3.5f, off (1.5f)).jump (3.75f, off (1.75f)).p (4, off (1.75f));
                 break;
        case 16: s.setName ("Reverse bar end"); b.p (0, off (0)).p (2, off (0)).p (4, off (4)); break;
        case 17: s.setName ("Pitch down 3/4"); b.p (0, off (0)).p (4, off (1)); break; // 0.75x speed
        default: s.setName ("Empty"); b.p (0, off (0)).p (4, off (0)); break;
    }
    b.done();
}

inline void gate (Builder& b, float from, float to, float len, float duty, float low = 0.0f)
{
    for (float x = from; x < to - 1.0e-4f; x += len)
    {
        b.jump (x, 1.0f);
        b.jump (x + len * duty, low);
    }
}

inline void volPreset (int i, Envelope& e, SlotSettings& s)
{
    Builder b (e);
    switch (i)
    {
        case 0:  s.setName ("Normal"); b.p (0, 1).p (4, 1); break;
        case 1:  s.setName ("Gate 1/8"); b.p (0, 1); gate (b, 0, 4, 0.5f, 0.5f); b.p (4, 0); break;
        case 2:  s.setName ("Gate 1/16"); b.p (0, 1); gate (b, 0, 4, 0.25f, 0.5f); b.p (4, 0); break;
        case 3:  s.setName ("Sidechain 1/4");
                 b.p (0, 0);
                 for (int k = 0; k < 4; ++k) { b.jump ((float) k, 0.0f); b.p (k + 0.5f, 1.0f, Single, -0.45f); }
                 b.p (4, 1);
                 break;
        case 4:  s.setName ("Sidechain soft");
                 b.p (0, 0.35f);
                 for (int k = 0; k < 4; ++k) { b.jump ((float) k, 0.35f); b.p (k + 0.75f, 1.0f, Single, -0.3f); }
                 b.p (4, 1);
                 break;
        case 5:  s.setName ("Trance gate");
        {
            static const int pat[16] = { 1,0,1,1, 0,1,1,0, 1,0,1,1, 0,1,0,1 };
            b.p (0, 1);
            for (int k = 0; k < 16; ++k) b.jump (k * 0.25f, pat[k] ? 1.0f : 0.0f);
            b.p (4, pat[15] ? 1.0f : 0.0f);
            break;
        }
        case 6:  s.setName ("Fade in bar"); b.p (0, 0).p (4, 1, Single, 0.3f); break;
        case 7:  s.setName ("Fade out bar"); b.p (0, 1).p (4, 0, Single, -0.3f); break;
        case 8:  s.setName ("Offbeats only");
                 b.p (0, 0);
                 for (int k = 0; k < 4; ++k) { b.jump ((float) k, 0.0f); b.jump (k + 0.5f, 1.0f); }
                 b.p (4, 1);
                 break;
        case 9:  s.setName ("Mute 2nd half"); b.p (0, 1).p (2, 1).jump (2, 0).p (4, 0); break;
        case 10: s.setName ("Swing gate");
                 b.p (0, 1);
                 for (int k = 0; k < 4; ++k) { b.jump ((float) k, 1.0f); b.jump (k + 0.42f, 0.0f); b.jump (k + 0.66f, 1.0f); b.jump (k + 0.9f, 0.0f); }
                 b.p (4, 0);
                 break;
        case 11: s.setName ("Stutter gate end"); b.p (0, 1).p (3, 1); gate (b, 3, 4, 0.125f, 0.5f); b.p (4, 0); break;
        case 12: s.setName ("Tremolo"); b.p (0, 1).p (4, 0.2f, Wave, 0.0f); break;
        case 13: s.setName ("Pump heavy");
                 b.p (0, 0);
                 for (int k = 0; k < 4; ++k) { b.jump ((float) k, 0.0f); b.p (k + 0.9f, 1.0f, Single, 0.4f); }
                 b.p (4, 1);
                 break;
        case 14: s.setName ("Build gate");
                 b.p (0, 1);
                 gate (b, 0, 2, 0.5f, 0.5f);
                 gate (b, 2, 3, 0.25f, 0.5f);
                 gate (b, 3, 4, 0.125f, 0.5f);
                 b.p (4, 0);
                 break;
        case 15: s.setName ("Silence"); b.p (0, 0).p (4, 0); break;
        case 16: s.setName ("Beat 1 only"); b.p (0, 1).p (1, 1).jump (1, 0).p (4, 0); break;
        case 17: s.setName ("Dotted gate");
                 b.p (0, 1);
                 for (float x = 0; x < 4 - 1e-4f; x += 0.75f) { b.jump (x, 1.0f); b.jump (std::min (4.0f, x + 0.375f), 0.0f); }
                 b.p (4, 0);
                 break;
        default: s.setName ("Empty"); b.p (0, 1).p (4, 1); break;
    }
    b.done();
}

inline void loadFactory (Bank& bank)
{
    for (int i = 0; i < kNumSlots; ++i)
    {
        bank.timeSet[i] = SlotSettings();
        bank.volSet[i] = SlotSettings();
        timePreset (i, bank.time[i], bank.timeSet[i]);
        volPreset (i, bank.vol[i], bank.volSet[i]);
    }
}
} // namespace presets
} // namespace cb
