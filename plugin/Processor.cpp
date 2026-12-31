// MIT License - Copyright (c) fintonlabs.com
#include "Processor.h"
#include "Editor.h"
#include "midi_file.h"
using namespace topline;

namespace {
// The order of every list here is saved in sessions. Add to the end, never reorder.
const int kProgressions[][4] = { {1, 6, 3, 7}, {1, 7, 6, 7}, {6, 7, 1, 1}, {1, 3, 7, 6}, {6, 3, 7, 1}, {1, 4, 6, 7},
                                 {6, 7, 1, 3}, {1, 5, 6, 4}, {4, 1, 5, 6}, {1, 4, 6, 5}, {1, 6, 4, 5} };
const int kNumProgressions = (int) (sizeof kProgressions / sizeof kProgressions[0]);

std::vector<melody::Chord> progression(const melody::Key& k, int index) {
    std::vector<melody::Chord> out;
    for (int d : kProgressions[juce::jlimit(0, kNumProgressions - 1, index)]) out.push_back(melody::diatonicTriad(k, d - 1));
    return out;
}
std::atomic<double> lastBpm { 128.0 };
}

const juce::StringArray& ToplineProcessor::styleNames() { static const juce::StringArray a { "Anthem", "Pluck", "Trance", "Hook" }; return a; }
const juce::StringArray& ToplineProcessor::keyNames() {
    static const juce::StringArray a = [] {
        juce::StringArray s { "Auto" };
        for (int m = 0; m < 2; ++m) for (int t = 0; t < 12; ++t) s.add(juce::String(melody::tonicName(t, m == 0)) + (m == 0 ? " minor" : " major"));
        return s;
    }();
    return a;
}
const juce::StringArray& ToplineProcessor::chordNames() {
    static const juce::StringArray a = [] {
        juce::StringArray s { "From input" };
        for (auto& p : kProgressions) s.add(juce::String(p[0]) + "  " + juce::String(p[1]) + "  " + juce::String(p[2]) + "  " + juce::String(p[3]));
        return s;
    }();
    return a;
}
juce::String ToplineProcessor::describe(const melody::Key& k) { return juce::String(melody::tonicName(k.tonic, k.minor)) + (k.minor ? " minor" : " major"); }
juce::String ToplineProcessor::describe(const std::vector<melody::Chord>& chords, const melody::Key& k) {
    size_t n = chords.size();
    if (n == 8 && std::equal(chords.begin(), chords.begin() + 4, chords.begin() + 4, [](auto& a, auto& b) { return a.mask == b.mask && a.root == b.root; })) n = 4;
    juce::StringArray s;
    for (size_t i = 0; i < n; ++i) s.add(melody::chordName(chords[i], k));
    return s.joinIntoString("  ");
}

// Parameter IDs are for ever: sessions and automation are saved by them. Add new ones, never rename or reorder choices.
juce::AudioProcessorValueTreeState::ParameterLayout ToplineProcessor::layout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout out;
    out.add(std::make_unique<AudioParameterChoice>(ParameterID { "style", 1 }, "Style", styleNames(), 0));
    out.add(std::make_unique<AudioParameterFloat>(ParameterID { "density", 1 }, "Density", NormalisableRange<float> { 0, 1 }, 0.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(roundToInt(v * 100)) + "%"; })));
    out.add(std::make_unique<AudioParameterChoice>(ParameterID { "key", 1 }, "Key", keyNames(), 0));
    out.add(std::make_unique<AudioParameterChoice>(ParameterID { "chords", 1 }, "Chords", chordNames(), 0));
    out.add(std::make_unique<AudioParameterChoice>(ParameterID { "octave", 1 }, "Octave", StringArray { "-2", "-1", "0", "+1", "+2" }, 2));
    out.add(std::make_unique<AudioParameterBool>(ParameterID { "play", 1 }, "Play with host", true));
    out.add(std::make_unique<AudioParameterBool>(ParameterID { "sound", 1 }, "Built-in sound", true));
    out.add(std::make_unique<AudioParameterFloat>(ParameterID { "level", 1 }, "Level", NormalisableRange<float> { -36, 0, 0.1f }, -12.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB"; })));
    out.add(std::make_unique<AudioParameterFloat>(ParameterID { "variation", 1 }, "Variation", NormalisableRange<float> { 0, 1 }, 0.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(roundToInt(v * 100)) + "%"; })));
    return out;
}

