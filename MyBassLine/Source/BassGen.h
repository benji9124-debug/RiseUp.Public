// BassGen.h - house bassline generator (no JUCE dependency).
//
// A pattern is a monophonic list of notes on a 16th-note grid. Pitches are
// stored in semitones relative to the key's root, already snapped to the scale,
// so changing the key just transposes and changing the scale re-maps the notes.

#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

namespace mbl
{
constexpr int kMaxNotes = 256;
constexpr int kStepsPerBar = 16;

//==============================================================================
enum Style { TechHouse = 0, DeepHouse, NumStyles };

inline const char* styleName (int s)
{
    static const char* n[NumStyles] = { "Tech House", "Deep House" };
    return (s >= 0 && s < NumStyles) ? n[s] : "?";
}

struct ScaleDef { const char* name; int n; int semis[7]; };

inline const ScaleDef& scaleDef (int i)
{
    static const ScaleDef s[] = {
        { "Minor",            7, { 0, 2, 3, 5, 7, 8, 10 } },
        { "Dorian",           7, { 0, 2, 3, 5, 7, 9, 10 } },
        { "Phrygian",         7, { 0, 1, 3, 5, 7, 8, 10 } },
        { "Harmonic Minor",   7, { 0, 2, 3, 5, 7, 8, 11 } },
        { "Major",            7, { 0, 2, 4, 5, 7, 9, 11 } },
        { "Mixolydian",       7, { 0, 2, 4, 5, 7, 9, 10 } },
        { "Minor Pentatonic", 5, { 0, 3, 5, 7, 10, 0, 0 } },
        { "Major Pentatonic", 5, { 0, 2, 4, 7, 9, 0, 0 } },
    };
    const int count = (int) (sizeof (s) / sizeof (s[0]));
    return s[(i >= 0 && i < count) ? i : 0];
}
constexpr int kNumScales = 8;

inline const char* keyName (int k)
{
    static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n[((k % 12) + 12) % 12];
}

inline int floorDiv (int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }
inline int posMod (int a, int b)   { return ((a % b) + b) % b; }

// semitone of an absolute scale degree (degree 0 = root, 7 = octave in a 7-note scale)
inline int semiOfDegree (int deg, const ScaleDef& s)
{
    return s.semis[posMod (deg, s.n)] + 12 * floorDiv (deg, s.n);
}

// nearest scale degree to a semitone (ties go down)
inline int degreeOf (int semi, const ScaleDef& s)
{
    int best = 0, bestDist = 1000;
    const int oct = floorDiv (semi, 12);
    for (int o = oct - 1; o <= oct + 1; ++o)
        for (int i = 0; i < s.n; ++i)
        {
            const int cand = s.semis[i] + 12 * o;
            const int d = std::abs (cand - semi);
            if (d < bestDist || (d == bestDist && cand < semiOfDegree (best, s)))
            {
                bestDist = d;
                best = i + o * s.n;
            }
        }
    return best;
}

inline int snap (int semi, const ScaleDef& s) { return semiOfDegree (degreeOf (semi, s), s); }

//==============================================================================
struct Note
{
    int step = 0;     // start, in 16th steps from pattern start
    int len = 1;      // length in 16th steps
    int semi = 0;     // semitones from the key root
    int vel = 100;    // 1..127
    bool locked = false;
};

struct Pattern
{
    int bars = 4;
    int num = 0;
    Note notes[kMaxNotes];

    int lengthSteps() const { return bars * kStepsPerBar; }
    void clear() { num = 0; }
    void add (const Note& n) { if (num < kMaxNotes) notes[num++] = n; }

    void sortAndFix()
    {
        std::sort (notes, notes + num, [] (const Note& a, const Note& b) { return a.step < b.step; });
        // monophonic: one note per step, no overlaps, nothing past the end
        int w = 0;
        const int L = lengthSteps();
        for (int i = 0; i < num; ++i)
        {
            if (notes[i].step < 0 || notes[i].step >= L) continue;
            if (w > 0 && notes[w - 1].step == notes[i].step)
            {
                if (notes[i].locked && ! notes[w - 1].locked) notes[w - 1] = notes[i];
                continue;
            }
            notes[w++] = notes[i];
        }
        num = w;
        for (int i = 0; i < num; ++i)
        {
            const int limit = (i + 1 < num ? notes[i + 1].step : L) - notes[i].step;
            notes[i].len = std::max (1, std::min (notes[i].len, limit));
            notes[i].vel = std::max (1, std::min (127, notes[i].vel));
        }
    }

