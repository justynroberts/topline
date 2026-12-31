// MIT License - Copyright (c) 2026 Fintonlabs
// Minimal Standard MIDI File reader and writer. No JUCE.
#pragma once
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace melody {

struct MidiNote {
    int tick = 0;
    int dur = 0;
    int pitch = 60;
    int vel = 100;
    int ch = 0;
};

struct MidiTrack {
    std::string name;
    int channel = 0;
    std::vector<MidiNote> notes;
};

struct MidiFile {
    int ppq = 480;
    double bpm = 128.0;
    int lengthTicks = 0; // 0 = end at the last note
    std::vector<MidiTrack> tracks;
};

namespace detail {
inline void putVar(std::vector<uint8_t>& b, uint32_t v) {
    uint8_t tmp[5];
    int n = 0;
    tmp[n++] = v & 0x7f;
    while (v >>= 7) tmp[n++] = (v & 0x7f) | 0x80;
    while (n) b.push_back(tmp[--n]);
}
inline void put32(std::vector<uint8_t>& b, uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) b.push_back((v >> s) & 0xff);
}
inline void put16(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back((v >> 8) & 0xff);
    b.push_back(v & 0xff);
}
inline void putChunk(std::vector<uint8_t>& out, const char* id, const std::vector<uint8_t>& body) {
    out.insert(out.end(), id, id + 4);
    put32(out, (uint32_t)body.size());
    out.insert(out.end(), body.begin(), body.end());
}
} // namespace detail

inline std::vector<uint8_t> encodeMidi(const MidiFile& f) {
    using namespace detail;
    std::vector<uint8_t> out, hdr;
    put16(hdr, 1);
    put16(hdr, (uint32_t)f.tracks.size() + 1);
    put16(hdr, (uint32_t)f.ppq);
    putChunk(out, "MThd", hdr);

    int endTick = f.lengthTicks;
    for (auto& t : f.tracks)
        for (auto& n : t.notes) endTick = std::max(endTick, n.tick + n.dur);

    std::vector<uint8_t> t0;
    uint32_t us = (uint32_t)(60000000.0 / f.bpm + 0.5);
    t0.insert(t0.end(), {0x00, 0xff, 0x51, 0x03, (uint8_t)(us >> 16), (uint8_t)(us >> 8), (uint8_t)us});
    t0.insert(t0.end(), {0x00, 0xff, 0x58, 0x04, 0x04, 0x02, 0x18, 0x08});
    putVar(t0, (uint32_t)endTick);
    t0.insert(t0.end(), {0xff, 0x2f, 0x00});
    putChunk(out, "MTrk", t0);

    for (auto& t : f.tracks) {
        struct Ev { int tick; int on; int pitch; int vel; };
        std::vector<Ev> evs;
        for (auto& n : t.notes) {
            evs.push_back({n.tick, 1, n.pitch, n.vel});
            evs.push_back({n.tick + std::max(1, n.dur), 0, n.pitch, 0});
        }
        std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) {
            if (a.tick != b.tick) return a.tick < b.tick;
            return a.on < b.on; // offs first
        });
        std::vector<uint8_t> b;
        b.insert(b.end(), {0x00, 0xff, 0x03});
        putVar(b, (uint32_t)t.name.size());
        b.insert(b.end(), t.name.begin(), t.name.end());
        int last = 0;
        for (auto& e : evs) {
            putVar(b, (uint32_t)(e.tick - last));
            last = e.tick;
            b.push_back((e.on ? 0x90 : 0x80) | (t.channel & 0x0f));
            b.push_back((uint8_t)e.pitch);
            b.push_back((uint8_t)e.vel);
        }
        putVar(b, (uint32_t)std::max(0, endTick - last));
        b.insert(b.end(), {0xff, 0x2f, 0x00});
        putChunk(out, "MTrk", b);
    }
    return out;
}

