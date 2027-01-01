// MIT License - Copyright (c) fintonlabs.com
// Engine tests. No JUCE, no DAW: clang++ -std=c++17 -O2 -Icore tests/engine_tests.cpp
#include <cstdio>
#include <string>
#include <vector>

#include "melody_engine.h"
#include "midi_file.h"
#include "Engine.h"
#include "Player.h"
#include <chrono>

using namespace melody;

static int checks = 0, failed = 0;
#define CHECK(cond, ...)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (!(cond)) { ++failed; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } \
    } while (0)

static const std::vector<std::vector<int>> kMinorProgs = {
    {1, 6, 3, 7}, {1, 7, 6, 7}, {6, 7, 1, 1}, {1, 3, 7, 6}, {6, 3, 7, 1}, {1, 4, 6, 7}, {6, 7, 1, 3}};
static const std::vector<std::vector<int>> kMajorProgs = {{1, 5, 6, 4}, {4, 1, 5, 6}, {6, 4, 1, 5}, {1, 4, 6, 5}};

static std::vector<Chord> prog(const Key& k, const std::vector<int>& d) {
    std::vector<Chord> out;
    for (int x : d) out.push_back(diatonicTriad(k, x - 1));
    return out;
}

static std::vector<TimedNote> chordNotes(const std::vector<Chord>& chords) {
    std::vector<TimedNote> out;
    for (int bar = 0; bar < kBars; ++bar) {
        const Chord& c = chords[(size_t)bar % chords.size()];
        out.push_back({bar * 4.0, 4.0, 36 + c.root});
        for (int iv = 0; iv < 12; ++iv)
            if (inChord(c, (c.root + iv) % 12)) out.push_back({bar * 4.0, 4.0, 48 + c.root + iv});
    }
    return out;
}

static void testGeneration() {
    int strongTotal = 0, strongCt = 0, melodies = 0;
    for (int style = 0; style < 4; ++style)
        for (int tonic = 0; tonic < 12; ++tonic)
            for (int minor = 0; minor < 2; ++minor) {
                Key k{tonic, minor == 1};
                auto& list = minor ? kMinorProgs : kMajorProgs;
                Params p;
                p.key = k;
                p.style = (Style)style;
                p.seed = (uint64_t)(style * 100 + tonic * 2 + minor + 1);
                p.candidates = 60;
                p.chords = prog(k, list[(size_t)(tonic % (int)list.size())]);
                p.density = (tonic % 3) * 0.5;
                Melody m = generate(p);
                Melody again = generate(p);
                ++melodies;
                CHECK(m.notes.size() >= 12, "too few notes: %zu", m.notes.size());
                CHECK(m.notes.size() == again.notes.size(), "same seed gave a different length");
                bool same = m.notes.size() == again.notes.size();
                int prevEnd = 0;
                bool inScale = true, ordered = true, inRange = true;
                for (size_t i = 0; i < m.notes.size(); ++i) {
                    auto& n = m.notes[i];
                    if (same && (n.pitch != again.notes[i].pitch || n.step != again.notes[i].step)) same = false;
                    int rel = ((n.pitch - k.tonic) % 12 + 12) % 12;
                    bool ok = false;
                    for (int s = 0; s < 7; ++s) ok = ok || (k.minor ? kMinorScale : kMajorScale)[s] == rel;
                    inScale = inScale && ok;
                    ordered = ordered && n.step >= prevEnd && n.len >= 1;
                    prevEnd = n.step + n.len;
                    inRange = inRange && n.pitch >= 48 && n.pitch <= 96 && n.vel >= 1 && n.vel <= 127;
                    bool strong = n.step % 4 == 0;
                    if (strong) {
                        ++strongTotal;
                        strongCt += inChord(p.chords[(size_t)(n.step / 16) % p.chords.size()], n.pitch % 12);
                    }
                }
                CHECK(same, "same seed gave different notes (%s %s)", styleDef(p.style).name, keyName(k).c_str());
                CHECK(inScale, "note outside the scale (%s %s)", styleDef(p.style).name, keyName(k).c_str());
                CHECK(ordered, "notes overlap (%s %s)", styleDef(p.style).name, keyName(k).c_str());
                CHECK(inRange, "pitch or velocity out of range (%s %s)", styleDef(p.style).name, keyName(k).c_str());
                CHECK(prevEnd <= kTotalSteps, "runs past eight bars");
                Params other = p;
                other.seed += 5000;
                Melody diff = generate(other);
                bool differs = diff.notes.size() != m.notes.size();
                for (size_t i = 0; !differs && i < m.notes.size(); ++i) differs = diff.notes[i].pitch != m.notes[i].pitch;
                CHECK(differs, "a different seed gave the same melody");
            }
    double ratio = strongTotal ? (double)strongCt / strongTotal : 0;
    std::printf("generation: %d melodies, notes on the beat that are chord tones: %.0f%%\n", melodies, ratio * 100);
    CHECK(ratio >= 0.75, "too few chord tones on the beat: %.2f", ratio);
}

