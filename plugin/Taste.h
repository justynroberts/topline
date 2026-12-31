// MIT License - Copyright (c) fintonlabs.com
// The melodies the user kept and skipped, in one file shared by every instance and every project,
// and the model learned from them. Message thread only. The notes are stored, not the numbers
// worked out from them, so a later version can learn something new from old ratings.
#pragma once
#include "melody_engine.h"
#include <juce_core/juce_core.h>

class TasteStore {
public:
    static constexpr int kMax = 2000;
    struct Record { juce::int64 id = 0; bool liked = false; int style = 0; melody::Key key; std::vector<melody::Chord> chords; std::vector<melody::Note> notes; };

    static juce::File defaultFile() {
        auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        dir = dir.getChildFile("Application Support");
       #endif
        return dir.getChildFile("Fintonlabs").getChildFile("Topline").getChildFile("taste.txt");
    }
    static juce::File& file() { static juce::File f = defaultFile(); return f; }      // tests point this somewhere else

    // Reads the file again if another instance has written it. Returns true when the ratings changed.
    bool refresh() {
        const auto f = file(); const auto stamp = f.existsAsFile() ? f.getLastModificationTime().toMilliseconds() : 0;
        if (loaded && stamp == seen) return false;
        loaded = true; seen = stamp; records.clear();
        juce::StringArray lines; if (f.existsAsFile()) f.readLines(lines);
        if (lines.isEmpty() || lines[0].trim() != "topline-taste 1") { learn(); return true; }  // none yet, or not ours: start with nothing
        for (int i = 1; i < lines.size() && (int) records.size() < kMax; ++i) { Record r; if (parse(lines[i], r)) records.push_back(std::move(r)); }
        learn(); return true;
    }
    // value: 1 kept, -1 skipped, 0 takes the rating back. Empty on success, else why it could not be saved.
    juce::String rate(const Record& record, int value) {
        refresh();
        records.erase(std::remove_if(records.begin(), records.end(), [&](const Record& r) { return r.id == record.id; }), records.end());
        if (value != 0) { Record r = record; r.liked = value > 0; records.push_back(std::move(r)); }
        if ((int) records.size() > kMax) records.erase(records.begin(), records.begin() + ((int) records.size() - kMax));
        learn(); return save();
    }
    juce::String forget() { refresh(); records.clear(); learn(); return save(); }
    const melody::Taste& taste() const { return model; }

private:
    void learn() {
        std::vector<melody::Rated> data;
        for (auto& r : records) { melody::Rated d; d.f = melody::tasteFeatures(r.notes, r.key, r.chords); d.style = r.style; d.liked = r.liked; data.push_back(d); }
        model = melody::learnTaste(data);
    }
    juce::String save() {
        const auto f = file();
        juce::String text = "topline-taste 1\n";
        for (auto& r : records) {
            juce::StringArray cs, ns;
            for (auto& c : r.chords) cs.add(juce::String(c.root) + ":" + juce::String((int) c.mask) + ":" + juce::String((int) c.minor) + ":" + juce::String((int) c.dim));
            for (auto& n : r.notes) ns.add(juce::String(n.step) + ":" + juce::String(n.len) + ":" + juce::String(n.pitch));
            text << r.id << " " << (r.liked ? 1 : 0) << " " << r.style << " " << r.key.tonic << " " << (r.key.minor ? 1 : 0) << " " << cs.joinIntoString(",") << " " << ns.joinIntoString(",") << "\n";
        }
        if (!f.getParentDirectory().createDirectory() || !f.replaceWithText(text)) return "Rated for now, but could not save it to " + f.getFullPathName();
        seen = f.getLastModificationTime().toMilliseconds(); return {};
    }
    static bool parse(const juce::String& line, Record& r) {
        const auto t = juce::StringArray::fromTokens(line.trim(), " ", "");
        if (t.size() != 7) return false;
        r.id = t[0].getLargeIntValue(); r.liked = t[1].getIntValue() != 0; r.style = juce::jlimit(0, 3, t[2].getIntValue());
        r.key = { juce::jlimit(0, 11, t[3].getIntValue()), t[4].getIntValue() != 0 };
        for (auto& c : juce::StringArray::fromTokens(t[5], ",", "")) {
            const auto f = juce::StringArray::fromTokens(c, ":", ""); if (f.size() != 4 || r.chords.size() >= 16) return false;
            melody::Chord ch; ch.root = juce::jlimit(0, 11, f[0].getIntValue()); ch.mask = (uint16_t) (f[1].getIntValue() & 0xfff); ch.minor = f[2].getIntValue() != 0; ch.dim = f[3].getIntValue() != 0; r.chords.push_back(ch);
        }
        for (auto& n : juce::StringArray::fromTokens(t[6], ",", "")) {
            const auto f = juce::StringArray::fromTokens(n, ":", ""); if (f.size() != 3 || r.notes.size() >= 160) return false;
            const int st = f[0].getIntValue(), len = f[1].getIntValue(), pitch = f[2].getIntValue();
            if (st < 0 || st >= 128 || len < 1 || len > 128 || pitch < 0 || pitch > 127) return false;
            r.notes.push_back({ st, len, pitch, 100 });
        }
        return r.id != 0 && !r.chords.empty() && r.notes.size() >= 2;
    }
    std::vector<Record> records; melody::Taste model; bool loaded = false; juce::int64 seen = 0;
};