ToplineProcessor::ToplineProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo())),
      apvts(*this, nullptr, "Topline", layout()),
      style(apvts.getRawParameterValue("style")), density(apvts.getRawParameterValue("density")),
      key(apvts.getRawParameterValue("key")), chords(apvts.getRawParameterValue("chords")),
      octave(apvts.getRawParameterValue("octave")), play(apvts.getRawParameterValue("play")),
      sound(apvts.getRawParameterValue("sound")), level(apvts.getRawParameterValue("level")),
      variation(apvts.getRawParameterValue("variation")) {
    nextSeed = 1 + (juce::Time::currentTimeMillis() & 0x3fffffff);
    taste.refresh();
    startTimerHz(5);
}

void ToplineProcessor::prepareToPlay(double sampleRate, int) {
    engine.prepare(sampleRate); player.reset(); captureExpected = -1e18; previewBeat = 0; wasPlaying = false;
}

bool ToplineProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainInputChannelSet().isDisabled();
}

void ToplineProcessor::pushHeard(const Heard& h) {
    const auto scope = heardFifo.write(1);
    if (scope.blockSize1 > 0) heardData[(size_t) scope.startIndex1] = h;
    else if (scope.blockSize2 > 0) heardData[(size_t) scope.startIndex2] = h;
}

void ToplineProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || total == 0) { midi.clear(); return; }
    buffer.clear();
    const double rate = getSampleRate();

    double bpm = 120, ppq = 0; bool playing = false;
    if (auto* head = getPlayHead())
        if (auto p = head->getPosition()) {
            if (auto b = p->getBpm(); b && *b > 0) bpm = *b;
            if (auto q = p->getPpqPosition(); q && p->getIsPlaying()) { ppq = *q; playing = true; }
        }
    lastBpm = bpm;
    const double beatStep = bpm / 60.0 / rate;

    // The chords played in are only worth anything with a song position, so they are kept while the host plays.
    if (playing) {
        if (std::abs(ppq - captureExpected) > 0.02 && wasPlaying) pushHeard({ ppq, 0, 3 });
        for (const auto e : midi) {
            const auto m = e.getMessage(); const double at = ppq + juce::jlimit(0, total, e.samplePosition) * beatStep;
            if (m.isNoteOn()) pushHeard({ at, m.getNoteNumber(), 1 });
            else if (m.isNoteOff()) pushHeard({ at, m.getNoteNumber(), 0 });
            else if (m.isAllNotesOff() || m.isAllSoundOff()) pushHeard({ at, 0, 2 });
        }
        captureExpected = ppq + total * beatStep; lastBeat = captureExpected;
    } else if (wasPlaying) pushHeard({ captureExpected, 0, 2 });
    wasPlaying = playing;
    midi.clear();                                       // what comes in is for listening to, not for passing on

    bool changed = false;
    if (pendingVersion.load() != liveVersion) {
        const juce::SpinLock::ScopedTryLockType lock(patternLock);
        if (lock.isLocked()) { live = pending; liveVersion = pendingVersion.load(); changed = true; }
    }

    // The host's position wins. Stopped, Preview runs the loop from its start on a clock of its own.
    const bool previewNow = !playing && preview.load();
    if (!previewNow) previewBeat = 0;
    const bool run = playing ? play->load() > 0.5f : previewNow;
    const double beat = playing ? ppq : previewBeat;
    NoteEvent events[Player::kMaxEvents];
    const int count = player.process(live, run, changed, beat, bpm, rate, total, (juce::roundToInt(octave->load()) - 2) * 12, events);
    if (previewNow) previewBeat += total * beatStep;
    shown = run && live.count > 0 ? beat - std::floor(beat / kLoopBeats) * kLoopBeats : -1.0;

    const Settings s { 0.62f, 0.15f, 0.0f, sound->load() > 0.5f ? juce::Decibels::decibelsToGain(level->load()) : 0.0f };
    int done = 0;
    auto runTo = [&](int end) {
        if (end <= done) return;
        engine.process(buffer.getWritePointer(0) + done, buffer.getWritePointer(1) + done, end - done, s, {}); done = end;
    };
    for (int i = 0; i < count; ++i) {
        const auto& e = events[i]; runTo(e.sample);
        if (e.on) { engine.noteOn(e.pitch, (float) e.vel / 127.0f); midi.addEvent(juce::MidiMessage::noteOn(1, e.pitch, (juce::uint8) e.vel), e.sample); }
        else { engine.noteOff(e.pitch); midi.addEvent(juce::MidiMessage::noteOff(1, e.pitch), e.sample); }
    }
    runTo(total);
}

