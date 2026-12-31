// MIT License - Copyright (c) fintonlabs.com
// Laid out once at a fixed size and scaled as a whole. See DESIGN.md.
#pragma once
#include "Processor.h"

class ToplineLook : public juce::LookAndFeel_V4 {
public:
    ToplineLook();
    juce::Font font(float size, bool strong = false) const;
    juce::Font getLabelFont(juce::Label&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getTextButtonFont(juce::TextButton&, int) override;
    int getSliderThumbRadius(juce::Slider&) override { return 6; }
    void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
private:
    juce::Typeface::Ptr regular, strong;
};

// The melody as a piano roll. A new melody arrives in a short sweep from the left: a note that only
// changed pitch slides to its new place, a new one fades in, one that is the same stays put.
// While it plays, the note under the playhead lights up.
class RollView : public juce::Component {
public:
    static constexpr float kTop = 24;                // the strip the chord names sit in
    void paint(juce::Graphics&) override;
    void set(const MelodyEntry* entry, int keptBars, bool animate);
    void setBeat(double beat, bool smooth);          // also keeps the arrival sweep moving
    void settle() { frozenMs = 1e9; repaint(); }     // tests and pictures: show the melody as it ends up
    void freezeAt(double ms) { frozenMs = ms; repaint(); }
    bool arriving() const;
    bool hasMelody = false;
private:
    double elapsed() const;
    MelodyEntry melody; topline::Pattern before; bool hadBefore = false;
    int kept = 0; double beat = -1, changedAt = -1e12, frozenMs = -1; bool smoothHead = true;
};

// A bar's chord name, at the top of the roll. Pressed, that bar is kept when the next melody is written.
class BarButton : public juce::Button {
public:
    BarButton() : juce::Button({}) { setClickingTogglesState(true); }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void show(const juce::String& chordName, bool nowPlaying) { if (chordName != chord || nowPlaying != playing) { chord = chordName; playing = nowPlaying; repaint(); } }
private:
    juce::String chord; bool playing = false;
};

// Dragged from here, the melody lands in a track as a MIDI clip.
class DragHandle : public juce::Component, public juce::SettableTooltipClient {
public:
    DragHandle() { setWantsKeyboardFocus(true); setMouseCursor(juce::MouseCursor::DraggingHandCursor); }
    void paint(juce::Graphics&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { dragging = false; }
    bool keyPressed(const juce::KeyPress&) override;     // Return shows the file, for those not using a mouse
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    std::function<juce::File()> makeFile;
    bool enabled = false;
private:
    bool dragging = false;
};

// Density across, variation up. Letting go rewrites the melody with the new settings.
class XYPad : public juce::Component {
public:
    XYPad(juce::RangedAudioParameter& xParam, juce::RangedAudioParameter& yParam);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent& e) override { moveTo(e.position); }
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override { set(0.5f, 0.5f, true); }
    bool keyPressed(const juce::KeyPress&) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    void set(float x, float y, bool finished);   // 0 to 1 each; finished calls onChange, as letting go does
    void sync();                                 // follow the parameters when the host moves them
    std::function<void()> onChange;
private:
    void moveTo(juce::Point<float>);
    juce::RangedAudioParameter &px, &py; float shownX = -1, shownY = -1; bool dragging = false;
};

class Content : public juce::Component, public juce::DragAndDropContainer, private juce::Timer {
public:
    static constexpr int kWidth = 760, kHeight = 540;
    explicit Content(ToplineProcessor&);
    ~Content() override { setLookAndFeel(nullptr); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();                                  // what the timer does, for tests

    juce::ComboBox style, key, chords, octave;
    juce::Slider level;
    XYPad pad;
    juce::ToggleButton play { "Play with host" }, sound { "Built-in sound" };
    juce::TextButton generate { "Generate" }, newNotes { "New notes" }, newRhythm { "New rhythm" }, previous { "<" }, next { ">" }, preview { "Preview" }, keep { "Keep" }, skip { "Skip" }, info { "i" };
    RollView roll;
    BarButton bars[8];
    DragHandle drag;
    juce::String contextLine, countLine, message, levelText, tasteLine;
    juce::StringArray shownChords;
private:
    void timerCallback() override { refresh(); }
    void showAbout();
    void wrote();                                    // after any button that writes a melody
    bool everyBarKept();                             // says so, when there is nothing Generate could change
    ToplineProcessor& proc; ToplineLook look;
    juce::TooltipWindow tips { this, 700 };
    using Apvts = juce::AudioProcessorValueTreeState;
    std::unique_ptr<Apvts::ComboBoxAttachment> styleLink, keyLink, chordsLink, octaveLink;
    std::unique_ptr<Apvts::SliderAttachment> levelLink;
    std::unique_ptr<Apvts::ButtonAttachment> playLink, soundLink;
    int seenRevision = -1, tick = 0; bool reduceMotion = false, wasPreviewing = false, usingTaste = true;
};

class ToplineEditor : public juce::AudioProcessorEditor {
public:
    explicit ToplineEditor(ToplineProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    Content content;
private:
    ToplineProcessor& proc;
};
