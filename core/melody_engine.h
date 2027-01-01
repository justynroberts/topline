// MIT License - Copyright (c) 2026 Fintonlabs
// Melody engine: key and chord detection from notes, and rule-based EDM
// melody generation. Header-only C++17, no JUCE, deterministic per seed.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace melody {

// ---------------------------------------------------------------- random
// Own generator so a seed gives the same melody on every platform.
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x1234567ull) { next(); next(); }
    uint64_t next() {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    double uni() { return (double)(next() >> 11) * (1.0 / 9007199254740992.0); }
    int range(int lo, int hi) { return lo + (int)(uni() * (hi - lo + 1)); } // inclusive
    bool chance(double p) { return uni() < p; }
    int pick(const std::vector<double>& w) {
        double t = 0;
        for (double x : w) t += x;
        if (t <= 0) return 0;
        double r = uni() * t;
        for (size_t i = 0; i < w.size(); ++i) { r -= w[i]; if (r < 0) return (int)i; }
        return (int)w.size() - 1;
    }
};

// ---------------------------------------------------------------- theory
static const int kMinorScale[7] = {0, 2, 3, 5, 7, 8, 10};
static const int kMajorScale[7] = {0, 2, 4, 5, 7, 9, 11};
static const char* const kNoteNames[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

struct Key {
    int tonic = 9; // pitch class
    bool minor = true;
};

// Spelled the way the key is usually written: G# minor but Ab major, and flats inside flat keys.
inline const char* tonicName(int tonic, bool minor) {
    static const char* const mn[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B"};
    static const char* const mj[12] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    return (minor ? mn : mj)[((tonic % 12) + 12) % 12];
}
inline bool usesFlats(const Key& k) {
    static const bool mn[12] = {true, false, true, true, false, true, false, true, false, false, true, false};
    static const bool mj[12] = {false, true, false, true, false, true, false, false, true, false, true, false};
    return (k.minor ? mn : mj)[k.tonic];
}
inline std::string keyName(const Key& k) { return std::string(tonicName(k.tonic, k.minor)) + (k.minor ? "m" : ""); }

inline int floorDiv(int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }

// Scale degree (0 = tonic, 7 = tonic an octave up, negatives below) to semitones from the tonic.
inline int degToSemis(const Key& k, int d) {
    int o = floorDiv(d, 7), i = d - o * 7;
    return o * 12 + (k.minor ? kMinorScale : kMajorScale)[i];
}
inline int tonicMidi(const Key& k) { return k.tonic <= 4 ? 72 + k.tonic : 60 + k.tonic; }
inline int degToMidi(const Key& k, int d) { return tonicMidi(k) + degToSemis(k, d); }
inline int degToPc(const Key& k, int d) { return ((k.tonic + degToSemis(k, d)) % 12 + 12) % 12; }
// The scale degree a MIDI note is, or the nearest one when it is not in the key.
inline int midiToDeg(const Key& k, int pitch) {
    int rel = pitch - tonicMidi(k), o = floorDiv(rel, 12), r = rel - o * 12, best = 0;
    const int* sc = k.minor ? kMinorScale : kMajorScale;
    for (int i = 1; i < 7; ++i) if (std::abs(sc[i] - r) < std::abs(sc[best] - r)) best = i;
    return o * 7 + best;
}

struct Chord {
    int root = 0;      // pitch class
    uint16_t mask = 0; // chord-tone pitch classes
    bool minor = false, dim = false;
};
inline bool inChord(const Chord& c, int pc) { return (c.mask >> (pc % 12)) & 1; }
// A scale note one semitone above a chord tone clashes when it is held.
inline bool isAvoid(const Chord& c, int pc) { return !inChord(c, pc) && inChord(c, (pc + 11) % 12); }
inline std::string chordName(const Chord& c) { return std::string(kNoteNames[c.root]) + (c.dim ? "dim" : c.minor ? "m" : ""); }
inline std::string chordName(const Chord& c, const Key& k) {
    static const char* const flat[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
    static const char* const sharp[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return std::string((usesFlats(k) ? flat : sharp)[c.root]) + (c.dim ? "dim" : c.minor ? "m" : "");
}

inline Chord makeTriad(int root, int third, int fifth) {
    Chord c;
    c.root = root % 12;
    c.mask = (uint16_t)((1u << c.root) | (1u << ((root + third) % 12)) | (1u << ((root + fifth) % 12)));
    c.minor = third == 3;
    c.dim = fifth == 6;
    return c;
}
// degree is 0-based (0 = I/i).
inline Chord diatonicTriad(const Key& k, int degree) {
    int r = degToSemis(k, degree), t = degToSemis(k, degree + 2) - r, f = degToSemis(k, degree + 4) - r;
    return makeTriad(k.tonic + r, t, f);
}

// ---------------------------------------------------------------- detection
struct TimedNote {
    double start = 0, len = 0; // in beats
    int pitch = 60;
};
struct KeyGuess {
    Key key;
    double score = 0;
};
struct Detection {
    std::vector<KeyGuess> keys; // best first
    std::vector<Chord> chords;  // one per bar
    int bars = 0;
};

inline Chord detectBarChord(const double w[12], int bassPc, bool& found) {
    double total = 0;
    for (int i = 0; i < 12; ++i) total += w[i];
    found = total > 0;
    Chord best;
    double bestScore = -1e9;
    static const int shapes[3][2] = {{4, 7}, {3, 7}, {3, 6}};
    for (int root = 0; root < 12; ++root)
        for (int s = 0; s < 3; ++s) {
            Chord c = makeTriad(root, shapes[s][0], shapes[s][1]);
            double in = 0;
            for (int pc = 0; pc < 12; ++pc) if (inChord(c, pc)) in += w[pc];
            double sc = in - 0.6 * (total - in) + (bassPc == root ? 0.25 * total : 0.0) + 0.1 * w[root];
            if (s == 2) sc -= 0.15 * total;
            if (sc > bestScore) { bestScore = sc; best = c; }
        }
    return best;
}

// Ranks all 24 keys for a duration-weighted pitch-class histogram and the loop's chords (may be empty).
inline std::vector<KeyGuess> rankKeys(const double hist[12], const std::vector<Chord>& chords) {
    static const double majP[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
    static const double minP[12] = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
    std::vector<KeyGuess> keys;
    const bool anyChord = !chords.empty();
    auto corr = [&](const double* prof, int tonic) {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += hist[i]; my += prof[i]; }
        mx /= 12; my /= 12;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i) {
            double x = hist[(i + tonic) % 12] - mx, y = prof[i] - my;
            sxy += x * y; sxx += x * x; syy += y * y;
        }
        return (sxx > 0 && syy > 0) ? sxy / std::sqrt(sxx * syy) : 0.0;
    };
    for (int t = 0; t < 12; ++t)
        for (int m = 0; m < 2; ++m) {
            KeyGuess g;
            g.key = {t, m == 1};
            g.score = corr(m ? minP : majP, t);
            // Notes outside the key's scale count against it. A raised seventh in
            // minor (the major V chord) is common, so it costs half.
            double total = 0, outside = 0;
            for (int pc = 0; pc < 12; ++pc) {
                total += hist[pc];
                int rel = (pc - t + 12) % 12;
                bool in = false;
                for (int i = 0; i < 7; ++i) in = in || (m ? kMinorScale : kMajorScale)[i] == rel;
                if (!in) outside += hist[pc] * (m && rel == 11 ? 0.5 : 1.0);
            }
            if (total > 0) g.score -= 4.0 * outside / total;
            // Relative major and minor share every note, so the profile alone cannot
            // separate them. Where the loop starts, ends and rests does.
            if (anyChord) {
                auto isTonic = [&](const Chord& c) { return c.root == t && c.minor == g.key.minor && !c.dim; };
                int tonicBars = 0;
                for (auto& c : chords) tonicBars += isTonic(c);
                g.score += 0.3 * tonicBars / (double)chords.size();
                if (isTonic(chords.front())) g.score += 0.14;
                if (isTonic(chords.back())) g.score += 0.10;
                if (g.key.minor) g.score += 0.04; // dance music leans minor
            }
            keys.push_back(g);
        }
    std::stable_sort(keys.begin(), keys.end(), [](const KeyGuess& a, const KeyGuess& b) { return a.score > b.score; });
    return keys;
}

inline Detection detect(const std::vector<TimedNote>& notes, int beatsPerBar = 4) {
    Detection det;
    double end = 0;
    for (auto& n : notes) end = std::max(end, n.start + n.len);
    det.bars = std::max(1, (int)std::ceil(end / beatsPerBar - 1e-6));

    double hist[12] = {0};
    for (auto& n : notes) hist[((n.pitch % 12) + 12) % 12] += n.len;

    Chord prev = makeTriad(0, 4, 7);
    bool anyChord = false;
    for (int b = 0; b < det.bars; ++b) {
        double w[12] = {0};
        double b0 = b * beatsPerBar, b1 = b0 + beatsPerBar;
        int low = 999;
        double lowW = 0;
        for (auto& n : notes) {
            double ov = std::min(b1, n.start + n.len) - std::max(b0, n.start);
            if (ov <= 0) continue;
            w[((n.pitch % 12) + 12) % 12] += ov;
            if (n.pitch < low || (n.pitch == low && ov > lowW)) { low = n.pitch; lowW = ov; }
        }
        bool found = false;
        Chord c = detectBarChord(w, low == 999 ? -1 : low % 12, found);
        if (found) { prev = c; anyChord = true; }
        det.chords.push_back(prev);
    }

    det.keys = rankKeys(hist, anyChord ? det.chords : std::vector<Chord>());
    return det;
}

// What a chord track played into the plug-in says: the notes carry song positions, so each
// bar of an eight-bar loop keeps the chord from the last time that bar went by.
struct LoopDetection {
    bool any = false;
    std::vector<KeyGuess> keys;
    std::vector<Chord> chords; // eight, or empty
};

inline LoopDetection detectLoop(const std::vector<TimedNote>& notes, int beatsPerBar = 4, int loopBars = 8) {
    LoopDetection out;
    if (notes.empty()) return out;
    std::vector<long> latest((size_t)loopBars, -1000000000L);
    auto barsOf = [&](const TimedNote& n, long& b0, long& b1) {
        b0 = (long)std::floor(n.start / beatsPerBar + 1e-9);
        b1 = (long)std::floor((n.start + std::max(n.len, 1e-3) - 1e-6) / beatsPerBar);
        b1 = std::min(b1, b0 + 4 * loopBars);
    };
    long newest = -1000000000L;
    for (auto& n : notes) {
        long b0, b1;
        barsOf(n, b0, b1);
        for (long b = b0; b <= b1; ++b) {
            size_t slot = (size_t)(((b % loopBars) + loopBars) % loopBars);
            latest[slot] = std::max(latest[slot], b);
            newest = std::max(newest, b);
        }
    }
    double hist[12] = {0};
    std::vector<Chord> slots((size_t)loopBars);
    std::vector<bool> have((size_t)loopBars, false);
    for (int s = 0; s < loopBars; ++s) {
        long bar = latest[(size_t)s];
        if (bar < newest - 2 * loopBars + 1) continue; // too old to trust
        double w[12] = {0}, lowW = 0;
        int low = 999;
        double b0 = (double)bar * beatsPerBar, b1 = b0 + beatsPerBar;
        for (auto& n : notes) {
            double ov = std::min(b1, n.start + n.len) - std::max(b0, n.start);
            if (ov <= 0) continue;
            int pc = ((n.pitch % 12) + 12) % 12;
            w[pc] += ov;
            hist[pc] += ov;
            if (n.pitch < low || (n.pitch == low && ov > lowW)) { low = n.pitch; lowW = ov; }
        }
        bool found = false;
        Chord c = detectBarChord(w, low == 999 ? -1 : low % 12, found);
        if (found) { slots[(size_t)s] = c; have[(size_t)s] = true; out.any = true; }
    }
    if (!out.any) return out;
    // A bar not heard yet takes the chord four bars earlier, else the nearest one before it.
    for (int s = 0; s < loopBars; ++s) {
        if (have[(size_t)s]) continue;
        int half = (s + loopBars / 2) % loopBars;
        if (have[(size_t)half]) { slots[(size_t)s] = slots[(size_t)half]; continue; }
        for (int k = 1; k < loopBars; ++k) {
            int q = ((s - k) % loopBars + loopBars) % loopBars;
            if (have[(size_t)q]) { slots[(size_t)s] = slots[(size_t)q]; break; }
        }
    }
    out.chords = slots;
    out.keys = rankKeys(hist, slots);
    return out;
}

// ---------------------------------------------------------------- generation
enum class Style { Anthem, Pluck, Trance, Hook };

struct StyleDef {
    const char* name;
    std::vector<const char*> body; // one bar of 16th steps, x = note starts
    std::vector<const char*> answer; // the second bar of each body bar's phrase, same order
    std::vector<const char*> end;  // closing bar, leaves room for a long last note
    double baseOnsets;             // typical notes per bar
    double repeatW;                // appetite for repeating the same pitch
    int gateMax;                   // longest note in 16ths
    int finalMax;                  // longest last note in 16ths
    double formW[3];               // weights for the three phrase forms
    double penta;                  // 0..1: how far the line keeps to the five-note scale
    double keyTone;                // how readily a strong note sits on the key's own stable notes over any chord
    double span;                   // how far the motif strays from its centre, in scale steps
    double restProb;               // chance the motif's second bar is a sparse one that leaves space
    double echoProb;               // chance a bar repeats its opening cell of notes
};

inline const StyleDef& styleDef(Style s) {
    // Each style's rhythms are two-bar phrases: body[i] says the idea, answer[i] says it again cut short,
    // so the phrase ends on a held note with room to breathe before it comes round. The ideas are built the
    // way toplines are: a half-bar cell said twice, groups of three against the beat, an entry after the
    // downbeat, or a last note pushed ahead of the bar line.
    static const StyleDef defs[4] = {
        {"anthem",
         {"x..x..x.x..x..x.", "x.x.x..x..x.x...", "x..x..x...x.x...", "x...x.x.x..x..x.", "x.x...x.x.x...x.",
          "..x.x.x.x..x..x.", "x..x.x..x..x.x..", "x...x...x.x.x...", "x.x.x...x.x.x..."},
         {"x..x..x.x.......", "x.x.x..x..x.....", "x..x..x...x.....", "x...x.x.x.......", "..x...x.x.x.....",
          "..x.x.x.x.......", "x..x.x..x..x....", "x...x...x.......", "x.x.x...x..x...."},
         {"x..x..x.x.......", "x.x.x...x.......", "x..x..x.........", "x...x.x.x......."},
         6.0, 0.35, 8, 8, {1.0, 0.5, 1.0}, 0.5, 0.6, 2.5, 0.1, 0.12},
        {"pluck",
         {"x..x..x..x..x.x.", "x..x..x...x..x..", "..x..x..x..x..x.", "x.x..x.x..x.x..x", "x..x.xx..x..x...",
          "x.xx..x..x.x..x.", "x..x..x.x..x..x.", "x..x..x..x..x..x"},
         {"x..x..x..x..x...", "x..x..x...x.....", "..x..x..x..x....", "x.x..x.x..x.....", "x..x.xx..x......",
          "x.xx..x..x......", "x..x..x.x..x....", "x..x..x..x..x..."},
         {"x..x..x..x......", "x..x..x.x...x...", "x.x..x..x......."},
         6.0, 0.55, 2, 4, {1.0, 1.0, 0.6}, 0.6, 0.6, 2.5, 0.05, 0.2},
        {"trance",
         {"x.xx.xx.x.xx.xx.", "xxx.xxx.xxx.xxx.", "x.x.x.xxx.x.x.xx", "xx.xx.xx.xx.xx.x", "x.xx.x.xx.xx.x.x",
          "x.x.xx.xx.x.xx.x", "x.xxx.x.x.xxx.x."},
         {"x.xx.xx.x.xx.x..", "xxx.xxx.xxx.x...", "x.x.x.xxx.x.x...", "xx.xx.xx.xx.x...", "x.xx.x.xx.xx....",
          "x.x.xx.xx.x.x...", "x.xxx.x.x.x....."},
         {"x.xx.xx.x.......", "xx.xx.xx.x.x....", "x.x.xx.xx......."},
         10.0, 0.35, 2, 6, {0.6, 1.0, 0.8}, 0.3, 0.3, 2.5, 0.05, 0.2},
        {"hook",
         {"x..x..x...x.x...", "..x.x.x...x.x...", "x.x.x..x..x.....", "x..x..x..x..x...", "x.x...x.x...x...",
          "..x.x..x..x...x.", "x...x.x...x.x...", "x.x.x.x...x..x..", "x..x....x..x....", "..x..x..x.x.....",
          "x.....x.x.x.....", "x.x..x..x.....x.", "x...x...x.x.x...", "..x.x.x.x.......", "x.x.x...x.x.x...",
          "x..x.x..x..x.x.."},
         {"x..x..x.........", "..x.x.x.........", "x.x.x..x........", "x..x..x.........", "x.x...x.........",
          "....x.x...x.....", "x...x.x.........", "x.......x.......", "x..x..x.x.......", "..x..x..x.......",
          "x.....x.x.......", "..x..x..x.......", "x...x...........", "..x.x.x...x.....", "x.x.x...x.......",
          "x..x.x..x......."},
         {"x..x..x.........", "x...x...........", "x.x...x.........", "x.x.x...........", "..x.x..x........",
          "x..x....x.......", "..x..x..x.......", "x.x..x.........."},
         4.5, 0.4, 6, 8, {1.0, 0.4, 1.2}, 0.6, 1.5, 2.5, 0.15, 0.15},
    };
    return defs[(int)s];
}

struct Note {
    int step = 0; // 16ths from the start
    int len = 1;  // 16ths
    int pitch = 60;
    int vel = 100;
};

// What the next melody carries over from an earlier one.
struct Keep {
    std::vector<Note> notes;  // the earlier melody; empty means nothing is kept
    unsigned lockBars = 0;    // one bit per bar: that bar comes back note for note
    bool rhythm = false;      // every bar keeps its rhythm and only the pitches are new
    bool contour = false;     // the tune keeps its shape and is set to a new rhythm
};

// ---------------------------------------------------------------- taste
// What a melody is like, as numbers a small model can weigh. Learned from the melodies the user
// kept and skipped, it has a say in which of the candidates is chosen. The rules still decide
// which candidates are sound enough to be chosen from.
constexpr int kTasteN = 20;
struct TasteFeatures { double v[kTasteN] = {0}; };

inline TasteFeatures tasteFeatures(const std::vector<Note>& notes, const Key& key, const std::vector<Chord>& chords) {
    TasteFeatures f;
    const int n = (int)notes.size();
    if (n < 2) return f;
    int off = 0, odd = 0, rep = 0, stp = 0, leap = 0, lo = 999, hi = -999, beats = 0, beatCt = 0, tonic = 0, fifth = 0, peakBar = 0, gapMax = 0;
    double lenSum = 0, pitchSum = 0;
    bool pcs[12] = {false}, downbeat[8] = {false};
    std::string rhythm[8], tune[8];
    for (int i = 0; i < n; ++i) {
        const Note& x = notes[(size_t)i];
        const int bar = std::min(7, std::max(0, x.step / 16)), pos = ((x.step % 16) + 16) % 16, pc = ((x.pitch % 12) + 12) % 12;
        off += pos % 4 != 0; odd += pos % 2;
        lenSum += x.len; pitchSum += x.pitch;
        if (x.pitch > hi) { hi = x.pitch; peakBar = bar; }
        lo = std::min(lo, x.pitch);
        if (pos % 4 == 0 && !chords.empty()) { ++beats; beatCt += inChord(chords[(size_t)bar % chords.size()], pc); }
        tonic += pc == key.tonic; fifth += pc == (key.tonic + 7) % 12;
        pcs[pc] = true; if (pos == 0) downbeat[bar] = true;
        rhythm[bar] += (char)('a' + pos); tune[bar] += (char)('a' + pos); tune[bar] += (char)(x.pitch & 0x7f);
        const int next = i + 1 < n ? notes[(size_t)i + 1].step : 128;
        gapMax = std::max(gapMax, next - x.step);
        if (i > 0) { const int a = std::abs(x.pitch - notes[(size_t)i - 1].pitch); rep += a == 0; stp += a >= 1 && a <= 2; leap += a >= 5; }
    }
    int distinct = 0, starts = 0, sameTune = 0, sameRhythm = 0;
    for (bool b : pcs) distinct += b;
    for (bool b : downbeat) starts += b;
    for (int b = 1; b < 8; ++b) {
        bool t = false, r = false;
        for (int a = 0; a < b; ++a) { t = t || (!tune[b].empty() && tune[a] == tune[b]); r = r || (!rhythm[b].empty() && rhythm[a] == rhythm[b]); }
        sameTune += t; sameRhythm += r;
    }
    const double mean = pitchSum / n, iv = n - 1;
    double* v = f.v;
    v[0] = n / 64.0;            v[1] = off / (double)n;       v[2] = odd / (double)n;          v[3] = lenSum / n / 4.0;
    v[4] = rep / iv;            v[5] = stp / iv;              v[6] = leap / iv;                v[7] = (hi - lo) / 12.0;
    v[8] = (mean - tonicMidi(key)) / 12.0;                    v[9] = beats ? beatCt / (double)beats : 0.0;
    v[10] = tonic / (double)n;  v[11] = fifth / (double)n;    v[12] = sameTune / 8.0;          v[13] = sameRhythm / 8.0;
    v[14] = ((notes.back().pitch % 12) + 12) % 12 == key.tonic ? 1.0 : 0.0;
    v[15] = (notes.back().pitch - mean) / 12.0;               v[16] = peakBar / 7.0;           v[17] = distinct / 7.0;
    v[18] = starts / 8.0;       v[19] = gapMax / 16.0;
    return f;
}

struct Rated {
    TasteFeatures f;
    int style = 0;
    bool liked = false;
};

struct Taste {
    int rated = 0, liked = 0;
    double strength = 0; // 0 until there is enough to go on, then up to 1
    double mean[kTasteN] = {0}, scale[kTasteN] = {0}, w[kTasteN] = {0};
    // Above zero: more like what was kept than what was skipped.
    double value(const TasteFeatures& f) const {
        double z = 0;
        for (int i = 0; i < kTasteN; ++i) z += w[i] * (f.v[i] - mean[i]) * scale[i];
        return std::min(4.0, std::max(-4.0, z));
    }
};

constexpr int kTasteMinRated = 8, kTasteMinEach = 3, kTasteFullAt = 40;

// A logistic model with the style as its own term, so liking one style more than another
// is not mistaken for liking what that style's melodies happen to have in common.
inline Taste learnTaste(const std::vector<Rated>& data) {
    Taste t;
    t.rated = (int)data.size();
    for (auto& d : data) t.liked += d.liked;
    if (t.rated < kTasteMinRated || t.liked < kTasteMinEach || t.rated - t.liked < kTasteMinEach) return t;
    const double n = (double)t.rated;
    for (int i = 0; i < kTasteN; ++i) {
        double m = 0, sq = 0;
        for (auto& d : data) m += d.f.v[i];
        m /= n;
        for (auto& d : data) sq += (d.f.v[i] - m) * (d.f.v[i] - m);
        const double sd = std::sqrt(sq / n);
        t.mean[i] = m; t.scale[i] = sd > 1e-6 ? 1.0 / sd : 0.0;
    }
    double w[kTasteN] = {0}, sb[4] = {0};
    const double rate = 0.3, l2 = 0.03;
    for (int it = 0; it < 500; ++it) {
        double gw[kTasteN] = {0}, gs[4] = {0};
        for (auto& d : data) {
            const int st = std::min(3, std::max(0, d.style));
            double z = sb[st];
            for (int i = 0; i < kTasteN; ++i) z += w[i] * (d.f.v[i] - t.mean[i]) * t.scale[i];
            const double err = 1.0 / (1.0 + std::exp(-z)) - (d.liked ? 1.0 : 0.0);
            gs[st] += err;
            for (int i = 0; i < kTasteN; ++i) gw[i] += err * (d.f.v[i] - t.mean[i]) * t.scale[i];
        }
        for (int i = 0; i < kTasteN; ++i) w[i] -= rate * (gw[i] / n + l2 * w[i]);
        for (int k = 0; k < 4; ++k) sb[k] -= rate * gs[k] / n;
    }
    for (int i = 0; i < kTasteN; ++i) t.w[i] = w[i];
    t.strength = std::min(1.0, n / kTasteFullAt);
    return t;
}

struct Params {
    Key key;
    std::vector<Chord> chords; // one per bar, looped over the eight bars
    Style style = Style::Anthem;
    uint64_t seed = 1;
    double density = 0.5; // 0 sparse .. 1 busy
    double variation = 0.5; // 0 the motif repeats exactly .. 1 it changes on most repeats
    int candidates = 300; // melodies written per result; the best scoring one is kept
    Keep keep;
    // Where the chord track played in starts its notes, one flag per 16th of the loop (empty: unknown).
    // When that part has a rhythm of its own, the melody is steered into the gaps it leaves.
    std::vector<uint8_t> inputHits;
    Taste taste; // strength 0 leaves the choice to the rules alone
};

struct Melody {
    std::vector<Note> notes;
    double score = 0;
    int form = 0;
};

constexpr int kBars = 8;
constexpr int kStepsPerBar = 16;
constexpr int kTotalSteps = kBars * kStepsPerBar;

namespace detail {

struct Ev {
    int bar = 0, pos = 0, gap = 1, deg = 0;
    bool strong = false;
};

struct Gen {
    const Params& p;
    const StyleDef& st;
    Rng& rng;
    std::vector<Ev> evs;
    int barStart[kBars + 1] = {0};
    static constexpr int kLo = -3;

    std::string rhBar[kBars], keptRh[kBars]; // the rhythm each bar has, and had in the melody kept from
    std::vector<Note> keptBar[kBars];
    unsigned lockMask = 0, rhythmMask = 0;
    bool contour = false;
    double centre = 2, penalty = 0;

    Gen(const Params& pp, Rng& r) : p(pp), st(styleDef(pp.style)), rng(r) {
        if (p.keep.notes.empty()) return;
        for (auto& s : keptRh) s.assign((size_t)kStepsPerBar, '.');
        std::vector<Note> sorted = p.keep.notes;
        std::stable_sort(sorted.begin(), sorted.end(), [](const Note& a, const Note& b) { return a.step < b.step; });
        for (auto& n : sorted) {
            if (n.step < 0 || n.step >= kTotalSteps) continue;
            int b = n.step / kStepsPerBar, at = n.step % kStepsPerBar;
            if (keptRh[b][(size_t)at] == 'x') continue;
            keptRh[b][(size_t)at] = 'x';
            keptBar[b].push_back(n);
        }
        lockMask = p.keep.lockBars & 0xffu;
        rhythmMask = p.keep.rhythm ? 0xffu : lockMask;
        contour = p.keep.contour;
    }
    bool locked(int bar) const { return (lockMask >> bar) & 1u; }

    static int onsets(const char* t) { int n = 0; for (const char* c = t; *c; ++c) n += *c == 'x'; return n; }

    const char* pickTpl(const std::vector<const char*>& v, double target, const char* avoid) {
        std::vector<double> w;
        for (auto t : v) w.push_back(t == avoid ? 0.0 : std::exp(-std::fabs(onsets(t) - target) / 1.5));
        return v[rng.pick(w)];
    }

    // Density beyond what the templates offer: below the middle the weakest notes drop out,
    // above it the widest gaps are split. The first note and the shape of the bar stay.
    std::string shape(const char* tpl, bool closing) {
        std::string r(tpl);
        int n = onsets(tpl);
        double d = std::min(1.0, std::max(0.0, p.density));
        int want = (int)std::lround(n * (0.5 + d));
        want = std::max(2, std::min(closing ? n + 1 : 14, want));
        auto strength = [](int pos) { return pos % 8 == 0 ? 4 : pos % 4 == 0 ? 3 : pos % 2 == 0 ? 2 : 1; };
        while (n > want) {
            int first = (int)r.find('x'), best = -1; double bestW = 1e9;
            for (int i = 0; i < kStepsPerBar; ++i) {
                if (r[(size_t)i] != 'x' || i == first) continue;
                double w = strength(i) + rng.uni() * 0.9;
                if (w < bestW) { bestW = w; best = i; }
            }
            if (best < 0) break;
            r[(size_t)best] = '.'; --n;
        }
        int limit = closing ? 8 : kStepsPerBar; // a closing bar keeps the room for its last note
        while (n < want) {
            int best = -1; double bestW = -1;
            for (int i = 1; i < limit; ++i) {
                if (r[(size_t)i] == 'x') continue;
                int before = 0, after = 0;
                for (int k = i - 1; k >= 0 && r[(size_t)k] != 'x'; --k) ++before;
                for (int k = i + 1; k < kStepsPerBar && r[(size_t)k] != 'x'; ++k) ++after;
                double w = std::min(before + 1, after + 1) + 0.35 * strength(i) + rng.uni() * 0.9;
                if (w > bestW) { bestW = w; best = i; }
            }
            if (best < 0) break;
            r[(size_t)best] = 'x'; ++n;
        }
        return r;
    }

    const Chord& chordAt(int bar) const { return p.chords[(size_t)(((bar % kBars) + kBars) % kBars) % p.chords.size()]; }
    // A note that starts just before the bar line and rings across it belongs to the next chord.
    const Chord& chordFor(const Ev& e) const {
        if (e.pos >= 14 && e.gap > kStepsPerBar - e.pos) return chordAt(e.bar + 1);
        return chordAt(e.bar);
    }

    // The five-note scale is for the notes a line lands on. The notes between them use the whole key,
    // which is what lets a line walk from one landing to the next instead of hopping.
    double degWeight(int d, bool strong = true) const {
        static const double mn[7] = {1.0, 0.45, 0.9, 0.7, 1.0, 0.3, 0.75};
        static const double mj[7] = {1.0, 0.7, 0.9, 0.3, 1.0, 0.7, 0.25};
        static const bool mnPenta[7] = {true, false, true, true, true, false, true};
        static const bool mjPenta[7] = {true, true, true, false, true, true, false};
        int i = d - floorDiv(d, 7) * 7;
        double w = (p.key.minor ? mn : mj)[i];
        if (!strong) return 0.55 + 0.45 * w;
        if (!(p.key.minor ? mnPenta : mjPenta)[i]) w *= 1.0 - 0.6 * st.penta;
        return w;
    }
    // The notes a hook can lean on whatever the chord: the key's own triad.
    bool keyStable(int d) const {
        int i = d - floorDiv(d, 7) * 7;
        return i == 0 || i == 2 || i == 4;
    }
    double intervalWeight(int a) const {
        switch (a) {
            case 0: return st.repeatW;
            case 1: return 2.2;
            case 2: return 1.3;
            case 3: return 0.45;
            case 4: return 0.3;
            case 5: return 0.06;
            case 6: return 0.03;
            case 7: return 0.2;
            default: return 0.01;
        }
    }

    int choose(size_t i, double center, int hi, bool avoidTonic) {
        const Ev& e = evs[i];
        const Chord& ch = chordFor(e);
        bool hasPrev = i > 0;
        int prev = hasPrev ? evs[i - 1].deg : 0;
        int prevInt = i > 1 ? evs[i - 1].deg - evs[i - 2].deg : 0;
        int reps = 0;
        for (size_t j = i; j > 1 && evs[j - 1].deg == evs[j - 2].deg; --j) ++reps;
        bool strong = e.strong || !hasPrev;
        std::vector<double> w;
        for (int d = kLo; d <= hi; ++d) {
            int pc = degToPc(p.key, d);
            double x = degWeight(d, strong) * std::exp(-std::fabs(d - center) / st.span);
            bool ct = inChord(ch, pc), av = isAvoid(ch, pc);
            if (strong) {
                // A long note that is not in the chord is heard as wrong, unless it is one of the key's own.
                double off = e.gap >= 4 ? 0.12 : 0.35;
                if (keyStable(d)) off *= 1.0 + st.keyTone;
                x *= ct ? 3.0 : (av ? 0.02 : off);
            }
            else if (av) x *= e.gap >= 2 ? 0.15 : 0.6;
            if (hasPrev) {
                int iv = d - prev, a = std::abs(iv);
                x *= intervalWeight(a);
                if (!strong) x *= a == 1 ? 1.5 : a == 2 ? 0.7 : 1.0; // between landings, move by step
                if (a == 0 && reps >= 2) x *= 0.08;
                if (std::abs(prevInt) >= 3 && iv != 0) {
                    if ((iv > 0) != (prevInt > 0) && a <= 2) x *= 2.5; // a leap wants to fall back by step
                    else if ((iv > 0) == (prevInt > 0)) x *= 0.2;
                }
                if (std::abs(degToSemis(p.key, d) - degToSemis(p.key, prev)) == 6) x *= 0.05;
            }
            if (avoidTonic && pc == p.key.tonic) x *= 0.25;
            w.push_back(x);
        }
        return kLo + rng.pick(w);
    }

    int nearestChordTone(int d, const Chord& ch, int hi) {
        for (int a = 1; a <= 3; ++a) {
            int first = rng.chance(0.5) ? 1 : -1;
            for (int s : {first, -first}) {
                int c = d + s * a;
                if (c < kLo || c > hi) continue;
                if (inChord(ch, degToPc(p.key, c))) return c;
            }
        }
        return d;
    }

    // New pitches for a bar. Sometimes the opening two or three notes come straight back,
    // which is most of what makes a line stick.
    void walkBar(int bar, double center, int hi, bool avoidTonicAtEnd) {
        if (locked(bar)) return;
        int n = barStart[bar + 1] - barStart[bar];
        int cell = (n >= 4 && rng.chance(st.echoProb)) ? rng.range(2, std::min(3, n / 2)) : 0;
        for (int i = barStart[bar]; i < barStart[bar + 1]; ++i) {
            Ev& e = evs[(size_t)i];
            int j = i - barStart[bar];
            bool last = i == barStart[bar + 1] - 1;
            if (cell && j >= cell && j < 2 * cell && !last) {
                int d = evs[(size_t)(i - cell)].deg;
                int pc = degToPc(p.key, d);
                const Chord& ch = chordFor(e);
                if (!isAvoid(ch, pc) && !(e.strong && e.gap >= 4 && !inChord(ch, pc))) { e.deg = d; continue; }
            }
            e.deg = choose((size_t)i, center, hi, avoidTonicAtEnd && last);
        }
        fillPassing(bar, hi);
    }

    // The bar starts the way the source bar did and lands somewhere new: the same idea, said again.
    bool echoBar(int bar, int src, double center, int hi) {
        if (locked(bar)) return false;
        int n = barStart[bar + 1] - barStart[bar], m = barStart[src + 1] - barStart[src], same = 0;
        while (same < n && same < m && evs[(size_t)(barStart[bar] + same)].pos == evs[(size_t)(barStart[src] + same)].pos) ++same;
        int keep = std::min(same, n - 1);
        if (keep < 2 || !rng.chance(0.5)) return false;
        static const int moves[4] = {-1, 1, -2, 2};
        const int shift = moves[rng.pick({1.2, 1.0, 0.6, 0.4})];
        for (int k = 0; k < n; ++k) {
            Ev& e = evs[(size_t)(barStart[bar] + k)];
            if (k >= keep) { e.deg = choose((size_t)(barStart[bar] + k), center, hi, false); continue; }
            int d = std::min(hi, std::max((int)kLo, evs[(size_t)(barStart[src] + k)].deg + shift));
            const Chord& ch = chordFor(e);
            int pc = degToPc(p.key, d);
            if (e.strong && !inChord(ch, pc) && (isAvoid(ch, pc) || e.gap >= 4)) d = nearestChordTone(d, ch, hi);
            e.deg = d;
        }
        return true;
    }

    // An off-beat note between two notes a third apart takes the note between them: a passing note.
    void fillPassing(int bar, int hi) {
        for (int i = barStart[bar] + 1; i + 1 < barStart[bar + 1]; ++i) {
            Ev& e = evs[(size_t)i];
            if (e.pos % 4 == 0 || e.gap > 4) continue;
            int a = evs[(size_t)i - 1].deg, b = evs[(size_t)i + 1].deg;
            if (std::abs(b - a) != 2) continue;
            int mid = (a + b) / 2;
            if (e.deg == mid || mid > hi || !rng.chance(0.65)) continue;
            if (e.gap >= 3 && isAvoid(chordFor(e), degToPc(p.key, mid))) continue;
            e.deg = mid;
        }
    }

    // Same pitches as the source bar, moved only where they would fight the new chord,
    // so the hook stays recognisable while the chords change under it.
    void copyBar(int bar, int src, int shift, int hi) {
        if (locked(bar)) return;
        if (rhBar[bar] != rhBar[src]) { walkBar(bar, centre + (shift > 0 ? 3 : 0), hi, false); return; } // nothing to copy onto
        int n = barStart[bar + 1] - barStart[bar];
        for (int k = 0; k < n; ++k) {
            Ev& e = evs[(size_t)(barStart[bar] + k)];
            int d = evs[(size_t)(barStart[src] + k)].deg + shift;
            while (d > hi) d -= 7;
            const Chord& ch = chordFor(e);
            int pc = degToPc(p.key, d);
            if (e.strong && !inChord(ch, pc)) {
                if (isAvoid(ch, pc) || e.gap >= 4 || rng.chance(0.15 + 0.7 * std::min(1.0, std::max(0.0, p.variation)))) d = nearestChordTone(d, ch, hi);
            } else if (!e.strong && isAvoid(ch, pc) && e.gap >= 2) {
                int alt = d + (rng.chance(0.5) ? 1 : -1);
                if (alt >= kLo && alt <= hi && !isAvoid(ch, degToPc(p.key, alt))) d = alt;
            }
            e.deg = d;
        }
    }

    // The source bar moved up or down the scale to where it sits best on this bar's chord: the same shape,
    // heard from a new place. This is how a melody repeats itself without saying the same notes.
    void sequenceBar(int bar, int src, int hi) {
        if (locked(bar)) return;
        if (rhBar[bar] != rhBar[src]) { copyBar(bar, src, 0, hi); return; }
        int n = barStart[bar + 1] - barStart[bar];
        static const int moves[4] = {-1, 1, -2, 2};
        std::vector<double> w;
        for (int mv : moves) {
            double fit = 0.3;
            for (int k = 0; k < n; ++k) {
                const Ev& e = evs[(size_t)(barStart[bar] + k)];
                int d = evs[(size_t)(barStart[src] + k)].deg + mv;
                if (d < kLo || d > hi) { fit -= 1.0; continue; }
                int pc = degToPc(p.key, d);
                const Chord& ch = chordFor(e);
                if (e.strong) fit += inChord(ch, pc) ? 1.0 : isAvoid(ch, pc) ? -1.0 : 0.0;
            }
            w.push_back(std::exp(1.5 * fit) * (std::abs(mv) == 1 ? 1.5 : 1.0));
        }
        int mv = moves[rng.pick(w)];
        copyBar(bar, src, mv, hi);
        for (int i = barStart[bar]; i < barStart[bar + 1]; ++i) evs[(size_t)i].deg = std::min(hi, std::max((int)kLo, evs[(size_t)i].deg));
    }

    void varyTail(int bar, double center, int hi, bool avoidTonic) {
        if (locked(bar)) return;
        int n = barStart[bar + 1] - barStart[bar];
        int k = std::min(n - 1, rng.range(2, 3));
        if (k <= 0) return;
        std::vector<int> orig;
        for (int i = barStart[bar + 1] - k; i < barStart[bar + 1]; ++i) orig.push_back(evs[(size_t)i].deg);
        for (int attempt = 0; attempt < 6; ++attempt) {
            bool same = true;
            for (int i = barStart[bar + 1] - k, j = 0; i < barStart[bar + 1]; ++i, ++j) {
                evs[(size_t)i].deg = choose((size_t)i, center, hi, avoidTonic && i == barStart[bar + 1] - 1);
                same = same && evs[(size_t)i].deg == orig[(size_t)j];
            }
            if (!same) break;
        }
    }

    void endBar(int bar, int hi) {
        if (locked(bar)) return;
        int last = barStart[bar + 1] - 1;
        if (last < barStart[bar]) return;
        int prev = barStart[bar] > 0 ? evs[(size_t)barStart[bar] - 1].deg : 0;
        const Chord& ch = chordFor(evs[(size_t)last]);
        std::vector<double> w;
        for (int d = kLo; d <= 7; ++d) {
            int pc = degToPc(p.key, d);
            double x = inChord(ch, pc) ? 1.0 : 0.0;
            if (pc == p.key.tonic) x *= 3.0;
            if (pc == ch.root) x *= 1.5;
            x *= std::exp(-std::fabs(d - prev) / 3.0);
            w.push_back(x);
        }
        int fin = kLo + rng.pick(w);
        for (int i = barStart[bar]; i < last; ++i) evs[(size_t)i].deg = choose((size_t)i, fin + 1.5, hi, false);
        evs[(size_t)last].deg = fin;
        fillPassing(bar, hi);
        // The last note is arrived at by step, from above more often than below.
        if (last - 1 >= barStart[bar]) {
            Ev& pen = evs[(size_t)last - 1];
            int before = last - 2 >= 0 ? evs[(size_t)last - 2].deg : fin;
            const Chord& pch = chordFor(pen);
            std::vector<int> cand = {fin + 1, fin - 1, fin + 2};
            std::vector<double> cw = {2.0, 1.3, 0.7};
            for (size_t c = 0; c < cand.size(); ++c) {
                int d = cand[c];
                if (d < kLo || d > hi || isAvoid(pch, degToPc(p.key, d)) || std::abs(d - before) > 3) cw[c] = 0;
                else cw[c] *= degWeight(d);
            }
            if (cw[0] + cw[1] + cw[2] > 0) pen.deg = cand[(size_t)rng.pick(cw)];
        }
    }

    int run() {
        double target = st.baseOnsets + (p.density - 0.5) * 6.0;
        const char* ta = pickTpl(st.body, target, nullptr);
        size_t ia = 0;
        while (ia + 1 < st.body.size() && st.body[ia] != ta) ++ia;
        const char* tb = st.answer[ia]; // the idea again, cut short: the phrase breathes
        if (rng.chance(0.4 * std::min(1.0, std::max(0.0, p.variation)))) tb = pickTpl(st.answer, target - 2.0, tb);
        if (rng.chance(st.restProb)) tb = pickTpl(st.end, target - 1.5, nullptr);
        const char* tc = pickTpl(st.answer, target - 2.0, tb);
        const char* te = pickTpl(st.end, target - 1.5, nullptr);
        const std::string a = shape(ta, false), b = shape(tb, true), c = shape(tc, true), e = shape(te, true);
        // Which of the four rhythms (motif, second, third, close) each bar takes in each form.
        static const int layout[3][kBars] = {{0, 1, 0, 1, 0, 1, 0, 3}, {0, 0, 0, 1, 0, 0, 0, 3}, {0, 1, 0, 2, 0, 1, 0, 3}};
        double fw[3] = {st.formW[0], st.formW[1], st.formW[2]};
        // Kept bars decide the form: one that would give two of them the same rhythm when they differ is out.
        for (int f = 0; f < 3 && rhythmMask; ++f) {
            bool fits = true;
            for (int i = 0; i < kBars; ++i)
                for (int j = i + 1; j < kBars; ++j)
                    if (((rhythmMask >> i) & 1u) && ((rhythmMask >> j) & 1u) && layout[f][i] == layout[f][j] && keptRh[i] != keptRh[j]) fits = false;
            if (!fits) fw[f] *= 0.001;
        }
        int form = rng.pick({fw[0], fw[1], fw[2]});
        std::string cl[4] = {a, b, c, e};
        // The rest of the melody is built on the kept bars: their rhythm becomes the rhythm of their kind.
        for (int k = 0; k < 4; ++k)
            for (int bar = 0; bar < kBars; ++bar)
                if (((rhythmMask >> bar) & 1u) && layout[form][bar] == k) { cl[k] = keptRh[bar]; break; }
        for (int bar = 0; bar < kBars; ++bar) rhBar[bar] = ((rhythmMask >> bar) & 1u) ? keptRh[bar] : cl[layout[form][bar]];

        for (int bar = 0; bar < kBars; ++bar) {
            barStart[bar] = (int)evs.size();
            for (int pos = 0; pos < kStepsPerBar; ++pos)
                if (rhBar[bar][(size_t)pos] == 'x') { Ev ev; ev.bar = bar; ev.pos = pos; evs.push_back(ev); }
        }
        barStart[kBars] = (int)evs.size();
        for (size_t i = 0; i < evs.size(); ++i) {
            int at = evs[i].bar * kStepsPerBar + evs[i].pos;
            int next = i + 1 < evs.size() ? evs[i + 1].bar * kStepsPerBar + evs[i + 1].pos : kTotalSteps;
            evs[i].gap = next - at;
            evs[i].strong = evs[i].pos % 4 == 0 || evs[i].gap >= 3;
        }

        double center = rng.range(1, 4);
        centre = center;
        const int hi = 7, hiLift = 9;
        for (int bar = 0; bar < kBars; ++bar)
            if (locked(bar))
                for (size_t k = 0; k < keptBar[bar].size(); ++k) evs[(size_t)barStart[bar] + k].deg = midiToDeg(p.key, keptBar[bar][k].pitch);
        if (contour) { // the old tune, bar by bar, stretched or squeezed onto the new rhythm
            bool sameRhythm = true;
            for (int bar = 0; bar < kBars; ++bar) {
                if (locked(bar)) continue;
                sameRhythm = sameRhythm && rhBar[bar] == keptRh[bar];
                int n = barStart[bar + 1] - barStart[bar], m = (int)keptBar[bar].size();
                if (m == 0) { walkBar(bar, center, hi, false); continue; }
                for (int k = 0; k < n; ++k) {
                    Ev& e = evs[(size_t)(barStart[bar] + k)];
                    int from = n > 1 ? (int)std::lround(k * (m - 1) / (double)(n - 1)) : 0;
                    int d = std::min(hiLift, std::max((int)kLo, midiToDeg(p.key, keptBar[bar][(size_t)from].pitch)));
                    const Chord& ch = chordFor(e);
                    int pc = degToPc(p.key, d);
                    if (e.strong && (isAvoid(ch, pc) || (e.gap >= 4 && !inChord(ch, pc)))) d = nearestChordTone(d, ch, hiLift);
                    e.deg = d;
                }
            }
            if (sameRhythm) penalty = 50; // a new rhythm was asked for
            return form;
        }
        // A kept bar of the same kind stands in for the motif, so the new bars are built from it.
        auto opening = [&](int bar, double c) {
            if (!locked(bar))
                for (int j = 0; j < kBars; ++j)
                    if (j != bar && locked(j) && rhBar[j] == rhBar[bar] && !keptBar[j].empty() && (j % 2) == (bar % 2) && j < 6) { copyBar(bar, j, 0, hi); return true; }
            if (bar == 0) walkBar(0, c, hi, false);
            return false;
        };
        // When both bars share a rhythm, the second can be the first moved down or up the scale.
        auto secondBar = [&](double c) {
            if (opening(1, c)) return;
            if (rhBar[1] == rhBar[0] && rng.chance(0.5)) {
                static const int shifts[3] = {-1, -2, 1};
                copyBar(1, 0, shifts[rng.pick({1.2, 0.8, 0.8})], hi);
                for (int i = barStart[1]; i < barStart[2]; ++i) evs[(size_t)i].deg = std::max(evs[(size_t)i].deg, (int)kLo);
            } else if (!echoBar(1, 0, c, hi)) walkBar(1, c, hi, false);
        };
        // Variation: 0 says the motif the same way every time, 1 changes its tail on most repeats.
        const double v = std::min(1.0, std::max(0.0, p.variation));
        auto maybeVary = [&](int bar) { if (v > 0.5 && rng.chance((v - 0.5) * 1.2)) varyTail(bar, center, hi, false); };
        auto count = [&](int bar) { return barStart[bar + 1] - barStart[bar]; };
        // The motif's return: the same notes, or at higher variation the same shape from a new step of the scale.
        auto again = [&](int bar, int src) {
            if (rng.chance(std::min(1.0, 1.3 * v))) sequenceBar(bar, src, hi);
            else { copyBar(bar, src, 0, hi); maybeVary(bar); }
        };
        // The bar that answers the motif: new notes, or at low variation the motif again with a new ending.
        auto answer = [&](int bar, int src, double c) {
            if (v < 0.25 && count(bar) == count(src) && rng.chance(1.0 - v * 4.0)) { copyBar(bar, src, 0, hi); varyTail(bar, c, hi, true); }
            else walkBar(bar, c, hi, true);
        };
        auto lift = [&](bool walked) {
            bool walk = walked ? !(v < 0.3 && rng.chance(1.0 - v / 0.3)) : (v > 0.7 && rng.chance((v - 0.7) * 2.0));
            if (walk) walkBar(6, center + 3, hiLift, false); else copyBar(6, 0, 2, hiLift);
        };
        if (form == 0) { // two-bar motif, second time with a new tail
            opening(0, center);
            secondBar(center);
            again(2, 0);
            copyBar(3, 1, 0, hi);
            if (rng.chance(std::min(1.0, v * 2.0))) varyTail(3, center + (rng.chance(0.5) ? 1.5 : -1.5), hi, true);
            copyBar(4, 0, 0, hi); maybeVary(4);
            again(5, 1);
            lift(true);
            endBar(7, hi);
        } else if (form == 1) { // one-bar motif, answer, then the motif climbing
            opening(0, center);
            again(1, 0);
            copyBar(2, 0, 0, hi); maybeVary(2);
            answer(3, 0, center + 1);
            copyBar(4, 0, 0, hi); maybeVary(4);
            again(5, 4);
            lift(false);
            endBar(7, hi);
        } else { // call and response
            opening(0, center);
            secondBar(center - 0.5);
            again(2, 0);
            answer(3, 1, center + 1);
            copyBar(4, 0, 0, hi); maybeVary(4);
            again(5, 1);
            lift(false);
            endBar(7, hi);
        }
        return form;
    }

    // How well the result follows the things that make a line sound written, not random.
    double score() const {
        size_t n = evs.size();
        if (n < 4) return -100;
        double s = -penalty;
        if (p.inputHits.size() == (size_t)kTotalSteps) {
            int offBeat = 0, all = 0, on = 0;
            for (int i = 0; i < kTotalSteps; ++i) offBeat += p.inputHits[(size_t)i] && i % kStepsPerBar != 0;
            for (auto& e : evs) { if (e.pos == 0) continue; ++all; on += p.inputHits[(size_t)(e.bar * kStepsPerBar + e.pos)] != 0; }
            if (offBeat >= 4 && all) s -= 6.0 * on / all; // the chords have a rhythm: stay out of its way
        }
        int strongN = 0, strongCt = 0;
        for (auto& e : evs) {
            const Chord& ch = chordFor(e);
            int pc = degToPc(p.key, e.deg);
            if (e.strong) { ++strongN; strongCt += inChord(ch, pc); }
            if (isAvoid(ch, pc)) s -= (e.strong ? 0.5 : 0.15) * std::min(e.gap, 4);
        }
        if (strongN) s += 4.0 * strongCt / strongN;

        int steps = 0, reps = 0, skips = 0, bigLeaps = 0, streak = 0, run = 0, lastDir = 0, longRun = 0;
        for (size_t i = 1; i < n; ++i) {
            int iv = evs[i].deg - evs[i - 1].deg, a = std::abs(iv);
            steps += a == 1; reps += a == 0; skips += a == 2;
            if (a >= 4 && a != 7) ++bigLeaps;
            if (std::abs(degToSemis(p.key, evs[i].deg) - degToSemis(p.key, evs[i - 1].deg)) == 6) s -= 1.0;
            streak = a == 0 ? streak + 1 : 0;
            if (streak > 3) s -= 0.5;
            int dir = (iv > 0) - (iv < 0);
            if (dir != 0 && dir == lastDir) ++run; else run = dir != 0 ? 1 : 0;
            if (dir != 0) lastDir = dir;
            longRun = std::max(longRun, run);
        }
        double iv = (double)(n - 1);
        double stepRatio = (steps + 0.5 * skips) / iv;
        s += 2.0 * std::max(0.0, 1.0 - 2.0 * std::fabs(stepRatio - 0.7));
        // Notes passed through by step, and notes outside the five-note scale, are what make a line sing
        // instead of hopping between the same few pitches.
        {
            static const bool mnPenta[7] = {true, false, true, true, true, false, true};
            static const bool mjPenta[7] = {true, true, true, false, true, true, false};
            int passing = 0, turn = 0, outside = 0;
            for (size_t i = 0; i < n; ++i) {
                int d7 = evs[i].deg - floorDiv(evs[i].deg, 7) * 7;
                outside += !(p.key.minor ? mnPenta : mjPenta)[d7];
                if (i == 0 || i + 1 >= n) continue;
                int in = evs[i].deg - evs[i - 1].deg, out = evs[i + 1].deg - evs[i].deg;
                passing += std::abs(in) == 1 && in == out;
                turn += std::abs(in) == 1 && in == -out;
            }
            s += 1.5 * std::min(1.0, (passing + 0.4 * turn) / (0.2 * (double)n));
            s += 1.0 * std::min(1.0, outside / (0.22 * (double)n));
        }
        const double repLimit = 0.15;
        if (reps / iv > repLimit) s -= 8.0 * (reps / iv - repLimit);
        if (bigLeaps > 3) s -= 0.4 * (bigLeaps - 3);
        if (longRun >= 6) s -= 1.0;

        int lo = 999, hi = -999;
        for (auto& e : evs) { int m = degToSemis(p.key, e.deg); lo = std::min(lo, m); hi = std::max(hi, m); }
        int range = hi - lo;
        if (range < 5) s -= 2.0; else if (range > 17) s -= 1.5; else if (range >= 7 && range <= 15) s += 1.0;

        int peakCount = 0, peakBar = 0;
        for (auto& e : evs) if (degToSemis(p.key, e.deg) == hi) { if (!peakCount) peakBar = e.bar; ++peakCount; }
        if (peakCount == 1) s += 1.0; else if (peakCount == 2) s += 0.5; else if (peakCount > 4) s -= 0.5;
        if (peakBar >= 4) s += 0.5;

        bool seen[12] = {false};
        int distinct = 0, turns = 0, d0 = 0;
        for (int i = 0; i < barStart[2]; ++i) {
            int pc = degToPc(p.key, evs[(size_t)i].deg);
            if (!seen[pc]) { seen[pc] = true; ++distinct; }
            if (i > 0) {
                int d = evs[(size_t)i].deg - evs[(size_t)i - 1].deg;
                int dir = (d > 0) - (d < 0);
                if (dir != 0) { if (d0 != 0 && dir != d0) ++turns; d0 = dir; }
            }
        }
        if (distinct < 3) s -= 2.0; else if (distinct <= 5) s += 1.0;
        if (turns == 0) s -= 1.5;

        if (degToPc(p.key, evs.back().deg) == p.key.tonic) s += 1.0;

        // Held notes outside the chord, and jumps onto passing sixteenths, are what sound like mistakes.
        for (size_t i = 0; i < n; ++i) {
            const Ev& e = evs[i];
            if (e.gap >= 4 && !inChord(chordFor(e), degToPc(p.key, e.deg))) s -= keyStable(e.deg) ? 0.25 : 0.6;
            if (i > 0 && e.gap == 1 && (e.pos % 2) == 1 && std::abs(e.deg - evs[i - 1].deg) >= 3) s -= 0.3;
        }
        if (distinct > (p.style == Style::Hook ? 5 : 6)) s -= 0.5 * (distinct - (p.style == Style::Hook ? 5 : 6));
        if (keyStable(evs.front().deg)) s += 0.3;
        // The motif should come to rest: its last note held, and in the chord.
        if (barStart[2] > 0) {
            const Ev& rest = evs[(size_t)barStart[2] - 1];
            if (rest.gap >= 3 && inChord(chordFor(rest), degToPc(p.key, rest.deg))) s += 0.5;
        }
        if (p.style == Style::Hook) {
            int motifLo = 999, motifHi = -999;
            for (int i = 0; i < barStart[2]; ++i) { int m = degToSemis(p.key, evs[(size_t)i].deg); motifLo = std::min(motifLo, m); motifHi = std::max(motifHi, m); }
            if (motifHi - motifLo <= 9) s += 0.5; // and stays singable
        }
        return s;
    }
};

} // namespace detail

inline Melody generate(const Params& params) {
    Params p = params;
    if (p.chords.empty()) p.chords.push_back(diatonicTriad(p.key, 0));
    const StyleDef& st = styleDef(p.style);
    std::vector<detail::Ev> best;
    double bestScore = -1e9;
    int bestForm = 0;
    int tries = std::max(1, p.candidates);
    if (p.taste.strength <= 0) {
        for (int i = 0; i < tries; ++i) {
            Rng rng(p.seed * 1000003ull + (uint64_t)i);
            detail::Gen g(p, rng);
            int form = g.run();
            double sc = g.score();
            if (sc > bestScore) { bestScore = sc; best = g.evs; bestForm = form; }
        }
    } else {
        // The rules pick the quarter worth choosing from; among those, taste has its say.
        std::vector<double> score((size_t)tries), like((size_t)tries);
        std::vector<Note> tmp;
        for (int i = 0; i < tries; ++i) {
            Rng rng(p.seed * 1000003ull + (uint64_t)i);
            detail::Gen g(p, rng);
            g.run();
            score[(size_t)i] = g.score();
            tmp.clear();
            for (auto& e : g.evs) tmp.push_back({e.bar * kStepsPerBar + e.pos, std::max(1, std::min(e.gap, st.gateMax)), std::min(127, std::max(0, degToMidi(p.key, e.deg))), 100});
            if (!tmp.empty()) tmp.back().len = std::max(1, std::min(g.evs.back().gap, st.finalMax));
            like[(size_t)i] = p.taste.value(tasteFeatures(tmp, p.key, p.chords));
        }
        std::vector<double> sorted = score;
        std::sort(sorted.begin(), sorted.end(), [](double a, double b) { return a > b; });
        const double bar = sorted[(size_t)std::max(0, tries / 4 - 1)];
        int pick = 0;
        double top = -1e18;
        for (int i = 0; i < tries; ++i) {
            if (score[(size_t)i] < bar) continue;
            const double v = score[(size_t)i] + 2.0 * p.taste.strength * like[(size_t)i];
            if (v > top) { top = v; pick = i; }
        }
        Rng rng(p.seed * 1000003ull + (uint64_t)pick);
        detail::Gen g(p, rng);
        bestForm = g.run();
        bestScore = g.score();
        best = g.evs;
    }

    Melody m;
    m.score = bestScore;
    m.form = bestForm;
    Rng vr(p.seed ^ 0xabcdefull);
    for (size_t i = 0; i < best.size(); ++i) {
        const auto& e = best[i];
        Note n;
        n.step = e.bar * kStepsPerBar + e.pos;
        bool last = i + 1 == best.size();
        n.len = std::max(1, std::min(e.gap, last ? st.finalMax : st.gateMax));
        n.pitch = std::min(127, std::max(0, degToMidi(p.key, e.deg)));
        int v = 92 + (e.pos % 4 == 0 ? 10 : 0) + (e.pos == 0 ? 6 : 0) + (e.pos % 2 ? -8 : 0) + vr.range(-4, 4);
        n.vel = std::min(127, std::max(40, v));
        if (!p.keep.notes.empty() && ((p.keep.lockBars >> e.bar) & 1u))
            for (auto& k : p.keep.notes)
                if (k.step == n.step) { n.len = std::max(1, std::min(k.len, e.gap)); n.pitch = k.pitch; n.vel = k.vel; break; }
        m.notes.push_back(n);
    }
    return m;
}

inline bool parseStyle(const std::string& s, Style& out) {
    for (int i = 0; i < 4; ++i)
        if (s == styleDef((Style)i).name) { out = (Style)i; return true; }
    return false;
}

// "Am", "F#m", "Bb", "Ebm", "Cmaj", "Cmin"
inline bool parseKey(const std::string& s, Key& out) {
    if (s.empty()) return false;
    static const int base[7] = {9, 11, 0, 2, 4, 5, 7}; // A..G
    char c = (char)std::toupper((unsigned char)s[0]);
    if (c < 'A' || c > 'G') return false;
    int pc = base[c - 'A'];
    size_t i = 1;
    if (i < s.size() && s[i] == '#') { ++pc; ++i; }
    else if (i < s.size() && s[i] == 'b') { --pc; ++i; }
    std::string rest = s.substr(i);
    bool minor;
    if (rest == "m" || rest == "min" || rest == "minor") minor = true;
    else if (rest.empty() || rest == "maj" || rest == "major") minor = false;
    else return false;
    out.tonic = ((pc % 12) + 12) % 12;
    out.minor = minor;
    return true;
}

} // namespace melody