void ToplineProcessor::setValue(const juce::String& id, float plain) {
    if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(plain));
}

void ToplineProcessor::drainHeard() {
    const juce::ScopedLock lock(historyLock);
    const auto scope = heardFifo.read(heardFifo.getNumReady());
    auto apply = [this](const Heard& h) {
        if (h.kind == 1) capture.noteOn(h.pitch, h.beat); else if (h.kind == 0) capture.noteOff(h.pitch, h.beat);
        else if (h.kind == 2) capture.allOff(h.beat); else capture.jumped();
    };
    for (int i = 0; i < scope.blockSize1; ++i) apply(heardData[(size_t) (scope.startIndex1 + i)]);
    for (int i = 0; i < scope.blockSize2; ++i) apply(heardData[(size_t) (scope.startIndex2 + i)]);
}

void ToplineProcessor::feedHeardNotes(const std::vector<melody::TimedNote>& notes) {
    const juce::ScopedLock lock(historyLock);
    for (auto& n : notes) { capture.noteOn(n.pitch, n.start); capture.noteOff(n.pitch, n.start + n.len); }
}
void ToplineProcessor::clearHeard() { const juce::ScopedLock lock(historyLock); capture.clear(); }

MelodyContext ToplineProcessor::context() const {
    auto& self = const_cast<ToplineProcessor&>(*this);
    self.drainHeard();
    std::vector<melody::TimedNote> notes;
    {
        const juce::ScopedLock lock(historyLock);
        HeardNote heard[Capture::kSize];
        const int n = capture.snapshot(heard, lastBeat.load());
        for (int i = 0; i < n; ++i) notes.push_back({ heard[i].start, heard[i].len, heard[i].pitch });
    }
    const auto found = melody::detectLoop(notes);
    MelodyContext c; c.heard = found.any;
    if (found.any) {
        c.inputHits.assign((size_t) melody::kTotalSteps, 0);
        bool half[2] = { false, false };
        for (auto& n : notes) {
            const long at = std::lround(n.start * 4.0); const int s = (int) (((at % melody::kTotalSteps) + melody::kTotalSteps) % melody::kTotalSteps);
            c.inputHits[(size_t) s] = 1; half[s / 64] = true;
        }
        // A four-bar part heard once says what the other four bars will be.
        for (int h = 0; h < 2; ++h) if (!half[h] && half[1 - h]) for (int i = 0; i < 64; ++i) c.inputHits[(size_t) (h * 64 + i)] = c.inputHits[(size_t) ((1 - h) * 64 + i)];
    }
    const int keyIndex = juce::roundToInt(key->load()), chordIndex = juce::roundToInt(chords->load());
    if (keyIndex > 0) c.key = { (keyIndex - 1) % 12, keyIndex <= 12 };
    else if (found.any) { c.key = found.keys.front().key; c.keyHeard = true; }
    else c.key = { 9, true };
    if (chordIndex > 0) c.chords = progression(c.key, chordIndex - 1);
    else if (found.any) { c.chords = found.chords; c.chordsHeard = true; }
    else c.chords = progression(c.key, 0);
    return c;
}

