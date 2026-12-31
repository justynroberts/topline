// MIT License - Copyright (c) fintonlabs.com
#include "Editor.h"
#include "BinaryData.h"
using namespace juce;

#if JUCE_MAC
bool systemReducesMotion();
#else
static bool systemReducesMotion() { return false; }
#endif

namespace {
const Colour kGround { 0xff0f0f0f }, kRaised { 0xff1a1a1a }, kLine { 0xff303030 }, kFaint { 0xff222222 }, kText { 0xfff5f5f5 },
             kSoft { 0xffa8a8a8 }, kAccent { 0xff00d4aa }, kHead { 0xffff6b9d };
Font fontOf(Component& c, float size, bool strong = false) {
    if (auto* l = dynamic_cast<ToplineLook*>(&c.getLookAndFeel())) return l->font(size, strong);
    return Font(FontOptions(size));
}
}

ToplineLook::ToplineLook() {
    regular = Typeface::createSystemTypefaceFor(BinaryData::BarlowRegular_ttf, (size_t) BinaryData::BarlowRegular_ttfSize);
    strong = Typeface::createSystemTypefaceFor(BinaryData::BarlowSemiBold_ttf, (size_t) BinaryData::BarlowSemiBold_ttfSize);
    setColour(PopupMenu::backgroundColourId, kRaised); setColour(PopupMenu::textColourId, kText);
    setColour(PopupMenu::highlightedBackgroundColourId, kLine); setColour(PopupMenu::highlightedTextColourId, kText);
    setColour(PopupMenu::headerTextColourId, kSoft);
    setColour(ComboBox::backgroundColourId, kRaised); setColour(ComboBox::textColourId, kText); setColour(ComboBox::outlineColourId, kLine);
    setColour(ComboBox::focusedOutlineColourId, kText); setColour(ComboBox::arrowColourId, kSoft);
    setColour(TextButton::buttonColourId, kRaised); setColour(TextButton::textColourOffId, kText); setColour(TextButton::textColourOnId, kText);
    setColour(ToggleButton::textColourId, kText);
    setColour(Slider::textBoxTextColourId, kText); setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour(Label::textColourId, kText);
}

Font ToplineLook::font(float size, bool bold) const { return Font(FontOptions(bold ? strong : regular).withHeight(size)); }
Font ToplineLook::getLabelFont(Label&) { return font(14); }
Font ToplineLook::getComboBoxFont(ComboBox&) { return font(15); }
Font ToplineLook::getPopupMenuFont() { return font(15); }
Font ToplineLook::getTextButtonFont(TextButton&, int) { return font(15, true); }

void ToplineLook::drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s) {
    const float cy = (float) y + (float) h * 0.5f, left = (float) x;
    g.setColour(kLine); g.fillRect(left, cy - 1.5f, (float) w, 3.0f);
    g.setColour(kAccent); g.fillRect(left, cy - 1.5f, pos - left, 3.0f); g.fillEllipse(pos - 6, cy - 6, 12, 12);
    if (s.hasKeyboardFocus(true)) { g.setColour(kText); g.drawEllipse(pos - 9, cy - 9, 18, 18, 1.5f); }
}

void ToplineLook::drawButtonBackground(Graphics& g, Button& b, const Colour&, bool over, bool down) {
    const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    const bool primary = (bool) b.getProperties()["primary"], on = b.getToggleState();
    auto fill = primary ? kAccent : kRaised;
    if (!b.isEnabled()) fill = primary ? kAccent.withMultipliedSaturation(0.3f).darker(0.5f) : kRaised;
    else if (down) fill = fill.darker(0.2f); else if (over) fill = fill.brighter(primary ? 0.1f : 0.08f);
    g.setColour(fill); g.fillRoundedRectangle(r, 6);
    g.setColour(on ? kAccent : kLine); if (!primary) g.drawRoundedRectangle(r, 6, 1);
    if (b.hasKeyboardFocus(true)) { g.setColour(kText); g.drawRoundedRectangle(r, 6, 1.5f); }
}

