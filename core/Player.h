// MIT License - Copyright (c) fintonlabs.com
// Plays a melody against the song position and remembers the chords played in. No JUCE, no allocation.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace topline {

constexpr int kLoopBeats = 32; // eight bars of 4/4
constexpr int kMaxNotes = 160;

struct PatternNote { int16_t step = 0, len = 1; uint8_t pitch = 60, vel = 100; }; // step and len in 16ths

struct Pattern {
    int count = 0;
    PatternNote notes[kMaxNotes];
};

struct NoteEvent { int sample = 0; bool on = false; int pitch = 60, vel = 0; };

// Turns a stretch of song position into note starts and ends, each on its own sample.
class Player {
public:
    static constexpr int kMaxEvents = 96;

    void reset() { sounding = -1; expected = -1e18; }

    // beat: song position at the first sample. Returns how many events were written, in time order.
    // changed: the pattern is not the one from the last call, so whatever rings is ended first.
    int process(const Pattern& pat, bool run, bool changed, double beat, double bpm, double rate, int count,
                int transpose, NoteEvent* out) {
        int n = 0;
        auto end = [&](int sample) { if (sounding >= 0 && n < kMaxEvents) { out[n++] = { sample, false, sounding, 0 }; sounding = -1; } };
        if (!run || count <= 0 || bpm <= 0 || rate <= 0) { end(0); expected = -1e18; return n; }
        const double step = bpm / 60.0 / rate, finish = beat + count * step;
        // Hosts report the position with a little rounding. Carry on from where the last block ended
        // unless it really moved, so a note on a block edge is neither lost nor played twice.
        double start = beat;
        if (std::abs(beat - expected) < 0.02) start = expected; else end(0);
        if (changed) end(0);
        expected = finish;

        struct Hit { double at; bool on; int pitch, vel; };
        Hit hits[kMaxEvents]; int h = 0;
        const double base = std::floor(start / kLoopBeats) * kLoopBeats;
        for (int loop = 0; loop < 2; ++loop)
            for (int i = 0; i < pat.count && h < kMaxEvents - 2; ++i) {
                const auto& pn = pat.notes[i];
                const double on = base + loop * kLoopBeats + pn.step * 0.25;
                const double off = on + std::max(0.06, pn.len * 0.25 - 0.02);
                const int pitch = std::min(127, std::max(0, (int) pn.pitch + transpose));
                if (on >= start && on < finish) hits[h++] = { on, true, pitch, pn.vel };
                if (off >= start && off < finish) hits[h++] = { off, false, pitch, 0 };
            }
        // A note that began in the last loop can end just after the wrap.
        for (int i = 0; i < pat.count && h < kMaxEvents - 1; ++i) {
            const auto& pn = pat.notes[i];
            const double off = base - kLoopBeats + pn.step * 0.25 + std::max(0.06, pn.len * 0.25 - 0.02);
            if (off >= start && off < finish) hits[h++] = { off, false, std::min(127, std::max(0, (int) pn.pitch + transpose)), 0 };
        }
        std::sort(hits, hits + h, [](const Hit& a, const Hit& b) { return a.at != b.at ? a.at < b.at : a.on < b.on; });
        for (int i = 0; i < h && n < kMaxEvents - 1; ++i) {
            const int sample = std::min(count - 1, std::max(0, (int) std::floor((hits[i].at - beat) / step + 1e-6)));
            if (hits[i].on) { end(sample); out[n++] = { sample, true, hits[i].pitch, hits[i].vel }; sounding = hits[i].pitch; }
            else if (sounding == hits[i].pitch) end(sample);
        }
        return n;
    }

    int soundingNote() const { return sounding; }

private:
    int sounding = -1;
    double expected = -1e18;
};

// The last notes played in, with their song positions, for working out key and chords.
struct HeardNote { double start = 0, len = 0; int pitch = 60; };

class Capture {
public:
    static constexpr int kSize = 192;

    void clear() { count = 0; next = 0; for (auto& o : open) o = -1; }
    void noteOn(int pitch, double beat) {
        if (pitch < 0 || pitch > 127) return;
        noteOff(pitch, beat);
        open[pitch] = next;
        ring[next] = { beat, 0.0, pitch };
        next = (next + 1) % kSize; count = std::min(kSize, count + 1);
        for (int p = 0; p < 128; ++p) if (p != pitch && open[p] == open[pitch]) open[p] = -1; // its slot was reused
    }
    void noteOff(int pitch, double beat) {
        if (pitch < 0 || pitch > 127 || open[pitch] < 0) return;
        auto& n = ring[open[pitch]];
        n.len = std::max(0.05, beat - n.start); open[pitch] = -1;
    }
    void allOff(double beat) { for (int p = 0; p < 128; ++p) noteOff(p, beat); }
    // The song position jumped: a held note cannot be measured across that.
    void jumped() { for (int p = 0; p < 128; ++p) if (open[p] >= 0) { ring[open[p]].len = std::max(ring[open[p]].len, 0.25); open[p] = -1; } }

    // Copies what was heard; a note still held runs up to now. Returns the number written.
    int snapshot(HeardNote* out, double now) const {
        for (int i = 0; i < count; ++i) out[i] = ring[i];
        for (int p = 0; p < 128; ++p) if (open[p] >= 0 && open[p] < count) out[open[p]].len = std::max(0.05, now - out[open[p]].start);
        return count;
    }

private:
    HeardNote ring[kSize];
    int open[128] = {};
    int count = 0, next = 0;
public:
    Capture() { clear(); }
};

} // namespace topline