void ToplineProcessor::setBarKept(int bar, bool kept) {
    if (!juce::isPositiveAndBelow(bar, 8)) return;
    const int bit = 1 << bar, now = locks.load();
    locks = kept ? (now | bit) : (now & ~bit); ++changes;
}

void ToplineProcessor::write(Write how) {
    const auto ctx = context();
    const bool sameSeed = how == Write::SameIdea;
    melody::Params p; p.key = ctx.key; p.chords = ctx.chords; p.inputHits = ctx.inputHits;
    p.style = (melody::Style) juce::jlimit(0, 3, juce::roundToInt(style->load()));
    p.density = density->load(); p.variation = variation->load(); p.candidates = 300;
    MelodyEntry e; e.key = ctx.key; e.chords = ctx.chords; e.style = (int) p.style;
    e.id = 1 + (juce::Random::getSystemRandom().nextInt64() & 0x3fffffffffffffffLL);
    {
        const juce::ScopedLock lock(historyLock);
        taste.refresh(); if (useTaste.load()) p.taste = taste.taste();
        const bool have = juce::isPositiveAndBelow(current, (int) history.size());
        if (sameSeed && have) e.seed = history[(size_t) current].seed;
        else e.seed = nextSeed++;
        if (have && (locks.load() != 0 || how == Write::Notes || how == Write::Rhythm)) {
            const auto& from = history[(size_t) current].pattern;
            for (int i = 0; i < from.count; ++i) p.keep.notes.push_back({ from.notes[i].step, from.notes[i].len, from.notes[i].pitch, from.notes[i].vel });
            p.keep.lockBars = (unsigned) locks.load() & 0xffu; p.keep.rhythm = how == Write::Notes; p.keep.contour = how == Write::Rhythm;
        }
    }
    p.seed = (uint64_t) e.seed;
    const auto m = melody::generate(p);
    for (auto& n : m.notes) {
        if (e.pattern.count >= kMaxNotes) break;
        e.pattern.notes[e.pattern.count++] = { (int16_t) n.step, (int16_t) n.len, (uint8_t) n.pitch, (uint8_t) n.vel };
    }
    {
        const juce::ScopedLock lock(historyLock);
        if ((int) history.size() >= kMaxHistory) history.erase(history.begin());
        history.push_back(std::move(e)); current = (int) history.size() - 1;
        sendPattern();
    }
}

juce::String ToplineProcessor::rate(int value) {
    const juce::ScopedLock lock(historyLock);
    if (!juce::isPositiveAndBelow(current, (int) history.size())) return {};
    auto& e = history[(size_t) current];
    e.rating = e.rating == value ? 0 : juce::jlimit(-1, 1, value);
    TasteStore::Record r; r.id = e.id; r.style = e.style; r.key = e.key; r.chords = e.chords;
    for (int i = 0; i < e.pattern.count; ++i) r.notes.push_back({ e.pattern.notes[i].step, e.pattern.notes[i].len, e.pattern.notes[i].pitch, e.pattern.notes[i].vel });
    ++changes; return taste.rate(r, e.rating);
}
int ToplineProcessor::rating() const { const juce::ScopedLock lock(historyLock); return juce::isPositiveAndBelow(current, (int) history.size()) ? history[(size_t) current].rating : 0; }
TasteStatus ToplineProcessor::tasteStatus() const {
    const juce::ScopedLock lock(historyLock); const auto& t = taste.taste();
    return { t.rated, t.liked, t.strength > 0, t.strength > 0 && useTaste.load() };
}
juce::String ToplineProcessor::forgetTaste() {
    const juce::ScopedLock lock(historyLock);
    for (auto& e : history) e.rating = 0;
    ++changes; return taste.forget();
}