void ToplineLook::drawToggleButton(Graphics& g, ToggleButton& b, bool over, bool) {
    const auto box = Rectangle<float>(0.5f, ((float) b.getHeight() - 16) * 0.5f, 16, 16);
    g.setColour(b.getToggleState() ? kAccent : (over ? kLine : kRaised)); g.fillRoundedRectangle(box, 3);
    g.setColour(b.getToggleState() ? kAccent : kLine); g.drawRoundedRectangle(box, 3, 1);
    if (b.getToggleState()) {
        Path tick; tick.startNewSubPath(box.getX() + 4, box.getCentreY()); tick.lineTo(box.getX() + 7, box.getBottom() - 4.5f); tick.lineTo(box.getRight() - 3.5f, box.getY() + 4.5f);
        g.setColour(kGround); g.strokePath(tick, PathStrokeType(2));
    }
    if (b.hasKeyboardFocus(true)) { g.setColour(kText); g.drawRoundedRectangle(box.expanded(2.5f), 4, 1.5f); }
    g.setColour(kText); g.setFont(font(15)); g.drawText(b.getButtonText(), 26, 0, b.getWidth() - 26, b.getHeight(), Justification::centredLeft);
}

void ToplineLook::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& c) {
    const auto r = Rectangle<float>(0.5f, 0.5f, (float) w - 1, (float) h - 1);
    g.setColour(kRaised); g.fillRoundedRectangle(r, 6);
    g.setColour(c.hasKeyboardFocus(true) ? kText : kLine); g.drawRoundedRectangle(r, 6, c.hasKeyboardFocus(true) ? 1.5f : 1.0f);
    Path arrow; const float ax = (float) w - 18, ay = (float) h * 0.5f - 2;
    arrow.startNewSubPath(ax, ay); arrow.lineTo(ax + 4, ay + 4); arrow.lineTo(ax + 8, ay);
    g.setColour(kSoft); g.strokePath(arrow, PathStrokeType(1.5f));
}

// ---------------------------------------------------------------- piano roll
namespace {
const double kSweepMs = 220, kNoteMs = 170;          // the arrival: notes start left to right, each takes kNoteMs
}
double RollView::elapsed() const { return frozenMs >= 0 ? frozenMs : Time::getMillisecondCounterHiRes() - changedAt; }
bool RollView::arriving() const { return hasMelody && elapsed() < kSweepMs + kNoteMs; }

void RollView::set(const MelodyEntry* entry, int keptBars, bool animate) {
    kept = keptBars;
    bool same = hasMelody == (entry != nullptr);
    if (same && entry) {
        same = entry->pattern.count == melody.pattern.count;
        for (int i = 0; same && i < melody.pattern.count; ++i) { const auto &x = melody.pattern.notes[i], &y = entry->pattern.notes[i]; same = x.step == y.step && x.len == y.len && x.pitch == y.pitch; }
    }
    if (!same) {
        hadBefore = hasMelody; if (hasMelody) before = melody.pattern;
        changedAt = animate ? Time::getMillisecondCounterHiRes() : -1e12;
        if (frozenMs >= 0) frozenMs = 1e9;
    }
    hasMelody = entry != nullptr; if (entry) melody = *entry;
    repaint();
}
void RollView::setBeat(double b, bool smooth) {
    smoothHead = smooth;
    const double shownNow = smooth ? b : (b < 0 ? -1.0 : std::floor(b * 4.0));     // with reduced motion it moves a sixteenth at a time
    const double was = smoothHead ? beat : (beat < 0 ? -1.0 : std::floor(beat * 4.0));
    beat = b; if (shownNow != was || arriving()) repaint();
}