static void testDetection() {
    // Progressions that read the same in the relative key (vi IV I V is i VI III VII)
    // cannot be told apart by anyone, so the major list here starts or rests on I.
    static const std::vector<std::vector<int>> majorList = {{1, 5, 6, 4}, {1, 4, 6, 5}, {1, 6, 4, 5}, {4, 5, 1, 1}};
    int total = 0, chordsOnly = 0, withMelody = 0, chordHits = 0, chordTotal = 0, sameScale = 0;
    for (int tonic = 0; tonic < 12; ++tonic)
        for (int minor = 0; minor < 2; ++minor) {
            Key k{tonic, minor == 1};
            auto& list = minor ? kMinorProgs : majorList;
            for (auto& degs : list) {
                auto chords = prog(k, degs);
                auto notes = chordNotes(chords);
                Detection d = detect(notes);
                ++total;
                bool hit = d.keys[0].key.tonic == k.tonic && d.keys[0].key.minor == k.minor;
                chordsOnly += hit;
                Key rel = k.minor ? Key{(k.tonic + 3) % 12, false} : Key{(k.tonic + 9) % 12, true};
                sameScale += hit || (d.keys[0].key.tonic == rel.tonic && d.keys[0].key.minor == rel.minor);
                if (!hit) std::printf("  key missed, chords only: wanted %s got %s (%d %d %d %d)\n", keyName(k).c_str(), keyName(d.keys[0].key).c_str(), degs[0], degs[1], degs[2], degs[3]);
                for (int b = 0; b < kBars; ++b) {
                    ++chordTotal;
                    chordHits += d.chords[(size_t)b].mask == chords[(size_t)b % chords.size()].mask;
                }
                Params p;
                p.key = k;
                p.chords = chords;
                p.seed = (uint64_t)(tonic + 1);
                p.candidates = 40;
                Melody m = generate(p);
                for (auto& n : m.notes) notes.push_back({n.step / 4.0, n.len / 4.0, n.pitch});
                Detection d2 = detect(notes);
                withMelody += d2.keys[0].key.tonic == k.tonic && d2.keys[0].key.minor == k.minor;
            }
        }
    std::printf("key detection: chords only %d/%d (right scale %d/%d), chords and melody %d/%d; chords per bar %d/%d\n",
                chordsOnly, total, sameScale, total, withMelody, total, chordHits, chordTotal);
    CHECK(sameScale == total, "key detection picked the wrong scale");
    CHECK(chordHits == chordTotal, "chord detection missed plain triads");
    CHECK(chordsOnly * 10 >= total * 8, "key detection below 80%% on chords");
    CHECK(withMelody * 10 >= total * 8, "key detection below 80%% on chords with melody");
}