void ToplineProcessor::step(int direction) {
    const juce::ScopedLock lock(historyLock);
    if (history.empty()) return;
    const int to = juce::jlimit(0, (int) history.size() - 1, current + direction);
    if (to == current) return;
    current = to; sendPattern();
}

void ToplineProcessor::sendPattern() {
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        pending = juce::isPositiveAndBelow(current, (int) history.size()) ? history[(size_t) current].pattern : Pattern {};
        ++pendingVersion;
    }
    ++changes;
}

int ToplineProcessor::numMelodies() const { const juce::ScopedLock lock(historyLock); return (int) history.size(); }
int ToplineProcessor::currentIndex() const { const juce::ScopedLock lock(historyLock); return current; }
bool ToplineProcessor::currentMelody(MelodyEntry& out) const {
    const juce::ScopedLock lock(historyLock);
    if (!juce::isPositiveAndBelow(current, (int) history.size())) return false;
    out = history[(size_t) current]; return true;
}

juce::File ToplineProcessor::writeMidiFile(juce::String& error) const {
    MelodyEntry e;
    if (!currentMelody(e)) { error = "There is no melody to drag yet."; return {}; }
    const int shift = (juce::roundToInt(octave->load()) - 2) * 12;
    melody::MidiFile f; f.ppq = 480; f.bpm = lastBpm.load(); f.lengthTicks = kLoopBeats * 480;
    melody::MidiTrack t; t.name = "Topline";
    for (int i = 0; i < e.pattern.count; ++i) {
        const auto& n = e.pattern.notes[i];
        t.notes.push_back({ n.step * 120, n.len * 120 - 10, juce::jlimit(0, 127, (int) n.pitch + shift), n.vel, 0 });
    }
    f.tracks.push_back(t);
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Topline");
    if (!dir.createDirectory()) { error = "Could not make a folder for the MIDI file in " + dir.getParentDirectory().getFullPathName(); return {}; }
    const auto name = "Topline " + juce::String(melody::keyName(e.key)) + " " + styleNames()[juce::jlimit(0, 3, e.style)].toLowerCase() + " " + juce::String(e.seed % 100000) + ".mid";
    const auto file = dir.getChildFile(name);
    if (!melody::writeMidi(file.getFullPathName().toStdString(), f)) { error = "Could not write " + file.getFullPathName(); return {}; }
    return file;
}

void ToplineProcessor::getStateInformation(juce::MemoryBlock& out) {
    auto state = apvts.copyState();
    state.setProperty("version", 1, nullptr); state.setProperty("editorWidth", editorWidth.load(), nullptr);
    state.setProperty("keptBars", locks.load(), nullptr); state.setProperty("useTaste", useTaste.load(), nullptr);
    juce::ValueTree list("melodies");
    {
        const juce::ScopedLock lock(historyLock);
        list.setProperty("current", current, nullptr); list.setProperty("nextSeed", nextSeed, nullptr);
        for (auto& e : history) {
            juce::ValueTree m("melody");
            m.setProperty("seed", e.seed, nullptr); m.setProperty("style", e.style, nullptr); m.setProperty("id", e.id, nullptr); m.setProperty("rating", e.rating, nullptr);
            m.setProperty("tonic", e.key.tonic, nullptr); m.setProperty("minor", e.key.minor, nullptr);
            juce::StringArray cs, ns;
            for (auto& c : e.chords) cs.add(juce::String(c.root) + ":" + juce::String((int) c.mask) + ":" + juce::String((int) c.minor) + ":" + juce::String((int) c.dim));
            for (int i = 0; i < e.pattern.count; ++i) { const auto& n = e.pattern.notes[i]; ns.add(juce::String(n.step) + ":" + juce::String(n.len) + ":" + juce::String((int) n.pitch) + ":" + juce::String((int) n.vel)); }
            m.setProperty("chords", cs.joinIntoString(","), nullptr); m.setProperty("notes", ns.joinIntoString(","), nullptr);
            list.appendChild(m, nullptr);
        }
    }
    state.appendChild(list, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, out);
}

void ToplineProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (!xml || !xml->hasTagName(apvts.state.getType())) return;        // damaged or someone else's: change nothing
    auto state = juce::ValueTree::fromXml(*xml);
    editorWidth = juce::jlimit(570, 1520, (int) state.getProperty("editorWidth", 760));
    locks = (int) state.getProperty("keptBars", 0) & 0xff; useTaste = (bool) state.getProperty("useTaste", true);
    const auto list = state.getChildWithName("melodies");
    std::vector<MelodyEntry> loaded;
    for (int i = 0; i < list.getNumChildren() && (int) loaded.size() < kMaxHistory; ++i) {
        const auto m = list.getChild(i);
        MelodyEntry e; e.seed = (juce::int64) m.getProperty("seed", 0); e.style = juce::jlimit(0, 3, (int) m.getProperty("style", 0));
        e.id = (juce::int64) m.getProperty("id", 0); e.rating = juce::jlimit(-1, 1, (int) m.getProperty("rating", 0));
        if (e.id <= 0) e.id = 1 + (juce::Random::getSystemRandom().nextInt64() & 0x3fffffffffffffffLL);   // saved before ratings existed
        e.key = { juce::jlimit(0, 11, (int) m.getProperty("tonic", 9)), (bool) m.getProperty("minor", true) };
        bool good = true;
        for (auto& c : juce::StringArray::fromTokens(m.getProperty("chords", "").toString(), ",", "")) {
            const auto f = juce::StringArray::fromTokens(c, ":", "");
            if (f.size() != 4 || e.chords.size() >= 16) { good = false; break; }
            melody::Chord ch; ch.root = juce::jlimit(0, 11, f[0].getIntValue()); ch.mask = (uint16_t) (f[1].getIntValue() & 0xfff);
            ch.minor = f[2].getIntValue() != 0; ch.dim = f[3].getIntValue() != 0; e.chords.push_back(ch);
        }
        int lastEnd = 0;
        for (auto& n : juce::StringArray::fromTokens(m.getProperty("notes", "").toString(), ",", "")) {
            const auto f = juce::StringArray::fromTokens(n, ":", "");
            if (f.size() != 4 || e.pattern.count >= kMaxNotes) { good = false; break; }
            const int st = f[0].getIntValue(), len = f[1].getIntValue(), pitch = f[2].getIntValue(), vel = f[3].getIntValue();
            if (st < lastEnd || len < 1 || st + len > kLoopBeats * 4 || pitch < 0 || pitch > 127 || vel < 1 || vel > 127) { good = false; break; }
            lastEnd = st + len;
            e.pattern.notes[e.pattern.count++] = { (int16_t) st, (int16_t) len, (uint8_t) pitch, (uint8_t) vel };
        }
        if (good && !e.chords.empty() && e.pattern.count > 0) loaded.push_back(std::move(e));
    }
    state.removeChild(state.getChildWithName("melodies"), nullptr);
    apvts.replaceState(state);
    const juce::ScopedLock lock(historyLock);
    history = std::move(loaded);
    current = history.empty() ? -1 : juce::jlimit(0, (int) history.size() - 1, (int) list.getProperty("current", 0));
    nextSeed = juce::jmax(nextSeed, (juce::int64) list.getProperty("nextSeed", 1));
    sendPattern();
}

juce::AudioProcessorEditor* ToplineProcessor::createEditor() { return new ToplineEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ToplineProcessor(); }