void RollView::paint(Graphics& g) {
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    Path shape; shape.addRoundedRectangle(area, 6);
    g.setColour(kRaised); g.fillPath(shape);
    const float top = kTop, w = (float) getWidth(), h = (float) getHeight() - top, barW = w / 8.0f;
    {
        Graphics::ScopedSaveState clip(g); g.reduceClipRegion(shape);
        for (int bar = 0; bar < 8; ++bar) if ((kept >> bar) & 1) { g.setColour(kAccent.withAlpha(0.07f)); g.fillRect((float) bar * barW, top, barW, h); }
        if (!smoothHead && beat >= 0) { g.setColour(kFaint.brighter(0.08f)); g.fillRect(std::floor((float) (beat / 4.0)) * barW, top, barW, h); }
        for (int i = 1; i < 32; ++i) { g.setColour(i % 4 == 0 ? kLine : kFaint); g.fillRect(std::round(w * (float) i / 32.0f), i % 4 == 0 ? 0.0f : top, 1.0f, i % 4 == 0 ? (float) getHeight() : h); }
        g.setColour(kLine); g.fillRect(0.0f, top, w, 1.0f);
    }
    g.setColour(kLine); g.strokePath(shape, PathStrokeType(1));
    if (!hasMelody) {
        g.setColour(kSoft); g.setFont(fontOf(*this, 15)); g.drawText("No melody yet. Generate writes one.", getLocalBounds().withTrimmedTop((int) top), Justification::centred);
        return;
    }
    int lo = 127, hi = 0;
    for (int i = 0; i < melody.pattern.count; ++i) { lo = jmin(lo, (int) melody.pattern.notes[i].pitch); hi = jmax(hi, (int) melody.pattern.notes[i].pitch); }
    lo -= 2; hi += 2; const float rowH = (h - 4) / (float) (hi - lo + 1);
    auto rowY = [&](int pitch) { return top + 2 + (float) (hi - pitch) * rowH; };
    const double ms = elapsed(); const bool sweep = ms < kSweepMs + kNoteMs;
    Graphics::ScopedSaveState clip(g); g.reduceClipRegion(Rectangle<float>(1, top + 1, w - 2, h - 2).toNearestInt());
    for (int i = 0; i < melody.pattern.count; ++i) {
        const auto& n = melody.pattern.notes[i];
        const float x = w * (float) n.step / 128.0f, len = w * (float) n.len / 128.0f;
        float y = rowY(n.pitch), alpha = 1;
        if (sweep) {
            const double t = jlimit(0.0, 1.0, (ms - kSweepMs * n.step / 128.0) / kNoteMs);
            const float ease = (float) (1.0 - std::pow(1.0 - t, 3.0));
            int old = -1;
            for (int k = 0; hadBefore && k < before.count; ++k) if (before.notes[k].step == n.step) { old = before.notes[k].pitch; break; }
            if (old < 0) { alpha = ease; y += 6.0f * (1.0f - ease); }                      // new here: fades in, settling
            else if (old != n.pitch) y = rowY(old) + (y - rowY(old)) * ease;               // same place in time: slides to its new pitch
        }
        float lit = 0;                                                                      // under the playhead, then fading
        if (beat >= 0) {
            const double s = n.step * 0.25, e = s + n.len * 0.25;
            if (beat >= s && beat < e) lit = 1; else if (smoothHead && beat >= e && beat < e + 0.5) lit = (float) (1.0 - (beat - e) / 0.5);
        }
        const float grow = lit * 1.5f;
        g.setColour(kAccent.interpolatedWith(kText, 0.65f * lit).withAlpha(alpha));
        g.fillRoundedRectangle(x + 1, y + 0.5f - grow, jmax(2.0f, len - 1.5f), jmax(2.0f, rowH - 1) + 2 * grow, 1.5f);
    }
    if (smoothHead && beat >= 0) { g.setColour(kHead); g.fillRect(std::round(w * (float) (beat / 32.0)), top, 1.5f, h); }
}

void BarButton::paintButton(Graphics& g, bool over, bool down) {
    const auto r = getLocalBounds().toFloat(); const bool on = getToggleState();
    if (chord.isEmpty()) return;
    if (down || (over && isEnabled())) { g.setColour(kText.withAlpha(down ? 0.08f : 0.04f)); g.fillRect(r.reduced(2, 3)); }
    g.setColour(on || playing ? kText : kSoft); g.setFont(fontOf(*this, 14, on));
    g.drawText(chord, r.withTrimmedLeft(8).withTrimmedRight(on ? 16 : 2), Justification::centredLeft);
    if (on) {                                                                               // a small padlock, and the bar underlined
        const float cx = r.getRight() - 11, cy = r.getCentreY() + 1.5f;
        g.setColour(kAccent); g.fillRoundedRectangle(cx - 4, cy - 2, 8, 6.5f, 1.5f);
        Path hoop; hoop.addCentredArc(cx, cy - 2, 2.5f, 3.0f, 0, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true); g.strokePath(hoop, PathStrokeType(1.4f));
        g.fillRect(r.getX() + 1, r.getBottom() - 2, r.getWidth() - 1, 2.0f);
    }
    if (hasKeyboardFocus(true)) { g.setColour(kText); g.drawRect(r.reduced(1.5f, 2.5f), 1.5f); }
}