    int numLocked() const
    {
        int c = 0;
        for (int i = 0; i < num; ++i) c += notes[i].locked ? 1 : 0;
        return c;
    }
};

struct GenParams
{
    int style = TechHouse;
    int scale = 0;
    int bars = 4;
    float density = 0.5f;    // how busy
    float movement = 0.4f;   // how far the line moves from the root / chord changes
    float octaves = 0.4f;    // octave jumps
    float length = 0.3f;     // staccato .. legato
    float variation = 0.5f;  // end-of-phrase fills
};

// Re-map pitches when the scale changes (degree-for-degree when both are 7-note scales).
inline void remapScale (Pattern& p, int oldScale, int newScale)
{
    const auto& a = scaleDef (oldScale);
    const auto& b = scaleDef (newScale);
    for (int i = 0; i < p.num; ++i)
    {
        if (a.n == b.n) p.notes[i].semi = semiOfDegree (degreeOf (p.notes[i].semi, a), b);
        else            p.notes[i].semi = snap (p.notes[i].semi, b);
    }
}

// Change the pattern length: longer repeats the existing line, shorter cuts it.
inline Pattern resizeBars (const Pattern& p, int newBars)
{
    Pattern out;
    out.bars = newBars;
    const int L = out.lengthSteps();
    const int old = std::max (1, p.lengthSteps());
    for (int start = 0; start < L; start += old)
        for (int i = 0; i < p.num; ++i)
            if (p.notes[i].step + start < L) { Note n = p.notes[i]; n.step += start; out.add (n); }
    out.sortAndFix();
    return out;
}

//==============================================================================
class Generator
{
public:
    explicit Generator (uint32_t seed = 1) : rng (seed) {}
    void reseed (uint32_t seed) { rng.seed (seed); }

    // Fresh roll. Locked notes in `previous` stay exactly where they are.
    Pattern generate (const GenParams& p, const Pattern& previous)
    {
        Pattern out;
        out.bars = p.bars;
        if (p.style == DeepHouse) genDeep (p, out);
        else                      genTech (p, out);
        mergeLocks (out, previous, p);
        return out;
    }

    // Variation of the current pattern: some notes move, change pitch, drop out or appear.
    Pattern mutate (const GenParams& p, const Pattern& cur)
    {
        const auto& sc = scaleDef (p.scale);
        Pattern out = cur;
        out.bars = cur.bars;
        Pattern tmp; tmp.bars = cur.bars;
        const int L = cur.lengthSteps();
        std::vector<bool> used ((size_t) L, false);
        for (int i = 0; i < cur.num; ++i) used[(size_t) cur.notes[i].step] = true;

        for (int i = 0; i < out.num; ++i)
        {
            Note n = out.notes[i];
            if (n.locked) { tmp.add (n); continue; }
            const float r = rnd();
            if (r < 0.12f) continue; // drop
            if (r < 0.40f)
            {
                n.semi = pickTechInterval (p, sc, false);
            }
            else if (r < 0.52f)
            {
                const int ns = n.step + (chance (0.5f) ? 1 : -1);
                if (ns >= 0 && ns < L && ! used[(size_t) ns]) n.step = ns;
            }
            tmp.add (n);
        }
        // a few new notes on free off-beats
        for (int s = 2; s < L; s += 4)
            if (! used[(size_t) s] && chance (0.18f + 0.2f * p.density))
            {
                Note n; n.step = s; n.len = 1; n.semi = pickTechInterval (p, sc, false); n.vel = 112;
                tmp.add (n);
            }
        tmp.sortAndFix();
        return tmp;
    }

