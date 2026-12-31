// MIT License - Copyright (c) fintonlabs.com
// Drives the real processor and window without a DAW.  <program> --snapshots <folder>  also writes pictures of the window.
#include "Editor.h"
#include "midi_file.h"
#include <cstdio>
static int checks = 0, failures = 0;
static void check(bool ok, const char* what) { ++checks; if (!ok) ++failures; std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what); }

struct Head : juce::AudioPlayHead {
    double ppq = 0, bpm = 128; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm(bpm); p.setPpqPosition(ppq); p.setIsPlaying(playing); return p; }
};

struct Run { std::vector<float> audio; std::vector<juce::MidiMessage> midi; std::vector<double> beats; };
// Plays `beats` of song from `from`, optionally sending notes in as a chord track would.
static Run play(ToplineProcessor& p, Head& head, double from, double beats, const std::vector<melody::TimedNote>* chords = nullptr) {
    p.setPlayHead(&head); p.setRateAndBufferSizeDetails(48000, 512); p.prepareToPlay(48000, 512);
    Run out; juce::AudioBuffer<float> b(2, 512); const double step = head.bpm / 60.0 / 48000.0; const long total = (long) (beats / step);
    for (long done = 0; done < total; done += 512) {
        head.ppq = from + (double) done * step; juce::MidiBuffer m; const double end = head.ppq + 512 * step;
        if (chords) for (auto& n : *chords) {
            if (n.start >= head.ppq && n.start < end) m.addEvent(juce::MidiMessage::noteOn(1, n.pitch, 0.7f), (int) ((n.start - head.ppq) / step));
            const double off = n.start + n.len - 0.01;
            if (off >= head.ppq && off < end) m.addEvent(juce::MidiMessage::noteOff(1, n.pitch), (int) ((off - head.ppq) / step));
        }
        p.processBlock(b, m);
        out.audio.insert(out.audio.end(), b.getReadPointer(0), b.getReadPointer(0) + 512);
        for (const auto e : m) { out.midi.push_back(e.getMessage()); out.beats.push_back(head.ppq + e.samplePosition * step); }
    }
    return out;
}
static float peak(const std::vector<float>& v) { float p = 0; for (float x : v) p = std::isfinite(x) ? juce::jmax(p, std::abs(x)) : 99; return p; }
static int noteOns(const Run& r) { int n = 0; for (auto& m : r.midi) n += m.isNoteOn(); return n; }
static bool samePattern(const MelodyEntry& a, const MelodyEntry& b) {
    if (a.pattern.count != b.pattern.count || a.chords.size() != b.chords.size() || a.key.tonic != b.key.tonic || a.key.minor != b.key.minor || a.seed != b.seed || a.style != b.style) return false;
    for (int i = 0; i < a.pattern.count; ++i) { auto& x = a.pattern.notes[i]; auto& y = b.pattern.notes[i]; if (x.step != y.step || x.len != y.len || x.pitch != y.pitch || x.vel != y.vel) return false; }
    for (size_t i = 0; i < a.chords.size(); ++i) if (a.chords[i].mask != b.chords[i].mask || a.chords[i].root != b.chords[i].root) return false;
    return true;
}
static std::vector<melody::TimedNote> chordTrack(const melody::Key& k, std::initializer_list<int> degrees, double from) {
    std::vector<melody::TimedNote> out; int bar = 0;
    for (int rep = 0; rep < 2; ++rep) for (int d : degrees) {
        const auto c = melody::diatonicTriad(k, d - 1); out.push_back({ from + bar * 4.0, 4.0, 36 + c.root });
        for (int iv = 0; iv < 12; ++iv) if (melody::inChord(c, (c.root + iv) % 12)) out.push_back({ from + bar * 4.0, 4.0, 48 + c.root + iv });
        ++bar;
    }
    return out;
}