static void testMidiFile() {
    MidiFile f;
    f.bpm = 128;
    MidiTrack t;
    t.name = "Melody";
    for (int i = 0; i < 20; ++i) t.notes.push_back({i * 240, 200 + i, 60 + i, 90 + i, 0});
    f.tracks.push_back(t);
    f.lengthTicks = 480 * 32;
    auto bytes = encodeMidi(f);
    MidiFile g;
    std::string err;
    CHECK(decodeMidi(bytes, g, err), "round trip failed: %s", err.c_str());
    CHECK(g.tracks.size() == 1 && g.tracks[0].notes.size() == 20, "wrong note count after round trip");
    bool same = g.tracks.size() == 1 && g.tracks[0].notes.size() == 20;
    for (size_t i = 0; same && i < 20; ++i) {
        auto& a = t.notes[i];
        auto& b = g.tracks[0].notes[i];
        same = a.tick == b.tick && a.dur == b.dur && a.pitch == b.pitch && a.vel == b.vel;
    }
    CHECK(same, "notes changed in the round trip");
    CHECK(g.bpm > 127.9 && g.bpm < 128.1, "tempo changed: %f", g.bpm);
    CHECK(g.tracks[0].name == "Melody", "track name lost");

    std::vector<uint8_t> junk = {'n', 'o', 'p', 'e', 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    CHECK(!decodeMidi(junk, g, err) && !err.empty(), "junk accepted as MIDI");
    std::vector<uint8_t> cut(bytes.begin(), bytes.begin() + (long)bytes.size() / 2);
    decodeMidi(cut, g, err); // must not crash
    ++checks;
    Rng r(9);
    for (int i = 0; i < 300; ++i) {
        std::vector<uint8_t> bad = bytes;
        for (int k = 0; k < 6; ++k) bad[(size_t)r.range(0, (int)bad.size() - 1)] = (uint8_t)r.range(0, 255);
        decodeMidi(bad, g, err); // must not crash
    }
    ++checks;
}

static void testParsing() {
    Key k;
    CHECK(parseKey("Am", k) && k.tonic == 9 && k.minor, "Am");
    CHECK(parseKey("F#m", k) && k.tonic == 6 && k.minor, "F#m");
    CHECK(parseKey("Bb", k) && k.tonic == 10 && !k.minor, "Bb");
    CHECK(parseKey("Ebm", k) && k.tonic == 3 && k.minor, "Ebm");
    CHECK(parseKey("Cmaj", k) && k.tonic == 0 && !k.minor, "Cmaj");
    CHECK(!parseKey("H", k) && !parseKey("", k) && !parseKey("Cx", k), "bad keys accepted");
    Style s;
    CHECK(parseStyle("trance", s) && s == Style::Trance, "style");
    CHECK(!parseStyle("polka", s), "unknown style accepted");
    for (int st = 0; st < 4; ++st) {
        auto& d = styleDef((Style)st);
        for (auto t : d.body) CHECK(std::string(t).size() == 16, "%s body template is not 16 steps: %s", d.name, t);
        for (auto t : d.end) CHECK(std::string(t).size() == 16, "%s end template is not 16 steps: %s", d.name, t);
        for (auto t : d.answer) CHECK(std::string(t).size() == 16, "%s answer template is not 16 steps: %s", d.name, t);
        CHECK(d.answer.size() == d.body.size(), "%s has %d answers for %d phrases", d.name, (int)d.answer.size(), (int)d.body.size());
    }
}

struct Played { long sample; bool on; int pitch; };
static std::vector<Played> playLoops(const topline::Pattern& pat, int block, double bpm, double beats, double rate = 48000) {
    topline::Player pl; std::vector<Played> out; topline::NoteEvent ev[topline::Player::kMaxEvents];
    const double step = bpm / 60.0 / rate; const long total = (long)(beats / step);
    for (long done = 0; done < total; done += block) {
        int n = (int)std::min<long>(block, total - done);
        int c = pl.process(pat, true, false, done * step, bpm, rate, n, 0, ev);
        for (int i = 0; i < c; ++i) out.push_back({done + ev[i].sample, ev[i].on, ev[i].pitch});
    }
    return out;
}

static topline::Pattern toPattern(const Melody& m) {
    topline::Pattern p;
    for (auto& n : m.notes) p.notes[p.count++] = {(int16_t)n.step, (int16_t)n.len, (uint8_t)n.pitch, (uint8_t)n.vel};
    return p;
}

static void testPlayer() {
    for (int style = 0; style < 4; ++style) {
        Params p; p.key = {9, true}; p.style = (Style)style; p.seed = 40 + (uint64_t)style; p.candidates = 40;
        for (int d : {1, 6, 3, 7}) p.chords.push_back(diatonicTriad(p.key, d - 1));
        Melody m = generate(p);
        topline::Pattern pat = toPattern(m);
        for (double bpm : {90.0, 128.0, 174.0}) {
            auto a = playLoops(pat, 64, bpm, 64), b = playLoops(pat, 480, bpm, 64), c = playLoops(pat, 1999, bpm, 64);
            int ons = 0; bool paired = true, sounding = false;
            for (auto& e : a) { if (e.on) { paired = paired && !sounding; sounding = true; ++ons; } else { paired = paired && sounding; sounding = false; } }
            CHECK(ons == 2 * (int)m.notes.size(), "%s at %.0f: %d note starts in two loops, wanted %d", styleDef(p.style).name, bpm, ons, 2 * (int)m.notes.size());
            CHECK(paired, "a note started before the last one ended, or ended twice");
            bool same = a.size() == b.size() && a.size() == c.size();
            for (size_t i = 0; same && i < a.size(); ++i)
                same = a[i].on == b[i].on && a[i].pitch == b[i].pitch && std::labs(a[i].sample - b[i].sample) <= 1 && std::labs(a[i].sample - c[i].sample) <= 1;
            CHECK(same, "%s at %.0f: the host's block size changed the timing", styleDef(p.style).name, bpm);
            long first = -1; for (auto& e : a) if (e.on) { first = e.sample; break; }
            long want = (long)(m.notes[0].step * 0.25 / (bpm / 60.0 / 48000));
            CHECK(std::labs(first - want) <= 1, "first note at %ld, wanted %ld", first, want);
        }
    }
    // Jumps, stops and a new melody end whatever is ringing.
    topline::Pattern pat; pat.count = 1; pat.notes[0] = {0, 16, 60, 100};
    topline::Player pl; topline::NoteEvent ev[topline::Player::kMaxEvents];
    const double step = 128 / 60.0 / 48000;
    int c = pl.process(pat, true, false, 0, 128, 48000, 512, 0, ev);
    CHECK(c == 1 && ev[0].on && pl.soundingNote() == 60, "the note starts");
    c = pl.process(pat, true, false, 512 * step, 128, 48000, 512, 0, ev);
    CHECK(c == 0, "nothing new in the next block");
    c = pl.process(pat, true, false, 17.0, 128, 48000, 512, 0, ev);
    CHECK(c == 1 && !ev[0].on && ev[0].sample == 0 && pl.soundingNote() < 0, "a jump ends the ringing note");
    pl.process(pat, true, false, 32.0, 128, 48000, 512, 0, ev);
    CHECK(pl.soundingNote() == 60, "the loop comes round again");
    c = pl.process(pat, false, false, 0, 128, 48000, 512, 0, ev);
    CHECK(c == 1 && !ev[0].on, "stopping ends the ringing note");
    pl.process(pat, true, false, 64.0, 128, 48000, 512, 0, ev);
    c = pl.process(pat, true, true, 64.0 + 512 * step, 128, 48000, 512, 0, ev);
    CHECK(c == 1 && !ev[0].on, "a new melody ends the ringing note");
    c = pl.process(pat, true, false, -4.0, 128, 48000, 512, 12, ev);
    CHECK(c <= 1, "count-in before bar one is quiet");
    pl.reset(); c = pl.process(pat, true, false, 0, 128, 48000, 512, 12, ev);
    CHECK(c == 1 && ev[0].pitch == 72, "the octave setting moves the note");
    // Host positions carry rounding: a note on a block edge must play once.
    pl.reset(); int ons = 0; pat.notes[0] = {4, 2, 60, 100};
    for (int i = 0; i < 400; ++i) { c = pl.process(pat, true, false, i * 512 * step + ((i % 2) ? 3e-4 : -3e-4), 128, 48000, 512, 0, ev); for (int k = 0; k < c; ++k) ons += ev[k].on; }
    double beats = 400 * 512 * step; int loops = (int)((beats - 1.0) / 32.0) + 1;
    CHECK(ons == loops, "with a jittery position the note played %d times in %d loops", ons, loops);
}

static void testLoopDetection() {
    Key k{5, true}; // F minor
    std::vector<Chord> chords; for (int d : {1, 6, 3, 7}) chords.push_back(diatonicTriad(k, d - 1));
    auto notes = chordNotes(chords);
    for (auto& n : notes) n.start += 64; // somewhere later in the song
    LoopDetection d = detectLoop(notes);
    CHECK(d.any && d.keys[0].key.tonic == 5 && d.keys[0].key.minor, "loop key: got %s", d.any ? keyName(d.keys[0].key).c_str() : "none");
    bool ok = d.chords.size() == 8;
    for (size_t i = 0; ok && i < 8; ++i) ok = d.chords[i].mask == chords[i % 4].mask;
    CHECK(ok, "loop chords wrong");
    std::vector<TimedNote> firstFour;
    for (auto& n : notes) if (n.start < 64 + 16) firstFour.push_back(n);
    d = detectLoop(firstFour);
    ok = d.chords.size() == 8;
    for (size_t i = 0; ok && i < 8; ++i) ok = d.chords[i].mask == chords[i % 4].mask;
    CHECK(ok, "four bars heard should fill all eight");
    // A second pass with different chords replaces the first.
    Key k2{9, true}; std::vector<Chord> c2; for (int x : {1, 7, 6, 7}) c2.push_back(diatonicTriad(k2, x - 1));
    auto later = chordNotes(c2); for (auto& n : later) { n.start += 96; notes.push_back(n); }
    d = detectLoop(notes);
    CHECK(d.keys[0].key.tonic == 9 && d.chords[1].mask == c2[1].mask, "newer chords should win: got %s", keyName(d.keys[0].key).c_str());
    CHECK(!detectLoop({}).any, "nothing heard, nothing found");
    {   // An eight-bar progression: every bar keeps its own chord.
        Key am{9, true}; std::vector<Chord> eight; for (int x : {1, 6, 3, 7, 1, 6, 4, 5}) eight.push_back(diatonicTriad(am, x - 1));
        auto heard = chordNotes(eight); for (auto& n : heard) n.start += 32;
        LoopDetection e8 = detectLoop(heard);
        bool all = e8.chords.size() == 8; for (size_t i = 0; all && i < 8; ++i) all = e8.chords[i].mask == eight[i].mask;
        CHECK(all && e8.keys[0].key.tonic == 9 && e8.keys[0].key.minor, "an eight-bar progression is heard bar by bar");
        // A four-bar loop brace: the song position only ever covers bars 1 to 4, round and round.
        std::vector<TimedNote> braced;
        for (int pass = 0; pass < 3; ++pass) for (int bar = 0; bar < 4; ++bar) {
            const Chord& c = eight[(size_t)bar]; braced.push_back({bar * 4.0, 4.0, 36 + c.root});
            for (int iv = 0; iv < 12; ++iv) if (inChord(c, (c.root + iv) % 12)) braced.push_back({bar * 4.0, 4.0, 48 + c.root + iv});
        }
        LoopDetection b4 = detectLoop(braced);
        bool rep = b4.chords.size() == 8; for (size_t i = 0; rep && i < 8; ++i) rep = b4.chords[i].mask == eight[i % 4].mask;
        CHECK(rep, "a four-bar loop is heard and repeated to fill eight");
    }

    topline::Capture cap; topline::HeardNote out[topline::Capture::kSize];
    cap.noteOn(60, 1.0); cap.noteOn(64, 1.0); cap.noteOff(60, 3.0);
    int n = cap.snapshot(out, 5.0);
    CHECK(n == 2 && std::fabs(out[0].len - 2.0) < 1e-9 && std::fabs(out[1].len - 4.0) < 1e-9, "capture lengths");
    for (int i = 0; i < 1000; ++i) { cap.noteOn(40 + i % 50, i * 0.5); if (i % 3) cap.noteOff(40 + i % 50, i * 0.5 + 0.4); }
    n = cap.snapshot(out, 600.0);
    bool sane = n == topline::Capture::kSize;
    for (int i = 0; sane && i < n; ++i) sane = out[i].len >= 0 && out[i].pitch >= 40 && out[i].pitch < 90;
    CHECK(sane, "capture stays sane when it wraps");
}

static void testSynthAndSpeed() {
    topline::Engine e; e.prepare(48000); e.noteOn(72, 0.8f);
    std::vector<float> l(48000), r(48000);
    e.process(l.data(), r.data(), 48000, {0.62f, 0.15f, 0, 0.25f}, {});
    double peak = 0; bool finite = true;
    for (float x : l) { finite = finite && std::isfinite(x); peak = std::max(peak, (double)std::fabs(x)); }
    CHECK(finite && peak > 0.01 && peak < 1.0, "built-in sound peak %.3f", peak);
    Params p; p.key = {9, true}; p.candidates = 300;
    for (int d : {1, 6, 3, 7}) p.chords.push_back(diatonicTriad(p.key, d - 1));
    double worst = 0;
    for (int s = 0; s < 4; ++s) {
        p.style = (Style)s; p.seed = 7;
        auto t0 = std::chrono::steady_clock::now(); generate(p);
        worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    }
    std::printf("writing a melody (300 candidates): slowest style %.1f ms\n", worst);
    CHECK(worst < 150, "Generate would stall the window: %.1f ms", worst);
}

// The two axes of the pad must each do what they say.
static void testDensityAndVariation() {
    double notes[3] = {0, 0, 0}, same[3] = {0, 0, 0};
    const double settings[3] = {0.0, 0.5, 1.0};
    for (int style = 0; style < 4; ++style)
        for (uint64_t seed = 1; seed <= 30; ++seed)
            for (int k = 0; k < 3; ++k) {
                Params p; p.key = {9, true}; p.style = (Style)style; p.seed = seed; p.candidates = 40;
                for (int d : {1, 6, 3, 7}) p.chords.push_back(diatonicTriad(p.key, d - 1));
                p.density = settings[k];
                notes[k] += (double)generate(p).notes.size();
                p.density = 0.5; p.variation = settings[k];
                Melody m = generate(p);
                // How many of bars 2 to 6 repeat an earlier bar note for note.
                std::vector<std::vector<int>> bars(8);
                for (auto& n : m.notes) { bars[(size_t)n.step / 16].push_back(n.step % 16); bars[(size_t)n.step / 16].push_back(n.pitch); }
                for (int b = 1; b < 6; ++b) for (int a = 0; a < b; ++a) if (bars[(size_t)a] == bars[(size_t)b]) { same[k] += 1; break; }
            }
    std::printf("density 0 / 0.5 / 1: %.1f / %.1f / %.1f notes; variation 0 / 0.5 / 1: %.2f / %.2f / %.2f exact repeats per melody\n",
                notes[0] / 120, notes[1] / 120, notes[2] / 120, same[0] / 120, same[1] / 120, same[2] / 120);
    CHECK(notes[0] < notes[1] && notes[1] < notes[2], "more density should mean more notes");
    CHECK(same[0] > same[1] && same[1] > same[2], "more variation should mean fewer exact repeats");
}

static std::vector<int> stepsOf(const Melody& m, int bar = -1) {
    std::vector<int> out;
    for (auto& n : m.notes) if (bar < 0 || n.step / kStepsPerBar == bar) out.push_back(n.step);
    return out;
}
static bool barSame(const Melody& a, const Melody& b, int bar) {
    std::vector<Note> x, y;
    for (auto& n : a.notes) if (n.step / kStepsPerBar == bar) x.push_back(n);
    for (auto& n : b.notes) if (n.step / kStepsPerBar == bar) y.push_back(n);
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); ++i) if (x[i].step != y[i].step || x[i].pitch != y[i].pitch || x[i].vel != y[i].vel || x[i].len > y[i].len) return false;
    return true;
}
static bool wellFormed(const Melody& m, const Key& k) {
    int prevEnd = 0;
    for (auto& n : m.notes) {
        int rel = ((n.pitch - k.tonic) % 12 + 12) % 12; bool in = false;
        for (int s = 0; s < 7; ++s) in = in || (k.minor ? kMinorScale : kMajorScale)[s] == rel;
        if (!in || n.step < prevEnd || n.len < 1 || n.step + n.len > kTotalSteps) return false;
        prevEnd = n.step + n.len;
    }
    return m.notes.size() >= 8;
}