    // Build a pattern from imported MIDI notes (times in beats, absolute MIDI pitches).
    struct RawNote { double startBeats, lengthBeats; int midi; int vel; };
    static Pattern fromMidi (const std::vector<RawNote>& raw, int key, int scale)
    {
        Pattern out;
        const auto& sc = scaleDef (scale);
        if (raw.empty()) { out.bars = 4; return out; }
        int minNote = 127;
        double end = 0.0;
        for (auto& r : raw) { minNote = std::min (minNote, r.midi); end = std::max (end, r.startBeats + r.lengthBeats); }
        const int k = floorDiv (minNote - key, 12);
        const int endSteps = (int) std::ceil (end * 4.0 - 0.01);
        out.bars = 1;
        while (out.bars < 16 && out.bars * kStepsPerBar < endSteps) out.bars *= 2;

        // keep the lowest note when several start on the same step
        std::vector<RawNote> sorted = raw;
        std::sort (sorted.begin(), sorted.end(), [] (const RawNote& a, const RawNote& b)
                   { return a.startBeats < b.startBeats || (a.startBeats == b.startBeats && a.midi < b.midi); });
        for (auto& r : sorted)
        {
            Note n;
            n.step = (int) std::lround (r.startBeats * 4.0);
            n.len = std::max (1, (int) std::lround (r.lengthBeats * 4.0));
            n.semi = snap (r.midi - key - 12 * k, sc);
            n.vel = r.vel;
            if (n.step < out.lengthSteps()) out.add (n);
            if (out.num >= kMaxNotes) break;
        }
        out.sortAndFix();
        return out;
    }

private:
    std::mt19937 rng;

    float rnd() { return std::uniform_real_distribution<float> (0.0f, 1.0f) (rng); }
    bool chance (float p) { return rnd() < p; }
    int irand (int lo, int hi) { return std::uniform_int_distribution<int> (lo, hi) (rng); }
    static float clamp01 (float x) { return std::min (1.0f, std::max (0.0f, x)); }

    int pickWeighted (const float* w, int n)
    {
        float total = 0;
        for (int i = 0; i < n; ++i) total += std::max (0.0f, w[i]);
        if (total <= 0) return 0;
        float r = rnd() * total;
        for (int i = 0; i < n; ++i)
        {
            r -= std::max (0.0f, w[i]);
            if (r <= 0) return i;
        }
        return n - 1;
    }

    // Tech house: root-heavy, octave pops, occasional 5th / b7 / 3rd / 4th.
    int pickTechInterval (const GenParams& p, const ScaleDef& sc, bool firstOfBar)
    {
        if (firstOfBar && chance (0.85f)) return 0;
        static const int iv[] = { 0, 12, 7, -2, 3, 5, -5, 10 };
        const float mv = p.movement, oc = p.octaves;
        const float w[] = { 1.0f, 0.1f + 0.9f * oc, 0.05f + 0.4f * mv, 0.03f + 0.35f * mv,
                            0.02f + 0.22f * mv, 0.02f + 0.2f * mv, 0.12f * mv, 0.15f * oc * mv };
        return snap (iv[pickWeighted (w, 8)], sc);
    }

    // degree-based chord tones for deep house, relative to a chord root degree
    int pickDeepInterval (const GenParams& p, const ScaleDef& sc, int chordRootSemi)
    {
        const int rootDeg = degreeOf (chordRootSemi, sc);
        const float mv = p.movement, oc = p.octaves;
        // root, octave, fifth, third, seventh below, sixth/ninth colour
        const int degOffsets[] = { 0, sc.n, 4 * sc.n / 7, 2 * sc.n / 7, -1, sc.n + 1 };
        const float w[] = { 1.0f, 0.08f + 0.7f * oc, 0.3f + 0.25f * mv, 0.05f + 0.35f * mv,
                            0.04f + 0.3f * mv, 0.12f * mv * oc };
        const int choice = pickWeighted (w, 6);
        int off = degOffsets[choice];
        if (sc.n == 5 && choice == 2) off = 3; // the fifth in a pentatonic scale
        if (sc.n == 5 && choice == 3) off = 1;
        return semiOfDegree (rootDeg + off, sc);
    }