static void snapshot(juce::AudioProcessorEditor& e, const juce::File& f) {
    f.deleteFile(); juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(e.createComponentSnapshot(e.getLocalBounds(), true, 2.0f), out);
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    // Ratings go to a file of the tests' own, never the user's.
    const auto tasteFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("topline-tests").getChildFile("taste-" + juce::String(juce::Random::getSystemRandom().nextInt(1000000)) + ".txt");
    TasteStore::file() = tasteFile; tasteFile.deleteFile();
    if (argc > 2 && juce::String(argv[1]) == "--snapshots") {
        const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]); dir.createDirectory();
        { ToplineProcessor p; std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditor()); snapshot(*e, dir.getChildFile("empty.png")); }
        int shot = 0;
        for (int w : { 760, 570, 1520 }) {
            ToplineProcessor p; p.setValue("style", (float) (shot % 4)); p.setValue("key", 6.0f); p.setValue("chords", 1.0f + (float) shot);
            for (int i = 0; i <= shot; ++i) p.generate();
            if (shot == 1) { p.feedHeardNotes(chordTrack({ 3, true }, { 6, 7, 1, 1 }, 0)); p.setValue("key", 0); p.setValue("chords", 0); p.generate(); p.setPreview(true); }
            if (shot == 2) { Head h; play(p, h, 9.0, 0.3); }
            p.editorWidth = w; std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditor());
            auto& c = static_cast<ToplineEditor*>(e.get())->content; c.refresh(); c.roll.settle();
            snapshot(*e, dir.getChildFile("window-" + juce::String(w) + ".png")); ++shot;
        }
        {   // bars 1 and 2 kept, playing in bar 3, and New notes caught part of the way through its arrival
            ToplineProcessor p; p.setValue("style", 3.0f); p.setValue("key", 10.0f); p.generate(); p.setBarKept(0, true); p.setBarKept(1, true);
            std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditor()); auto& c = static_cast<ToplineEditor*>(e.get())->content;
            Head h; play(p, h, 9.1, 0.3); c.refresh(); c.roll.settle(); snapshot(*e, dir.getChildFile("kept-playing.png"));
            c.newNotes.onClick(); c.roll.freezeAt(150); snapshot(*e, dir.getChildFile("arriving.png"));
            c.generate.onClick(); p.setBarKept(0, false); p.setBarKept(1, false); c.generate.onClick(); c.refresh(); c.roll.freezeAt(120); snapshot(*e, dir.getChildFile("arriving-new.png"));
            for (int i = 0; i < 8; ++i) p.setBarKept(i, true); c.refresh(); c.generate.onClick(); c.roll.settle(); snapshot(*e, dir.getChildFile("all-kept.png"));
            for (int i = 0; i < 8; ++i) p.setBarKept(i, false); for (int i = 0; i < 5; ++i) { c.generate.onClick(); c.skip.onClick(); c.generate.onClick(); c.keep.onClick(); } c.roll.settle(); snapshot(*e, dir.getChildFile("taste.png")); tasteFile.deleteFile();
        }
        return 0;
    }

    ToplineProcessor p; Head head; MelodyEntry e;
    check(!p.currentMelody(e) && noteOns(play(p, head, 0, 8)) == 0, "a new instance has no melody and plays nothing");
    p.generate();
    check(p.currentMelody(e) && e.pattern.count >= 12 && p.numMelodies() == 1, "Generate writes a melody");
    check(e.key.tonic == 9 && e.key.minor, "with nothing heard it is written in A minor");

    auto run = play(p, head, 0, 31.9);
    check(noteOns(run) == e.pattern.count, "one loop sends every note out as MIDI");
    bool timed = !run.midi.empty();
    { int i = 0; for (size_t k = 0; k < run.midi.size(); ++k) if (run.midi[k].isNoteOn()) { timed = timed && i < e.pattern.count && run.midi[k].getNoteNumber() == e.pattern.notes[i].pitch && std::abs(run.beats[k] - e.pattern.notes[i].step * 0.25) < 0.002; ++i; } }
    check(timed, "each on its own sixteenth, at the written pitch");
    check(peak(run.audio) > 0.01f && peak(run.audio) < 1.0f, "the built-in sound is heard and stays below clipping");
    p.setValue("sound", 0); auto quiet = play(p, head, 0, 31.9);
    check(peak(quiet.audio) < 1e-4f && noteOns(quiet) == e.pattern.count, "with the sound off it is silent but the MIDI still goes out");
    p.setValue("sound", 1); p.setValue("play", 0);
    check(noteOns(play(p, head, 0, 32)) == 0, "with Play with host off it stays out of the way");
    p.setValue("play", 1); p.setValue("octave", 3);
    { auto up = play(p, head, 0, 8); bool ok = false; for (auto& m : up.midi) if (m.isNoteOn()) { ok = m.getNoteNumber() == e.pattern.notes[0].pitch + 12; break; } check(ok, "Octave moves what is played"); }
    p.setValue("octave", 2);
    for (double bpm : { 90.0, 174.0 }) { head.bpm = bpm; check(noteOns(play(p, head, 64, 31.9)) == e.pattern.count, "it follows the host's tempo"); }
    head.bpm = 128; head.playing = false;
    check(noteOns(play(p, head, 0, 8)) == 0, "stopped, it is quiet");
    p.setPreview(true); check(noteOns(play(p, head, 0, 32)) >= e.pattern.count - 1, "Preview plays it with the host stopped");
    p.setPreview(false); head.playing = true;

    // A chord track played in decides the key and chords.
    const melody::Key fm { 5, true }; const auto track = chordTrack(fm, { 1, 6, 3, 7 }, 32);
    auto heardRun = play(p, head, 32, 33, &track);
    const auto ctx = p.context();
    check(ctx.heard && ctx.keyHeard && ctx.key.tonic == 5 && ctx.key.minor, "the key is heard from the chords played in");
    const int wanted[4] = { 0, 5, 2, 6 }; bool chordsOk = ctx.chords.size() == 8; for (size_t i = 0; chordsOk && i < 8; ++i) chordsOk = ctx.chords[i].mask == melody::diatonicTriad(fm, wanted[i % 4]).mask;
    check(chordsOk, "and so are the chords, bar by bar");
    bool passed = false; for (auto& m : heardRun.midi) passed = passed || (m.isNoteOn() && m.getNoteNumber() < 60); check(!passed, "the chords played in are not sent on");
    p.generate(); MelodyEntry f; p.currentMelody(f);
    check(f.key.tonic == 5 && p.numMelodies() == 2 && p.currentIndex() == 1, "the next melody is written for them");
    bool inKey = true; for (int i = 0; i < f.pattern.count; ++i) { const int rel = (f.pattern.notes[i].pitch - 5 + 120) % 12; bool ok = false; for (int s : melody::kMinorScale) ok = ok || s == rel; inKey = inKey && ok; }
    check(inKey, "and every note of it is in that key");
    p.setValue("key", 10); p.setValue("chords", 2);
    { const auto c = p.context(); check(c.key.tonic == 9 && c.key.minor && !c.keyHeard && c.chords[1].root == 7, "Key and Chords set by hand win over what was heard"); }
    p.setValue("key", 0); p.setValue("chords", 0);

    p.step(-1); MelodyEntry back; p.currentMelody(back); check(samePattern(back, e) && p.currentIndex() == 0, "the earlier melody is still there");
    p.step(-1); check(p.currentIndex() == 0, "and there is nothing before the first");
    check(noteOns(play(p, head, 0, 31.9)) == e.pattern.count, "going back plays the earlier one");

    juce::MemoryBlock saved; p.getStateInformation(saved);
    ToplineProcessor q; q.setStateInformation(saved.getData(), (int) saved.getSize());
    MelodyEntry q0, q1; q.currentMelody(q0); q.step(1); q.currentMelody(q1); q.step(-1);
    check(q.numMelodies() == 2 && samePattern(q0, e) && samePattern(q1, f), "a saved session restores every melody, note for note");
    { Head h2; auto a = play(p, head, 0, 31.9), b = play(q, h2, 0, 31.9); check(a.audio == b.audio && noteOns(a) == noteOns(b), "and sounds exactly the same"); }
    const char junk[] = "not a session"; q.setStateInformation(junk, sizeof junk); MelodyEntry still; q.currentMelody(still);
    check(q.numMelodies() == 2 && samePattern(still, e), "damaged state is ignored");
    for (int i = 0; i < 40; ++i) q.generate();
    check(q.numMelodies() == ToplineProcessor::kMaxHistory, "the list of melodies stops growing at its limit");

    juce::String error; const auto file = p.writeMidiFile(error);
    melody::MidiFile mf; std::string err; const bool readBack = file.existsAsFile() && melody::readMidi(file.getFullPathName().toStdString(), mf, err);
    bool sameNotes = readBack && mf.tracks.size() == 1 && (int) mf.tracks[0].notes.size() == e.pattern.count;
    for (int i = 0; sameNotes && i < e.pattern.count; ++i) sameNotes = mf.tracks[0].notes[(size_t) i].pitch == e.pattern.notes[i].pitch && mf.tracks[0].notes[(size_t) i].tick == e.pattern.notes[i].step * mf.ppq / 4;
    check(sameNotes && mf.lengthTicks == 32 * mf.ppq, "the dragged MIDI file holds the melody and is eight bars long");
    { ToplineProcessor none; juce::String why; check(!none.writeMidiFile(why).existsAsFile() && why.isNotEmpty(), "with no melody the drag says why"); }

    { ToplineProcessor r; std::unique_ptr<ToplineEditor> ed(static_cast<ToplineEditor*>(r.createEditor())); auto& c = ed->content;
      check(!c.roll.hasMelody && !c.drag.enabled && !c.preview.isEnabled(), "the window starts with nothing to show or drag");
      c.generate.onClick(); check(r.numMelodies() == 1 && c.roll.hasMelody && c.drag.enabled && c.countLine == "1 of 1", "Generate in the window writes and shows a melody");
      c.style.setSelectedId(3, juce::sendNotificationSync); c.generate.onClick(); MelodyEntry t; r.currentMelody(t);
      check(juce::roundToInt(r.value("style")) == 2 && t.style == 2 && c.countLine == "2 of 2", "the Style menu sets what the next one is");
      c.previous.onClick(); check(r.currentIndex() == 0 && c.countLine == "1 of 2" && !c.previous.isEnabled() && c.next.isEnabled(), "the arrows step through them");
      c.level.setValue(-20.0, juce::sendNotificationSync); check(std::abs(r.value("level") + 20.0f) < 1e-3f, "a slider in the window moves its parameter");
      { MelodyEntry before; r.currentMelody(before); const int had = r.numMelodies();
        c.pad.set(0.9f, 0.1f, true); MelodyEntry after; r.currentMelody(after);
        check(std::abs(r.value("density") - 0.9f) < 1e-3f && std::abs(r.value("variation") - 0.1f) < 1e-3f, "the pad sets density across and variation up");
        check(r.numMelodies() == had + 1 && after.seed == before.seed && after.pattern.count > before.pattern.count, "letting go rewrites the same idea, busier, and keeps the old one");
        c.pad.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)); check(std::abs(r.value("density") - 0.85f) < 1e-3f, "arrow keys move the pad");
        c.pad.set(0.5f, 0.5f, false); }
      { ToplineProcessor fresh; std::unique_ptr<ToplineEditor> e2(static_cast<ToplineEditor*>(fresh.createEditor())); e2->content.pad.set(0.2f, 0.8f, true); check(fresh.numMelodies() == 0, "the pad alone does not write a melody where there is none"); }
      c.preview.onClick(); check(r.previewing() && c.preview.getButtonText() == "Stop", "Preview turns into Stop");
      c.preview.onClick(); check(!r.previewing() && c.preview.getButtonText() == "Preview", "and back");
      check(c.contextLine.contains("A minor") && c.contextLine.startsWith("Nothing heard"), "the window says what the next melody will be written for");
      { auto sameBar = [](const MelodyEntry& a, const MelodyEntry& b, int bar) { std::vector<int> x, y;
            for (int i = 0; i < a.pattern.count; ++i) if (a.pattern.notes[i].step / 16 == bar) { x.push_back(a.pattern.notes[i].step); x.push_back(a.pattern.notes[i].pitch); }
            for (int i = 0; i < b.pattern.count; ++i) if (b.pattern.notes[i].step / 16 == bar) { y.push_back(b.pattern.notes[i].step); y.push_back(b.pattern.notes[i].pitch); }
            return x == y; };
        auto steps = [](const MelodyEntry& a) { std::vector<int> x; for (int i = 0; i < a.pattern.count; ++i) x.push_back(a.pattern.notes[i].step); return x; };
        auto pitches = [](const MelodyEntry& a) { std::vector<int> x; for (int i = 0; i < a.pattern.count; ++i) x.push_back(a.pattern.notes[i].pitch); return x; };
        c.generate.onClick(); MelodyEntry base; r.currentMelody(base); int had = r.numMelodies();
        check(c.newNotes.isEnabled() && c.newRhythm.isEnabled() && c.bars[0].isEnabled(), "with a melody, New notes, New rhythm and the bar names can be used");
        c.newNotes.onClick(); MelodyEntry nn; r.currentMelody(nn);
        check(r.numMelodies() == had + 1 && steps(nn) == steps(base) && pitches(nn) != pitches(base), "New notes keeps the rhythm and changes the notes");
        r.step(-1); c.refresh(); c.newRhythm.onClick(); MelodyEntry nr; r.currentMelody(nr);
        check(steps(nr) != steps(base) && nr.pattern.notes[0].pitch == base.pattern.notes[0].pitch, "New rhythm changes the rhythm and starts on the same note");
        r.step(-2); c.refresh(); r.currentMelody(base);
        c.bars[0].setToggleState(true, juce::sendNotificationSync); c.bars[1].setToggleState(true, juce::sendNotificationSync);
        check(r.keptBars() == 3, "clicking a chord name keeps that bar");
        bool keptAll = true, restChanged = false;
        for (int i = 0; i < 6; ++i) { c.generate.onClick(); MelodyEntry g; r.currentMelody(g); keptAll = keptAll && sameBar(g, base, 0) && sameBar(g, base, 1); for (int bar = 2; bar < 8; ++bar) restChanged = restChanged || !sameBar(g, base, bar); r.currentMelody(base); }
        check(keptAll && restChanged, "kept bars come back note for note while the others are rewritten");
        c.pad.set(0.8f, 0.5f, true); { MelodyEntry g; r.currentMelody(g); check(sameBar(g, base, 0) && sameBar(g, base, 1), "and the pad leaves them alone too"); }
        c.pad.set(0.5f, 0.5f, false);
        juce::MemoryBlock mb; r.getStateInformation(mb); ToplineProcessor r2; r2.setStateInformation(mb.getData(), (int) mb.getSize()); check(r2.keptBars() == 3, "kept bars are saved with the session");
        for (int i = 0; i < 8; ++i) r.setBarKept(i, true); c.refresh(); had = r.numMelodies(); c.generate.onClick();
        check(r.numMelodies() == had && c.message.isNotEmpty(), "with every bar kept, Generate says why it wrote nothing");
        for (int i = 0; i < 8; ++i) r.setBarKept(i, false); c.refresh(); c.generate.onClick(); check(c.message.isEmpty() && r.numMelodies() == had + 1, "and works again once a bar is freed");
        check(c.roll.arriving(), "a new melody arrives with a short animation"); c.roll.settle(); check(!c.roll.arriving(), "which ends"); }
      { // ratings
        check(TasteStore::file() == tasteFile && !tasteFile.existsAsFile() && r.tasteStatus().rated == 0, "ratings start empty, in the tests' own file");
        c.keep.onClick(); check(r.rating() == 1 && c.keep.getToggleState() && r.tasteStatus().rated == 1 && r.tasteStatus().liked == 1 && tasteFile.existsAsFile(), "Keep rates the melody and saves it");
        c.keep.onClick(); check(r.rating() == 0 && !c.keep.getToggleState() && r.tasteStatus().rated == 0, "Keep again takes the rating back");
        int had = r.numMelodies(); MelodyEntry was; r.currentMelody(was); c.skip.onClick(); MelodyEntry now; r.currentMelody(now);
        check(r.numMelodies() == had + 1 && now.id != was.id && r.rating() == 0 && r.tasteStatus().rated == 1 && r.tasteStatus().liked == 0, "Skip counts a miss and writes another");
        c.previous.onClick(); check(r.rating() == -1 && c.skip.getToggleState(), "the skipped one still shows as skipped"); c.next.onClick();
        c.drag.makeFile(); check(r.rating() == 1 && r.tasteStatus().liked == 1, "dragging a melody out counts as keeping it");
        check(!r.tasteStatus().enough && c.tasteLine.startsWith("2 rated"), "two ratings are not enough to act on, and the window says so");
        for (int i = 0; i < 5; ++i) { c.generate.onClick(); c.skip.onClick(); c.generate.onClick(); c.keep.onClick(); }
        const auto st = r.tasteStatus(); check(st.rated == 12 && st.liked == 6 && st.enough && st.inUse && c.tasteLine.startsWith("Chosen by your taste"), "after enough of both, melodies are chosen by taste");
        c.generate.onClick(); MelodyEntry tasted; check(r.currentMelody(tasted) && tasted.pattern.count >= 8, "and Generate still writes a melody");
        { ToplineProcessor other; check(other.tasteStatus().rated == 12 && other.tasteStatus().enough, "another instance has the same ratings");
          juce::MemoryBlock mb; r.getStateInformation(mb); other.setStateInformation(mb.getData(), (int) mb.getSize()); other.step(-1); check(other.rating() == 1, "a saved session remembers which melodies were rated");
          other.step(1); other.generate(); other.rate(1); r.generate(); check(r.tasteStatus().rated == 13, "a rating made in one instance reaches the others"); }
        r.setUseTaste(false); c.refresh(); check(!r.tasteStatus().inUse && r.tasteStatus().enough && c.tasteLine.startsWith("Taste is off"), "taste can be switched off without losing the ratings");
        r.setUseTaste(true); check(r.forgetTaste().isEmpty() && r.tasteStatus().rated == 0 && r.rating() == 0, "Forget clears every rating");
        { ToplineProcessor other; check(other.tasteStatus().rated == 0, "for every instance"); }
        tasteFile.replaceWithText("something else entirely\n1 1 0 9 1 x y\n"); { ToplineProcessor other; check(other.tasteStatus().rated == 0, "a ratings file that is not ours is read as empty"); }
        tasteFile.replaceWithText("topline-taste 1\nbroken line\n5 1 0 9 1 9:649:1:0 0:2:69,4:2:72\n7 0 0 9 1 9:649:1:0 0:2:300,4:2:72\n"); { ToplineProcessor other; check(other.tasteStatus().rated == 1, "damaged lines in it are left out"); }
        tasteFile.deleteFile(); c.refresh(); }
      bool named = true; for (auto* ch : c.getChildren()) { if (dynamic_cast<juce::TooltipWindow*>(ch)) continue; const bool ok = ch->getTitle().isNotEmpty() && (ch == &c.roll || !ch->isEnabled() || ch->getWantsKeyboardFocus()); if (!ok) std::printf("      unnamed or unreachable: %s title=[%s] focus=%d\n", typeid(*ch).name(), ch->getTitle().toRawUTF8(), (int) ch->getWantsKeyboardFocus()); named = named && ok; } check(named, "every control has a name and can be reached by keyboard");
      ed->setSize(570, 405); ed.reset(); ed.reset(static_cast<ToplineEditor*>(r.createEditor())); check(ed->getWidth() == 570, "the window opens at the size it was left"); }
    tasteFile.deleteFile();
    std::printf("%d checks, %d failed\n", checks, failures); return failures != 0;
}
