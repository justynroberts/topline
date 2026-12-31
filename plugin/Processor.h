// MIT License - Copyright (c) fintonlabs.com
#pragma once
#include "Engine.h"
#include "Player.h"
#include "melody_engine.h"
#include "Taste.h"
#include <juce_audio_utils/juce_audio_utils.h>

// One written melody, with what it was written for. Sessions save the notes themselves,
// so a later version of the engine cannot change a melody someone kept.
struct MelodyEntry {
    topline::Pattern pattern;
    melody::Key key;
    std::vector<melody::Chord> chords;
    int style = 0;
    juce::int64 seed = 0;
    juce::int64 id = 0;        // what its rating is filed under
    int rating = 0;            // 1 kept, -1 skipped, 0 not rated
};

struct TasteStatus { int rated = 0, liked = 0; bool enough = false, inUse = false; };

// The key and chords the next melody will be written for, and where they came from.
struct MelodyContext {
    melody::Key key;
    std::vector<melody::Chord> chords;
    bool heard = false;        // a chord track has been played in
    bool keyHeard = false, chordsHeard = false;
    std::vector<uint8_t> inputHits;   // where the chords played in start their notes, per 16th of the loop; empty when unknown
};

class ToplineProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    static constexpr int kMaxHistory = 32;
    static const juce::StringArray& styleNames();
    static const juce::StringArray& keyNames();      // "Auto", then 12 minor, then 12 major
    static const juce::StringArray& chordNames();    // "From input", then the built-in progressions
    static juce::String describe(const melody::Key&);
    static juce::String describe(const std::vector<melody::Chord>&, const melody::Key&);

    ToplineProcessor();
    ~ToplineProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); player.reset(); }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Topline"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    float value(const juce::String& id) const { return apvts.getRawParameterValue(id)->load(); }
    void setValue(const juce::String& id, float plain);

    // Melodies. All of these are safe from any thread but the audio thread.
    // Bars marked as kept come back note for note from the current melody in all four.
    void generate() { write(Write::Fresh); }      // writes a new melody for the current key and chords
    void rewrite() { write(Write::SameIdea); }    // the same idea again with the settings as they are now
    void newNotes() { write(Write::Notes); }      // the current melody's rhythm with new notes
    void newRhythm() { write(Write::Rhythm); }    // the current melody's tune on a new rhythm
    void setBarKept(int bar, bool kept);          // bar 0 to 7
    int keptBars() const { return locks.load(); } // one bit per bar
    void step(int direction);                     // earlier or later melody
    int numMelodies() const;
    int currentIndex() const;
    bool currentMelody(MelodyEntry&) const;       // false when there is none yet
    MelodyContext context() const;
    juce::File writeMidiFile(juce::String& error) const; // the current melody, for dragging into a track
    void feedHeardNotes(const std::vector<melody::TimedNote>&); // tests: as if a chord track had been played in
    void clearHeard();

    // Ratings teach the chooser. They are the user's, not the project's: one file for every instance.
    juce::String rate(int value);                 // the current melody: 1 kept, -1 skipped; the same again takes it back. Returns why it could not be saved, if so.
    int rating() const;
    TasteStatus tasteStatus() const;
    void setUseTaste(bool on) { useTaste = on; ++changes; }
    bool usesTaste() const { return useTaste.load(); }
    juce::String forgetTaste();                   // every rating, here and in the file

    void setPreview(bool on) { preview = on; }
    bool previewing() const { return preview.load(); }
    double shownBeat() const { return shown.load(); }     // position in the loop, or below zero when silent
    int revision() const { return changes.load(); }       // goes up whenever the melody list changes

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<int> editorWidth { 760 };

private:
    struct Heard { double beat; int pitch; int kind; };   // kind: 0 off, 1 on, 2 all off, 3 the position jumped
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void timerCallback() override { drainHeard(); }
    void drainHeard();
    void pushHeard(const Heard&);
    void sendPattern();                                   // hands the current melody to the audio thread

    topline::Engine engine;
    topline::Player player;
    std::atomic<float> *style, *density, *key, *chords, *octave, *play, *sound, *level, *variation;
    enum class Write { Fresh, SameIdea, Notes, Rhythm };
    void write(Write);
    std::atomic<int> locks { 0 };
    TasteStore taste;                                     // message thread, guarded by historyLock
    std::atomic<bool> useTaste { true };

    topline::Pattern live, pending;                       // live belongs to the audio thread
    juce::SpinLock patternLock;
    std::atomic<int> pendingVersion { 0 };
    int liveVersion = 0;

    juce::AbstractFifo heardFifo { 1024 };
    std::array<Heard, 1024> heardData {};
    topline::Capture capture;                             // guarded by historyLock
    std::atomic<double> lastBeat { 0 };
    double captureExpected = -1e18, previewBeat = 0;
    bool wasPlaying = false;

    juce::CriticalSection historyLock;
    std::vector<MelodyEntry> history;
    int current = -1;
    juce::int64 nextSeed = 1;

    std::atomic<bool> preview { false };
    std::atomic<double> shown { -1.0 };
    std::atomic<int> changes { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToplineProcessor)
};