    // ---------------------------------------------------------------- rhythm
    // weights for the 4 sixteenths of a beat
    void makeCell (bool* cell, int len, const float* posW, float dens, int mustHaveA, int mustHaveB)
    {
        for (int tries = 0; tries < 50; ++tries)
        {
            int count = 0;
            for (int i = 0; i < len; ++i)
            {
                cell[i] = chance (clamp01 (posW[i % 4] * dens));
                count += cell[i] ? 1 : 0;
            }
            if (count >= 2 && (cell[mustHaveA] || cell[mustHaveB])) return;
        }
        for (int i = 0; i < len; ++i) cell[i] = (i % 4 == 2);
    }

    // ---------------------------------------------------------------- tech house
    void genTech (const GenParams& p, Pattern& out)
    {
        const auto& sc = scaleDef (p.scale);
        const int bars = std::max (1, p.bars);

        // 1) half-bar rhythm cell, bar = cell + slightly mutated cell
        static const float posW[4] = { 0.05f, 0.30f, 0.92f, 0.42f };
        const float dens = 0.35f + 1.1f * p.density;
        bool cell[8];
        makeCell (cell, 8, posW, dens, 2, 6);
        bool bar[16];
        for (int i = 0; i < 8; ++i) { bar[i] = cell[i]; bar[i + 8] = cell[i]; }
        for (int i = 8; i < 16; ++i)
            if (chance (0.18f)) bar[i] = bar[i] ? chance (0.4f) : chance (clamp01 (posW[i % 4] * dens));

        // 2) pitches: second half mostly echoes the first
        int pitch[16];
        bool firstDone = false;
        for (int i = 0; i < 16; ++i)
        {
            if (! bar[i]) continue;
            if (i >= 8 && bar[i - 8] && chance (0.7f)) { pitch[i] = pitch[i - 8]; continue; }
            pitch[i] = pickTechInterval (p, sc, ! firstDone);
            firstDone = true;
        }

        // 3) lengths + velocity for one bar
        Pattern one; one.bars = 1;
        for (int i = 0; i < 16; ++i)
        {
            if (! bar[i]) continue;
            Note n;
            n.step = i;
            n.semi = pitch[i];
            n.len = 1;
            if (chance (p.length * 0.7f)) n.len = 2;
            if (chance (p.length * 0.3f)) n.len = 3;
            const int pos = i % 4;
            n.vel = pos == 2 ? irand (110, 122) : pos == 0 ? irand (96, 106) : irand (84, 100);
            one.add (n);
        }
        one.sortAndFix();

        // 4) motif: 1 bar, or 2 bars with an answering variation
        Pattern motif = one;
        if (bars >= 2 && chance (0.45f))
        {
            motif.bars = 2;
            for (int i = 0; i < one.num; ++i)
            {
                Note n = one.notes[i];
                n.step += 16;
                if (chance (0.25f)) n.semi = pickTechInterval (p, sc, false);
                if (chance (0.1f)) continue; // leave a gap now and then
                motif.add (n);
            }
            motif.sortAndFix();
        }

        // 5) repeat across bars, with optional chord movement
        out.clear();
        const int mlen = motif.lengthSteps();
        for (int start = 0; start < bars * 16; start += mlen)
            for (int i = 0; i < motif.num; ++i)
            {
                Note n = motif.notes[i];
                n.step += start;
                out.add (n);
            }
        out.sortAndFix();

        static const int shifts[] = { 5, -2, 3, -4 };
        auto shiftBar = [&] (int b, int amount)
        {
            for (int i = 0; i < out.num; ++i)
                if (out.notes[i].step / 16 == b) out.notes[i].semi = snap (out.notes[i].semi + amount, sc);
        };
        if (bars == 2 && chance (p.movement * 0.35f)) shiftBar (1, shifts[irand (0, 3)]);
        if (bars >= 4 && chance (p.movement * 0.7f))
        {
            const int s = shifts[irand (0, 3)];
            for (int b = 2; b < bars; b += 4) shiftBar (b, s);   // 3rd bar of every 4-bar phrase
        }

        // 6) long patterns: the second half answers the first with small changes
        if (bars >= 8)
            for (int i = 0; i < out.num; ++i)
                if (out.notes[i].step >= out.lengthSteps() / 2 && chance (0.12f + 0.15f * p.movement))
                    out.notes[i].semi = pickTechInterval (p, sc, false);

        // 7) end-of-phrase fills (every 8 bars in long patterns)
        if (bars >= 2 && chance (p.variation))
            addFill (p, out, chance (p.variation * 0.6f) ? 8 : 4, true);
        if (bars == 16 && chance (p.variation))
            addFillAt (p, out, 8 * 16, chance (p.variation * 0.6f) ? 8 : 4, true);
    }