static void testKeeping() {
    for (int style = 0; style < 4; ++style) for (auto t : styleDef((Style)style).body) CHECK(std::string(t).size() == 16, "a rhythm is not one bar long: %s", t);
    for (int style = 0; style < 4; ++style) for (auto t : styleDef((Style)style).end) CHECK(std::string(t).size() == 16, "a rhythm is not one bar long: %s", t);
    for (int pc = 48; pc < 96; ++pc) { Key k{pc % 12, pc % 2 == 0}; for (int d = -3; d <= 9; ++d) CHECK(midiToDeg(k, degToMidi(k, d)) == d, "degree does not survive the trip to MIDI and back"); }

    int rhythmKept = 0, pitchesNew = 0, lockedKept = 0, restNew = 0, tuneNewRhythm = 0, tuneSameNotes = 0, motifFollows = 0, runs = 0;
    double sharedPitch = 0;
    for (int i = 0; i < 40; ++i) {
        Key k{(i * 5) % 12, i % 3 != 0};
        Params p; p.key = k; p.style = (Style)(i % 4); p.seed = 500 + (uint64_t)i; p.candidates = 60;
        p.chords = prog(k, (k.minor ? kMinorProgs : kMajorProgs)[(size_t)i % 4]);
        const Melody first = generate(p);
        ++runs;

        Params q = p; q.seed = 9000 + (uint64_t)i; q.keep.notes = first.notes; q.keep.rhythm = true;      // new notes
        const Melody notes = generate(q);
        CHECK(wellFormed(notes, k), "new notes: not a well formed melody");
        rhythmKept += stepsOf(notes) == stepsOf(first);
        bool differs = notes.notes.size() != first.notes.size();
        for (size_t n = 0; !differs && n < notes.notes.size(); ++n) differs = notes.notes[n].pitch != first.notes[n].pitch;
        pitchesNew += differs;
        const Melody notesAgain = generate(q);
        CHECK(stepsOf(notesAgain) == stepsOf(notes), "new notes: not the same twice");

        Params r = p; r.seed = 9100 + (uint64_t)i; r.keep.notes = first.notes; r.keep.lockBars = 0x03;   // bars 1 and 2 kept
        const Melody locked = generate(r);
        CHECK(wellFormed(locked, k), "kept bars: not a well formed melody");
        lockedKept += barSame(first, locked, 0) && barSame(first, locked, 1);
        bool other = false; for (int bar = 2; bar < 8; ++bar) other = other || !barSame(first, locked, bar);
        restNew += other;
        motifFollows += stepsOf(locked, 2).size() == stepsOf(first, 0).size();   // bar 3 takes the kept motif's rhythm

        Params c = p; c.seed = 9200 + (uint64_t)i; c.keep.notes = first.notes; c.keep.contour = true;     // new rhythm
        const Melody tune = generate(c);
        CHECK(wellFormed(tune, k), "new rhythm: not a well formed melody");
        tuneNewRhythm += stepsOf(tune) != stepsOf(first);
        bool had[128] = {false}; for (auto& n : first.notes) had[n.pitch] = true;
        int shared = 0; for (auto& n : tune.notes) shared += had[n.pitch];
        sharedPitch += shared / (double)tune.notes.size();
        tuneSameNotes += !tune.notes.empty() && !first.notes.empty() && std::abs(tune.notes.front().pitch - first.notes.front().pitch) <= 4;

        Params all = p; all.seed = 9300 + (uint64_t)i; all.keep.notes = first.notes; all.keep.lockBars = 0xff;
        const Melody whole = generate(all);
        bool same = whole.notes.size() == first.notes.size();
        for (size_t n = 0; same && n < whole.notes.size(); ++n) same = whole.notes[n].step == first.notes[n].step && whole.notes[n].pitch == first.notes[n].pitch && whole.notes[n].len == first.notes[n].len;
        CHECK(same, "every bar kept: the melody changed");
    }
    std::printf("keeping, of %d: rhythm kept %d, pitches new %d, kept bars exact %d, rest new %d, motif rhythm reused %d, new rhythm %d, same opening note %d, shared pitches %.0f%%\n",
                runs, rhythmKept, pitchesNew, lockedKept, restNew, motifFollows, tuneNewRhythm, tuneSameNotes, 100 * sharedPitch / runs);
    CHECK(rhythmKept == runs, "New notes changed the rhythm in %d of %d", runs - rhythmKept, runs);
    CHECK(pitchesNew >= runs - 1, "New notes left the pitches alone in %d of %d", runs - pitchesNew, runs);
    CHECK(lockedKept == runs, "kept bars changed in %d of %d", runs - lockedKept, runs);
    CHECK(restNew >= runs - 1, "the bars that were not kept came back the same in %d", runs - restNew);
    CHECK(motifFollows == runs, "the new bars did not take the kept motif's rhythm in %d", runs - motifFollows);
    CHECK(tuneNewRhythm == runs, "New rhythm kept the rhythm in %d of %d", runs - tuneNewRhythm, runs);
    CHECK(sharedPitch / runs > 0.85, "New rhythm lost the tune: only %.0f%% of its notes were in the old one", 100 * sharedPitch / runs);

    // A kept bar from a melody in another key is still returned as it was.
    { Params p; p.key = {9, true}; p.chords = prog(p.key, {1, 6, 3, 7}); p.seed = 77; p.candidates = 40;
      const Melody a = generate(p); Params q = p; q.key = {2, true}; q.chords = prog(q.key, {1, 6, 3, 7}); q.seed = 78; q.keep.notes = a.notes; q.keep.lockBars = 0x01;
      const Melody b = generate(q); CHECK(barSame(a, b, 0), "a kept bar changed when the key did"); }
    // Kept notes that make no sense do no harm.
    { Params p; p.key = {0, false}; p.chords = prog(p.key, {1, 5, 6, 4}); p.seed = 5; p.candidates = 20;
      p.keep.notes = {{-4, 2, 60, 100}, {500, 1, 200, 100}, {3, 1, 61, 90}, {3, 1, 64, 90}}; p.keep.lockBars = 0xff;
      const Melody m = generate(p); CHECK(m.notes.size() <= 1, "nonsense kept notes were not handled"); 
      p.keep.lockBars = 0x10; p.keep.rhythm = true; p.keep.contour = true; const Melody n = generate(p); CHECK(n.notes.size() < 200, "nonsense kept notes with every option on"); }
}