// ---------------------------------------------------------------- drag handle
void DragHandle::paint(Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(kRaised); g.fillRoundedRectangle(r, 6);
    Path edge; edge.addRoundedRectangle(r, 6);
    const float dashes[] = { 4, 3 }; Path dashed; PathStrokeType(1).createDashedStroke(dashed, edge, dashes, 2);
    g.setColour(hasKeyboardFocus(true) ? kText : (enabled ? kSoft : kLine)); g.fillPath(dashed);
    g.setColour(enabled ? kText : kSoft.withAlpha(0.5f)); g.setFont(fontOf(*this, 15, true)); g.drawText("Drag MIDI", getLocalBounds(), Justification::centred);
}
void DragHandle::mouseDrag(const MouseEvent& e) {
    if (dragging || !enabled || e.getDistanceFromDragStart() < 5 || !makeFile) return;
    const auto file = makeFile(); if (!file.existsAsFile()) return;
    dragging = true;
    DragAndDropContainer::performExternalDragDropOfFiles({ file.getFullPathName() }, false, this, [this] { dragging = false; });
}
bool DragHandle::keyPressed(const KeyPress& k) {
    if (k != KeyPress::returnKey || !enabled || !makeFile) return false;
    const auto file = makeFile(); if (file.existsAsFile()) file.revealToUser();
    return true;
}