    // ---------------------------------------------------------------- deep house
    int chordRoot (int diatonicDeg, const ScaleDef& sc)
    {
        // chord roots are chosen diatonically in a 7-note frame, then snapped
        int semi;
        if (sc.n == 7) semi = semiOfDegree (diatonicDeg, sc);
        else
        {
            static const ScaleDef minor = { "m", 7, { 0, 2, 3, 5, 7, 8, 10 } };
            static const ScaleDef major = { "M", 7, { 0, 2, 4, 5, 7, 9, 11 } };
            semi = snap (semiOfDegree (diatonicDeg, sc.semis[1] == 3 ? minor : major), sc);
        }
        if (semi > 7) semi -= 12; // keep chord roots in the bass register
        return semi;
    }

    void genDeep (const GenParams& p, Pattern& out)
    {
        const auto& sc = scaleDef (p.scale);
        const int bars = std::max (1, p.bars);

        // 1) chord progression (diatonic degrees)
        static const int progs[][4] = {
            { 0, 0, 0, 0 }, { 0, 0, 3, 3 }, { 0, 0, 5, 6 },                 // calm
            { 0, 6, 5, 6 }, { 0, 5, 3, 4 }, { 0, 3, 6, 5 }, { 0, 4, 5, 3 }, // moving
            { 0, 3, 0, 4 }, { 0, 5, 0, 6 }
        };
        int pi;
        if (p.movement < 0.3f) pi = irand (0, 2);
        else if (p.movement < 0.6f) pi = chance (0.5f) ? irand (1, 2) : irand (3, 8);
        else pi = irand (3, 8);
        int chord[16];
        for (int b = 0; b < 16; ++b)
        {
            if (bars == 1) chord[b] = 0;
            else if (bars == 2) chord[b] = (b == 0) ? 0 : (progs[pi][2] != 0 ? progs[pi][2] : progs[pi][1]);
            else if (bars == 4) chord[b] = progs[pi][b % 4];
            else chord[b] = progs[pi][(b / 2) % 4];   // 8 and 16 bars: 2 bars per chord
        }

        // 2) one-bar rhythm, reused with small mutations
        static const float posW[4] = { 0.5f, 0.12f, 0.72f, 0.35f };
        const float dens = 0.3f + 0.9f * p.density;
        bool rhythm[16];
        makeCell (rhythm, 16, posW, dens, 0, 2);
        // interval "slot" choice per rhythm position (reapplied to each chord)
        int slotChoice[16];
        for (int i = 0; i < 16; ++i) slotChoice[i] = -1;

        out.clear();
        for (int b = 0; b < bars; ++b)
        {
            bool r[16];
            for (int i = 0; i < 16; ++i)
            {
                r[i] = rhythm[i];
                if (b > 0 && chance (0.15f))
                    r[i] = rhythm[i] ? chance (0.7f) : chance (clamp01 (posW[i % 4] * dens));
            }
            if (! r[0] && ! r[2]) r[rhythm[0] ? 0 : 2] = true;

            const int root = chordRoot (chord[b], sc);
            const int nextRoot = chordRoot (chord[(b + 1) % bars], sc);
            bool first = true;
            for (int i = 0; i < 16; ++i)
            {
                if (! r[i]) continue;
                Note n;
                n.step = b * 16 + i;
                if (first) { n.semi = root; first = false; }
                else
                {
                    if (slotChoice[i] == -1 || chance (0.3f)) slotChoice[i] = pickDeepInterval (p, sc, 0);
                    // re-voice the stored interval relative to this bar's chord root
                    const int rel = slotChoice[i];
                    n.semi = snap (root + rel, sc);
                }
                const int pos = i % 4;
                n.vel = pos == 0 ? irand (104, 116) : pos == 2 ? irand (100, 114) : irand (86, 100);
                n.len = 16; // trimmed to the gap below
                out.add (n);
            }

            // approach note into the next chord
            if (nextRoot != root && chance (0.25f + p.movement * 0.5f))
            {
                const int s = b * 16 + (chance (0.5f) ? 14 : 15);
                const int dir = nextRoot > root ? -1 : 1;
                Note n;
                n.step = s;
                n.semi = semiOfDegree (degreeOf (nextRoot, sc) + dir, sc);
                n.vel = 96;
                n.len = 2;
                out.add (n);
            }
        }
        out.sortAndFix();

        // 3) lengths: deep house sits longer; `length` controls how legato
        for (int i = 0; i < out.num; ++i)
        {
            const int gap = (i + 1 < out.num ? out.notes[i + 1].step : out.lengthSteps()) - out.notes[i].step;
            const float f = 0.35f + 0.65f * p.length;
            out.notes[i].len = std::max (1, std::min (gap, (int) std::lround (gap * f)));
            if (gap >= 4 && p.length < 0.3f) out.notes[i].len = std::min (out.notes[i].len, 2);
        }

        if (bars >= 2 && chance (p.variation * 0.8f))
            addFill (p, out, 4, false);
        if (bars == 16 && chance (p.variation * 0.8f))
            addFillAt (p, out, 8 * 16, 4, false);
    }