// When the chords played in have a rhythm, the melody keeps out of its way.
static void testInputRhythm() {
    std::vector<uint8_t> stabs((size_t)kTotalSteps, 0), pads((size_t)kTotalSteps, 0);
    for (int bar = 0; bar < kBars; ++bar) { for (int at : {0, 3, 6, 10, 12}) stabs[(size_t)(bar * 16 + at)] = 1; pads[(size_t)(bar * 16)] = 1; }
    double with = 0, without = 0; int same = 0, runs = 0;
    for (int i = 0; i < 48; ++i) {
        Key k{(i * 7) % 12, true};
        Params p; p.key = k; p.style = (Style)(i % 4); p.seed = 700 + (uint64_t)i; p.candidates = 80; p.chords = prog(k, kMinorProgs[(size_t)i % 5]);
        const Melody plain = generate(p);
        Params q = p; q.inputHits = stabs; const Melody steered = generate(q);
        Params r = p; r.inputHits = pads; const Melody held = generate(r);
        auto share = [&](const Melody& m) { int on = 0, all = 0; for (auto& n : m.notes) { if (n.step % 16 == 0) continue; ++all; on += stabs[(size_t)n.step]; } return all ? on / (double)all : 0.0; };
        with += share(steered); without += share(plain); ++runs;
        bool eq = held.notes.size() == plain.notes.size(); for (size_t n = 0; eq && n < held.notes.size(); ++n) eq = held.notes[n].step == plain.notes[n].step && held.notes[n].pitch == plain.notes[n].pitch;
        same += eq;
    }
    std::printf("input rhythm: melody notes landing on the chords' hits %.0f%% steered, %.0f%% not\n", 100 * with / runs, 100 * without / runs);
    CHECK(with < without * 0.8, "the melody did not move off the chords' rhythm: %.2f against %.2f", with / runs, without / runs);
    CHECK(same == runs, "held chords changed the melody in %d of %d", runs - same, runs);
}