inline bool writeMidi(const std::string& path, const MidiFile& f) {
    auto bytes = encodeMidi(f);
    std::ofstream o(path, std::ios::binary);
    if (!o) return false;
    o.write((const char*)bytes.data(), (std::streamsize)bytes.size());
    return (bool)o;
}

// Returns false and sets err when the data is not a usable MIDI file.
inline bool decodeMidi(const std::vector<uint8_t>& d, MidiFile& f, std::string& err) {
    size_t p = 0;
    auto need = [&](size_t n) { return p + n <= d.size(); };
    auto r32 = [&]() { uint32_t v = (d[p] << 24) | (d[p + 1] << 16) | (d[p + 2] << 8) | d[p + 3]; p += 4; return v; };
    auto r16 = [&]() { uint32_t v = (d[p] << 8) | d[p + 1]; p += 2; return v; };
    if (!need(14) || std::string(d.begin(), d.begin() + 4) != "MThd") { err = "not a MIDI file (no MThd header)"; return false; }
    p = 4;
    uint32_t hlen = r32();
    r16();
    uint32_t ntrk = r16();
    uint32_t div = r16();
    if (div & 0x8000) { err = "SMPTE time division is not supported"; return false; }
    if (div == 0) { err = "MIDI file has a zero time division"; return false; }
    f = MidiFile{};
    f.ppq = (int)div;
    p = 8 + hlen;
    for (uint32_t t = 0; t < ntrk && need(8); ++t) {
        std::string id(d.begin() + p, d.begin() + p + 4);
        p += 4;
        uint32_t len = r32();
        size_t end = std::min(d.size(), p + len);
        if (id != "MTrk") { p = end; continue; }
        MidiTrack trk;
        int tick = 0;
        uint8_t status = 0;
        int open[16][128];
        int openVel[16][128];
        for (auto& c : open) for (auto& x : c) x = -1;
        auto rvar = [&]() { uint32_t v = 0; while (p < end) { uint8_t c = d[p++]; v = (v << 7) | (c & 0x7f); if (!(c & 0x80)) break; } return v; };
        while (p < end) {
            tick += (int)rvar();
            if (p >= end) break;
            uint8_t b = d[p];
            if (b & 0x80) { status = b; ++p; }
            if (status == 0xff) {
                if (p >= end) break;
                uint8_t type = d[p++];
                uint32_t l = rvar();
                if (p + l > end) break;
                if (type == 0x51 && l == 3) f.bpm = 60000000.0 / ((d[p] << 16) | (d[p + 1] << 8) | d[p + 2]);
                if (type == 0x03) trk.name.assign(d.begin() + p, d.begin() + p + l);
                p += l;
                if (type == 0x2f) break;
            } else if (status == 0xf0 || status == 0xf7) {
                uint32_t l = rvar();
                p += l;
            } else {
                int hi = status & 0xf0, ch = status & 0x0f;
                int nbytes = (hi == 0xc0 || hi == 0xd0) ? 1 : 2;
                if (hi < 0x80 || p + nbytes > end) break;
                int a = d[p] & 0x7f, v = nbytes == 2 ? (d[p + 1] & 0x7f) : 0;
                p += nbytes;
                bool on = hi == 0x90 && v > 0, off = hi == 0x80 || (hi == 0x90 && v == 0);
                if ((on || off) && open[ch][a] >= 0) {
                    trk.notes.push_back({open[ch][a], std::max(1, tick - open[ch][a]), a, openVel[ch][a], ch});
                    open[ch][a] = -1;
                }
                if (on) { open[ch][a] = tick; openVel[ch][a] = v; }
            }
        }
        p = end;
        f.lengthTicks = std::max(f.lengthTicks, tick);
        if (!trk.notes.empty()) {
            trk.channel = trk.notes.front().ch;
            f.tracks.push_back(std::move(trk));
        }
    }
    if (f.tracks.empty()) { err = "MIDI file contains no notes"; return false; }
    return true;
}

inline bool readMidi(const std::string& path, MidiFile& f, std::string& err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { err = "cannot open " + path; return false; }
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return decodeMidi(d, f, err);
}

} // namespace melody