    // ---------------------------------------------------------------- fills
    void addFill (const GenParams& p, Pattern& out, int steps, bool tech)
    {
        addFillAt (p, out, out.lengthSteps(), steps, tech);
    }

    // fill the `steps` sixteenths that end at step `endStep`
    void addFillAt (const GenParams& p, Pattern& out, int endStep, int steps, bool tech)
    {
        const auto& sc = scaleDef (p.scale);
        const int L = endStep;
        const int from = L - steps;
        // remove old notes in the fill zone
        Pattern keep; keep.bars = out.bars;
        int lastSemi = 0;
        for (int i = 0; i < out.num; ++i)
        {
            const int st = out.notes[i].step;
            if (st < from || st >= L) keep.add (out.notes[i]);
            if (st < from) lastSemi = out.notes[i].semi;
        }
        static const float posW[4] = { 0.55f, 0.6f, 0.95f, 0.7f };
        int semi = lastSemi;
        int added = 0;
        for (int s = from; s < L; ++s)
        {
            if (! chance (posW[s % 4] * (0.6f + 0.4f * p.density))) continue;
            Note n;
            n.step = s;
            // climb: root, fifth, octave and back, or step up the scale
            if (tech)
            {
                static const int climb[] = { 0, 7, 12, 10, 12, 7, 15, 12 };
                n.semi = snap (climb[added % 8] + (chance (0.2f) ? -12 : 0), sc);
            }
            else
            {
                semi = semiOfDegree (degreeOf (semi, sc) + (chance (0.7f) ? 1 : -1), sc);
                if (semi > 14) semi -= 12;
                n.semi = semi;
            }
            n.len = 1;
            n.vel = (s % 4 == 2) ? 118 : 100;
            keep.add (n);
            ++added;
        }
        keep.sortAndFix();
        out = keep;
    }

    // ---------------------------------------------------------------- locks
    static void mergeLocks (Pattern& out, const Pattern& previous, const GenParams&)
    {
        if (previous.numLocked() == 0) return;
        Pattern merged; merged.bars = out.bars;
        const int L = out.lengthSteps();
        std::vector<bool> blocked ((size_t) L, false);
        for (int i = 0; i < previous.num; ++i)
        {
            const Note& n = previous.notes[i];
            if (! n.locked || n.step >= L) continue;
            for (int s = n.step; s < std::min (L, n.step + n.len); ++s) blocked[(size_t) s] = true;
            merged.add (n);
        }
        for (int i = 0; i < out.num; ++i)
            if (! blocked[(size_t) out.notes[i].step]) merged.add (out.notes[i]);
        merged.sortAndFix();
        out = merged;
    }
};

} // namespace mbl