// A made-up listener with a fixed taste rates melodies; the chooser should then favour what they like.
static void testTaste() {
    auto liking = [](const TasteFeatures& f) { return 2.0 * f.v[4] - 1.5 * f.v[7] + 1.0 * f.v[14] - 2.0 * f.v[6]; };  // repeats, a narrow range, ends on the tonic, few leaps
    std::vector<Rated> none; CHECK(learnTaste(none).strength == 0, "no ratings: taste should be off");
    std::vector<Rated> data; std::vector<double> likes;
    auto params = [](int i) { Key k{(i * 5) % 12, i % 4 != 0}; Params p; p.key = k; p.style = (Style)(i % 4); p.seed = 3000 + (uint64_t)i; p.candidates = 60;
        p.chords = prog(k, (k.minor ? kMinorProgs : kMajorProgs)[(size_t)i % 4]); return p; };
    for (int i = 0; i < 80; ++i) { Params p = params(i); const Melody m = generate(p); Rated r; r.f = tasteFeatures(m.notes, p.key, p.chords); r.style = (int)p.style; data.push_back(r); likes.push_back(liking(r.f)); }
    std::vector<double> sorted = likes; std::sort(sorted.begin(), sorted.end()); const double median = sorted[40];
    for (size_t i = 0; i < data.size(); ++i) data[i].liked = likes[i] > median;
    { std::vector<Rated> few(data.begin(), data.begin() + 7); CHECK(learnTaste(few).strength == 0, "seven ratings: too few to act on");
      std::vector<Rated> oneSided; for (auto& d : data) if (d.liked) oneSided.push_back(d); CHECK(learnTaste(oneSided).strength == 0, "only keeps: nothing to tell apart"); }
    const Taste taste = learnTaste(data);
    CHECK(taste.rated == 80 && taste.strength == 1.0, "80 ratings should give full strength, got %.2f", taste.strength);
    int agree = 0; for (size_t i = 0; i < data.size(); ++i) agree += (taste.value(data[i].f) > 0) == data[i].liked;
    double with = 0, without = 0; int liked = 0, likedPlain = 0, changed = 0, sound = 0, runs = 0; double scoreDrop = 0;
    for (int i = 200; i < 260; ++i) {
        Params p = params(i); p.candidates = 300;
        const Melody plain = generate(p); Params q = p; q.taste = taste; const Melody chosen = generate(q), again = generate(q);
        const double a = liking(tasteFeatures(chosen.notes, p.key, p.chords)), b = liking(tasteFeatures(plain.notes, p.key, p.chords));
        with += a; without += b; liked += a > median; likedPlain += b > median; ++runs; scoreDrop += plain.score - chosen.score;
        changed += chosen.notes.size() != plain.notes.size() || !std::equal(chosen.notes.begin(), chosen.notes.end(), plain.notes.begin(), [](const Note& x, const Note& y) { return x.step == y.step && x.pitch == y.pitch; });
        sound += wellFormed(chosen, p.key);
        CHECK(chosen.notes.size() == again.notes.size() && std::equal(chosen.notes.begin(), chosen.notes.end(), again.notes.begin(), [](const Note& x, const Note& y) { return x.step == y.step && x.pitch == y.pitch; }), "taste: not the same twice");
    }
    std::printf("taste: model agrees with %d of 80 ratings; of %d new melodies the made-up listener likes %d chosen by taste, %d without; rule score given up %.2f on average; %d differ\n",
                agree, runs, liked, likedPlain, scoreDrop / runs, changed);
    CHECK(agree >= 68, "the model fits only %d of 80 of its own ratings", agree);
    CHECK(liked >= likedPlain + 10 && with > without, "choosing by taste did not move toward the listener: %d against %d", liked, likedPlain);
    CHECK(sound == runs, "taste chose %d melodies that are not well formed", runs - sound);
    Taste off = taste; off.strength = 0; { Params p = params(5); const Melody a = generate(p); p.taste = off; const Melody b = generate(p); CHECK(a.notes.size() == b.notes.size() && a.score == b.score, "taste at zero strength changed the melody"); }
    { Params p = params(3); p.candidates = 300; p.taste = taste; auto t0 = std::chrono::steady_clock::now(); generate(p); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      std::printf("writing a melody with taste: %.1f ms\n", ms); CHECK(ms < 100, "choosing by taste is slow: %.1f ms", ms); }
}

int main() {
    testParsing();
    testMidiFile();
    testGeneration();
    testDetection();
    testPlayer();
    testLoopDetection();
    testSynthAndSpeed();
    testDensityAndVariation();
    testKeeping();
    testInputRhythm();
    testTaste();
    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