// ---------------------------------------------------------------- density and variation pad
XYPad::XYPad(RangedAudioParameter& xParam, RangedAudioParameter& yParam) : px(xParam), py(yParam) { setWantsKeyboardFocus(true); setMouseCursor(MouseCursor::CrosshairCursor); }
void XYPad::sync() { if (const float x = px.getValue(), y = py.getValue(); x != shownX || y != shownY) { shownX = x; shownY = y; repaint(); } }
void XYPad::set(float x, float y, bool finished) {
    x = jlimit(0.0f, 1.0f, x); y = jlimit(0.0f, 1.0f, y);
    if (!dragging) { px.beginChangeGesture(); py.beginChangeGesture(); }
    px.setValueNotifyingHost(x); py.setValueNotifyingHost(y);
    if (!dragging) { px.endChangeGesture(); py.endChangeGesture(); }
    sync(); if (finished && onChange) onChange();
}
void XYPad::moveTo(Point<float> at) {
    const auto r = getLocalBounds().toFloat().reduced(8);
    set((at.x - r.getX()) / r.getWidth(), 1.0f - (at.y - r.getY()) / r.getHeight(), false);
}
void XYPad::mouseDown(const MouseEvent& e) { px.beginChangeGesture(); py.beginChangeGesture(); dragging = true; moveTo(e.position); }
void XYPad::mouseUp(const MouseEvent&) { if (!dragging) return; dragging = false; px.endChangeGesture(); py.endChangeGesture(); if (onChange) onChange(); }
bool XYPad::keyPressed(const KeyPress& k) {
    const float step = k.getModifiers().isShiftDown() ? 0.01f : 0.05f; float x = px.getValue(), y = py.getValue();
    if (k.isKeyCode(KeyPress::leftKey)) x -= step; else if (k.isKeyCode(KeyPress::rightKey)) x += step;
    else if (k.isKeyCode(KeyPress::upKey)) y += step; else if (k.isKeyCode(KeyPress::downKey)) y -= step; else return false;
    set(x, y, true); return true;
}
void XYPad::paint(Graphics& g) {
    const auto all = getLocalBounds().toFloat().reduced(0.5f), r = getLocalBounds().toFloat().reduced(8);
    g.setColour(kRaised); g.fillRoundedRectangle(all, 6);
    g.setColour(kFaint.brighter(0.05f)); g.fillRect(r.getCentreX(), r.getY(), 1.0f, r.getHeight()); g.fillRect(r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
    g.setColour(hasKeyboardFocus(true) ? kText : kLine); g.drawRoundedRectangle(all, 6, hasKeyboardFocus(true) ? 1.5f : 1.0f);
    const float x = r.getX() + px.getValue() * r.getWidth(), y = r.getBottom() - py.getValue() * r.getHeight();
    g.setColour(kLine.brighter(0.25f)); g.fillRect(x, r.getY(), 1.0f, r.getHeight()); g.fillRect(r.getX(), y, r.getWidth(), 1.0f);
    g.setColour(kSoft); g.setFont(fontOf(*this, 14));
    g.drawText("Density", getLocalBounds().reduced(10, 6), Justification::bottomRight);
    g.drawText("Variation", getLocalBounds().reduced(10, 6), Justification::topLeft);
    g.setColour(kAccent); g.fillEllipse(x - 7, y - 7, 14, 14);
    g.setColour(kGround); g.drawEllipse(x - 7, y - 7, 14, 14, 1.5f);
}

// ---------------------------------------------------------------- window
namespace {
// The mark: three notes climbing, the top one held. Same shapes as assets/logo.svg, on a 28 unit square.
void drawMark(Graphics& g, Rectangle<float> box) {
    const float u = box.getWidth() / 28.0f; auto note = [&](float x, float y, float w) { g.fillRoundedRectangle(box.getX() + x * u, box.getY() + y * u, w * u, 6 * u, 1.5f * u); };
    g.setColour(kText); note(0, 19, 8); note(9, 11, 8);
    g.setColour(kAccent); note(18, 3, 10);
}
}

Content::Content(ToplineProcessor& p) : pad(*p.apvts.getParameter("density"), *p.apvts.getParameter("variation")), proc(p) {
    setLookAndFeel(&look); tips.setLookAndFeel(&look); usingTaste = p.usesTaste();
    reduceMotion = systemReducesMotion();
    style.addItemList(ToplineProcessor::styleNames(), 1); key.addItemList(ToplineProcessor::keyNames(), 1);
    chords.addItemList(ToplineProcessor::chordNames(), 1); octave.addItemList({ "-2", "-1", "0", "+1", "+2" }, 1);
    styleLink = std::make_unique<Apvts::ComboBoxAttachment>(p.apvts, "style", style); keyLink = std::make_unique<Apvts::ComboBoxAttachment>(p.apvts, "key", key);
    chordsLink = std::make_unique<Apvts::ComboBoxAttachment>(p.apvts, "chords", chords); octaveLink = std::make_unique<Apvts::ComboBoxAttachment>(p.apvts, "octave", octave);
    level.setSliderStyle(Slider::LinearHorizontal); level.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
    levelLink = std::make_unique<Apvts::SliderAttachment>(p.apvts, "level", level);
    level.setDoubleClickReturnValue(true, -12.0);
    pad.onChange = [this] { if (proc.numMelodies() > 0) { message.clear(); proc.rewrite(); refresh(); } };
    playLink = std::make_unique<Apvts::ButtonAttachment>(p.apvts, "play", play); soundLink = std::make_unique<Apvts::ButtonAttachment>(p.apvts, "sound", sound);

    style.setTitle("Style"); key.setTitle("Key"); chords.setTitle("Chords"); octave.setTitle("Octave"); pad.setTitle("Density across, variation up"); level.setTitle("Level of the built-in sound");
    play.setTitle("Play with host"); sound.setTitle("Built-in sound"); generate.setTitle("Generate a new melody"); previous.setTitle("Earlier melody"); next.setTitle("Later melody");
    newNotes.setTitle("New notes on the same rhythm"); newRhythm.setTitle("The same tune on a new rhythm");
    keep.setTitle("Keep: I like this one"); skip.setTitle("Skip: not this one, write another");
    keep.setTooltip("You like this one. The chooser learns from it."); skip.setTooltip("Not this one. Counts as a miss and writes another.");
    preview.setTitle("Preview the melody"); info.setTitle("About this app"); drag.setTitle("Drag the melody into a track as MIDI"); roll.setTitle("Melody");
    drag.setTooltip("Drag into a track. Return shows the file."); newNotes.setTooltip("Keeps the rhythm and writes new notes."); newRhythm.setTooltip("Keeps the tune and writes a new rhythm.");
    generate.getProperties().set("primary", true); generate.setColour(TextButton::textColourOffId, kGround);
    generate.onClick = [this] { if (everyBarKept()) return; proc.generate(); wrote(); };
    keep.onClick = [this] { message = proc.rate(1); repaint(); refresh(); };
    skip.onClick = [this] { if (everyBarKept()) return; const auto failed = proc.rating() == -1 ? String() : proc.rate(-1); proc.generate(); wrote(); if (failed.isNotEmpty()) { message = failed; repaint(); } };
    newNotes.onClick = [this] { proc.newNotes(); wrote(); }; newRhythm.onClick = [this] { proc.newRhythm(); wrote(); };
    previous.onClick = [this] { proc.step(-1); refresh(); }; next.onClick = [this] { proc.step(1); refresh(); };
    preview.onClick = [this] { proc.setPreview(!proc.previewing()); refresh(); };
    info.onClick = [this] { showAbout(); };
    // Taking a melody into the track says more than any button: it counts as kept.
    drag.makeFile = [this] { String error; const auto f = proc.writeMidiFile(error); if (error.isEmpty() && proc.rating() == 0) error = proc.rate(1); if (message != error) { message = error; repaint(); } refresh(); return f; };

    addAndMakeVisible(roll); roll.setInterceptsMouseClicks(false, false);
    for (auto* c : std::initializer_list<Component*> { &style, &key, &chords, &octave, &pad, &play, &sound, &level, &generate, &newNotes, &newRhythm, &previous, &next, &skip, &keep, &preview, &drag, &info }) {
        c->setWantsKeyboardFocus(true); addAndMakeVisible(c);
    }
    for (int i = 0; i < 8; ++i) {
        auto& b = bars[i]; b.setTitle("Keep bar " + String(i + 1)); b.setTooltip("Keep this bar when the next melody is written.");
        b.onClick = [this, i] { message.clear(); proc.setBarKept(i, bars[i].getToggleState()); refresh(); };
        addAndMakeVisible(b);
    }
    setSize(kWidth, kHeight); refresh(); startTimerHz(reduceMotion ? 8 : 30);
}

bool Content::everyBarKept() {
    if (proc.numMelodies() == 0 || proc.keptBars() != 0xff) return false;
    message = "Every bar is kept. Click a chord name to free one."; repaint(); return true;
}
void Content::wrote() { if (message.isNotEmpty()) { message.clear(); repaint(); } refresh(); }

void Content::refresh() {
    if (const int rev = proc.revision(); rev != seenRevision) {
        seenRevision = rev;
        MelodyEntry e; const bool have = proc.currentMelody(e); const int kept = proc.keptBars();
        roll.set(have ? &e : nullptr, kept, !reduceMotion);
        const int n = proc.numMelodies(), at = proc.currentIndex();
        const auto line = have ? String(at + 1) + " of " + String(n) : String();
        if (line != countLine) { countLine = line; repaint(); }
        previous.setEnabled(have && at > 0); next.setEnabled(have && at < n - 1);
        for (auto* b : { &preview, &newNotes, &newRhythm, &keep, &skip }) b->setEnabled(have);
        const int rating = proc.rating(); keep.setToggleState(rating == 1, dontSendNotification); skip.setToggleState(rating == -1, dontSendNotification);
        const auto t = proc.tasteStatus(); String said;
        if (t.rated == 0) said = "Keep or Skip to teach it";
        else if (t.inUse) said = "Chosen by your taste (" + String(t.rated) + " rated)";
        else if (t.enough) said = "Taste is off (" + String(t.rated) + " rated)";
        else if (t.rated < melody::kTasteMinRated) said = String(t.rated) + " rated. Taste counts from " + String(melody::kTasteMinRated) + ".";
        else said = String(t.rated) + " rated. Needs " + String(melody::kTasteMinEach) + " of each.";
        if (said != tasteLine) { tasteLine = said; repaint(); }
        if (drag.enabled != have) { drag.enabled = have; drag.repaint(); }
        for (int i = 0; i < 8; ++i) { bars[i].setEnabled(have); bars[i].setToggleState(have && ((kept >> i) & 1), dontSendNotification); }
        shownChords.clear(); if (have && !e.chords.empty()) for (int i = 0; i < 8; ++i) shownChords.add(melody::chordName(e.chords[(size_t) i % e.chords.size()], e.key));
    }
    if (tick++ % (reduceMotion ? 3 : 10) == 0) {
        const auto ctx = proc.context();
        const bool wantsInput = roundToInt(proc.value("key")) == 0 || roundToInt(proc.value("chords")) == 0;
        String line = (!ctx.heard && wantsInput ? "Nothing heard yet. Next: " : "Next: ") + ToplineProcessor::describe(ctx.key) + ",  " + ToplineProcessor::describe(ctx.chords, ctx.key);
        if (ctx.keyHeard || ctx.chordsHeard) line << "  (heard)";
        if (line != contextLine) { contextLine = line; repaint(); }
    }
    if (const auto text = proc.apvts.getParameter("level")->getCurrentValueAsText(); text != levelText) { levelText = text; repaint(); }
    const bool previewing = proc.previewing();
    if (previewing != wasPreviewing) { wasPreviewing = previewing; preview.setToggleState(previewing, dontSendNotification); preview.setButtonText(previewing ? "Stop" : "Preview"); }
    const double beat = proc.shownBeat(); const int barNow = beat < 0 ? -1 : (int) (beat / 4.0);
    for (int i = 0; i < 8; ++i) bars[i].show(i < shownChords.size() ? shownChords[i] : String(), i == barNow);
    roll.setBeat(beat, !reduceMotion); pad.sync();
}

void Content::showAbout() {
    PopupMenu m; m.setLookAndFeel(&look);
    m.addSectionHeader("Topline " JucePlugin_VersionString); m.addItem("Made by FintonLabs", [] { URL("https://fintonlabs.com").launchInDefaultBrowser(); });
    const auto t = proc.tasteStatus();
    m.addSeparator();
    m.addItem("Choose by my ratings", true, usingTaste, [this] { usingTaste = !usingTaste; proc.setUseTaste(usingTaste); refresh(); });
    m.addItem("Forget all " + String(t.rated) + " ratings", t.rated > 0, false, [this] { message = proc.forgetTaste(); repaint(); refresh(); });

    m.showMenuAsync(PopupMenu::Options().withTargetComponent(info));
}

void Content::paint(Graphics& g) {
    g.fillAll(kGround);
    drawMark(g, { 24, 14, 28, 28 });
    g.setColour(kText); g.setFont(look.font(22, true)); g.drawSingleLineText("Topline", 62, 36);
    g.setColour(kSoft); g.setFont(look.font(14)); g.drawSingleLineText("by Fintonlabs", 142, 36);
    g.setColour(kLine); g.fillRect(0, 56, kWidth, 1);
    g.setColour(kSoft); g.setFont(look.font(14));
    const char* labels[] = { "Style", "Key", "Chords", "Octave" };
    for (int i = 0; i < 4; ++i) g.drawText(labels[i], 24, 72 + i * 54, 200, 18, Justification::centredLeft);
    g.drawText(levelText, 164, 488, 60, 24, Justification::centredRight);
    g.drawFittedText(tasteLine, 380, 438, 196, 24, Justification::centredLeft, 1, 0.85f);
    if (message.isNotEmpty()) g.setColour(kHead);                                             // what comes next, or what went wrong, at the end of the header
    g.drawFittedText(message.isNotEmpty() ? message : contextLine, 250, 16, 440, 24, Justification::centredRight, 1, 0.85f);
    g.setColour(kText); g.setFont(look.font(15)); g.drawText(countLine, 276, 438, 64, 24, Justification::centred);
}

void Content::resized() {
    info.setBounds(kWidth - 54, 13, 30, 30);
    Component* rows[] = { &style, &key, &chords, &octave };
    for (int i = 0; i < 4; ++i) rows[i]->setBounds(24, 92 + i * 54, 200, 28);
    pad.setBounds(24, 298, 200, 128);
    play.setBounds(24, 438, 200, 24); sound.setBounds(24, 463, 200, 24); level.setBounds(18, 488, 148, 24);
    roll.setBounds(248, 72, 488, 354);
    for (int i = 0; i < 8; ++i) bars[i].setBounds(248 + i * 61, 72, 61, (int) RollView::kTop);
    previous.setBounds(248, 438, 28, 24); next.setBounds(340, 438, 28, 24); skip.setBounds(584, 438, 72, 24); keep.setBounds(664, 438, 72, 24);
    generate.setBounds(248, 484, 100, 32); newNotes.setBounds(356, 484, 96, 32); newRhythm.setBounds(460, 484, 100, 32);
    preview.setBounds(568, 484, 80, 32); drag.setBounds(656, 484, 80, 32);
}

ToplineEditor::ToplineEditor(ToplineProcessor& p) : AudioProcessorEditor(p), content(p), proc(p) {
    addAndMakeVisible(content); const int w = p.editorWidth.load();
    setResizable(true, true); setResizeLimits(570, 405, 1520, 1080); getConstrainer()->setFixedAspectRatio((double) Content::kWidth / Content::kHeight);
    setSize(w, roundToInt(w * (double) Content::kHeight / Content::kWidth));
}
void ToplineEditor::paint(Graphics& g) { g.fillAll(kGround); }
void ToplineEditor::resized() { content.setTransform(AffineTransform::scale((float) getWidth() / Content::kWidth)); proc.editorWidth = getWidth(); }
