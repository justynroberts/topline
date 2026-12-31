// MIT License - Copyright (c) fintonlabs.com
// All of the sound. No JUCE, so it compiles and tests in seconds. Replace the sound; keep the habits:
// no allocation in process(), every setting smoothed, control work at a fixed rate whatever the host's block size.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace topline {

constexpr bool kSynth = true;

struct Settings { float tone = 0.6f, shape = 0.2f, motion = 0, gain = 1; };      // the first three run 0 to 1
struct Transport { double bpm = 120, beat = 0; bool playing = false; };         // beat is the song position

class Engine {
public:
    // Can be called again with a lower rate: anything holding a position or a tail starts afresh.
    void prepare(double sampleRate) { rate = (float) sampleRate; reset(); }
    void reset() { voices = {}; for (auto& f : low) f = {}; tick = 0; beat = 0; settled = false; age = 0; }

    void noteOn(int note, float velocity) {
        auto* v = &voices[0];
        for (auto& c : voices) { if (c.env <= 0 && !c.held) { v = &c; break; } if (c.started < v->started) v = &c; }
        v->note = note; v->held = true; v->level = velocity; v->started = ++age;
        v->step = 440.0f * std::exp2((float) (note - 69) / 12.0f) / rate;
    }
    void noteOff(int note) { for (auto& v : voices) if (v.note == note) v.held = false; }
    void allNotesOff() { for (auto& v : voices) v.held = false; }

    // In place. An effect changes what is there; a synth replaces it.
    void process(float* left, float* right, int count, const Settings& s, const Transport& t) {
        if (t.playing) beat = t.beat;                                           // the host's position wins; stopped, it runs on
        if (!settled) { now = s; settled = true; }
        const double beatStep = t.bpm / 60.0 / rate; const float ease = 1.0f - std::exp(-1.0f / (0.01f * rate));
        for (int i = 0; i < count; ++i) {
            now.tone += (s.tone - now.tone) * ease; now.shape += (s.shape - now.shape) * ease;
            now.motion += (s.motion - now.motion) * ease; now.gain += (s.gain - now.gain) * ease;
            if ((tick++ & 15) == 0) {
                const float hz = std::min(60.0f * std::exp2(now.tone * 8.2f), rate * 0.45f);
                g = std::tan(3.14159265f * hz / rate);
                drive = 1.0f + now.shape * 6.0f; makeUp = 1.0f / std::sqrt(drive);
            }
            const float dip = 1.0f - now.motion * (0.5f - 0.5f * std::cos((float) (6.283185307179586 * (beat - std::floor(beat)))));
            float in[2] = { left[i], right[i] };
            if constexpr (kSynth) in[0] = in[1] = nextVoices();
            float* out[2] = { left + i, right + i };
            for (size_t c = 0; c < 2; ++c) *out[c] = low[c].next(std::tanh(in[c] * drive) * makeUp, g) * dip * now.gain;
            beat += beatStep;
        }
    }
    double beatNow() const { return beat; }

private:
    struct Voice { int note = -1; bool held = false; float level = 0, env = 0, phase = 0, step = 0; uint64_t started = 0; };
    struct LowPass {
        float a = 0, b = 0;
        float next(float x, float k) { const float h = 1.0f / (1.0f + k * (k + 1.4142f)), v1 = h * (a + k * (x - b)), v2 = b + k * v1; a = 2 * v1 - a; b = 2 * v2 - b; return v2; }
    };
    static float blep(float p, float d) { if (p < d) { p /= d; return p + p - p * p - 1; } if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; } return 0; }
    float nextVoices() {
        float sum = 0;
        for (auto& v : voices) {
            if (!v.held && v.env <= 0) continue;
            v.env = v.held ? std::min(1.0f, v.env + 1.0f / (0.004f * rate)) : std::max(0.0f, v.env - 1.0f / (0.25f * rate));
            v.phase += v.step; if (v.phase >= 1) v.phase -= 1;
            sum += (2 * v.phase - 1 - blep(v.phase, v.step)) * v.env * v.env * v.level;
        }
        return sum * 0.25f;
    }

    std::array<Voice, 12> voices {}; std::array<LowPass, 2> low {}; Settings now;
    float rate = 48000, g = 0.5f, drive = 1, makeUp = 1; double beat = 0; uint32_t tick = 0; uint64_t age = 0; bool settled = false;
};

} // namespace topline
