// Mackie Control surfaces, with the element table RME documents for TotalMix FX (Digiface USB User's Guide 22.2 to 22.4; online manual,
// "MIDI Remote"): faders 1-8 = volume, master fader = Main Out, V-Pots = pan (press = centre), CHANNEL / BANK or REWIND / FAST FORWARD and
// the arrows move the block of eight, ARROW UP / DOWN change the row, MUTE, SOLO, SELECT 1-8, REC 1-8 = choose the submix, EQ = Master Mute,
// PLUG-INS = Master Solo, STOP = Dim, PLAY = Talkback, RECORD = Recall, PAN = Mono, FLIP = Speaker B, DYN = Trim Gains, F1-F8 = Snapshots,
// F9-F12 = Cue Main Out / Phones 1-3. The simple notes of chapter 22.5 are the same notes, so every message that is not listed here goes on
// to handleRemoteMidi().
// Message layout (faders = pitch bend on channels 1-9, V-Pots = CC 16-23, rings = CC 48-55, lights = note velocity 127 / 0, text = SysEx
// F0 00 00 66 14 12 ..., meters = channel pressure): the common Mackie Control protocol. Pure C++, no MIDI I/O. Not tried on a real unit yet.
// WhiskerMix's own choices: faders use the TotalMix fader curve measured by totalmix-volume-control (oscFaderToDb); one V-Pot step moves the
// pan by 2 %; a fader you hold gets no motor movement; a surface message equal to what was just sent is ignored, so a wired loop goes quiet.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "RemoteMidi.h"
#include "RemoteOsc.h"
#include "Submix.h"

namespace wm::mixer {

struct MackieLevels { std::vector<float> in, out; };   // peak dB per channel and per bus (may be empty: no meters)

class MackieSurface {
public:
    int row = 0, offset = 0;      // 0 = inputs, 1 = playbacks, 2 = outputs; first strip of the block of eight
    bool fullDisplay = true;      // names and values on the display ("Full LC Display Support")
    int selected = -1;            // channel picked with SELECT since the last call (the window takes and clears it)

    // The strips of a row, in the order the window shows them. Hidden strips are left out.
    static std::vector<int> strips(const State& st, int row) {
        std::vector<int> v;
        if (row == 2) { for (size_t b = 0; b < st.buses.size(); ++b) if (!st.buses[b].hidden && st.buses[b].followOf < 0) v.push_back(int(b)); }
        else for (size_t c = 0; c < st.channels.size(); ++c) if (!st.channels[c].hidden && st.channels[c].playback == (row == 1)) v.push_back(int(c));
        return v;
    }

    RemoteResult handle(State& st, RoutingMatrix& rt, int submixBus, const uint8_t* m, int n, MasterMemory* mem = nullptr) {
        RemoteResult r;
        if (n < 2) return r;
        const int type = m[0] & 0xF0, ch = m[0] & 0x0F, d1 = m[1] & 0x7F, d2 = n > 2 ? m[2] & 0x7F : 0;
        if (type == 0xE0 && ch <= 8) {   // faders
            const int v = d1 | d2 << 7;
            if (faderSent_[size_t(ch)] >= 0 && std::abs(v - faderSent_[size_t(ch)]) <= 8 && !touched_[size_t(ch)]) return r;   // our own position coming back
            faderSent_[size_t(ch)] = v;
            const float db = oscFaderToDb(float(v) / float(kFaderTop));
            if (ch == 8) { r.changed = remoteMainVolume(st, db); return r; }
            const int i = at(st, ch); if (i < 0) return r;
            if (row == 2) st.buses[size_t(i)].volumeDb = std::min(kMonitorMaxDb, db);
            else setStripFader(st, rt, i, submixBus, trim(st, i, submixBus), v == 0 ? kFaderMinDb : std::max(db, kFaderMinDb + 0.1f));
            r.changed = true; return r;
        }
        if (type == 0xB0 && ch == 0 && d1 >= 16 && d1 <= 23) {   // V-Pots: bit 6 = left, bits 0-5 = steps
            const int i = at(st, d1 - 16); if (i < 0) return r;
            float& pan = row == 2 ? st.buses[size_t(i)].pan : st.channels[size_t(i)].pan;
            pan = std::max(-1.0f, std::min(1.0f, pan + ((d2 & 0x40) ? -0.02f : 0.02f) * float(d2 & 0x3F)));
            if (std::fabs(pan) < 0.005f) pan = 0;
            r.changed = true; return r;
        }
        if ((type == 0x90 || type == 0x80) && ch == 0) {
            const bool on = type == 0x90 && d2 > 0;
            if (d1 >= 104 && d1 <= 112) { touched_[size_t(d1 - 104)] = on; if (!on) faderSent_[size_t(d1 - 104)] = -1; return r; }   // released: the motor goes to the real value
            if (d1 <= 39 || (d1 >= 46 && d1 <= 49) || d1 == 91 || d1 == 92 || (d1 >= 96 && d1 <= 99)) {
                if (!on) return r;
                const int k = d1 % 8, i = d1 <= 39 ? at(st, k) : -1;
                if (d1 <= 7) { const auto o = strips(st, 2); if (k < int(o.size())) { r.submixBus = o[size_t(k)]; r.changed = true; } return r; }
                if (d1 <= 39 && i < 0) return r;
                if (d1 <= 15) { if (row == 2) st.fn.cueBus = st.fn.cueBus == i ? -1 : i; else st.channels[size_t(i)].solo = !st.channels[size_t(i)].solo; }
                else if (d1 <= 23) { bool& mu = row == 2 ? st.buses[size_t(i)].mute : st.channels[size_t(i)].mute; mu = !mu; }
                else if (d1 <= 31) { if (row != 2) selected = i; else { r.submixBus = i; } }
                else if (d1 <= 39) { (row == 2 ? st.buses[size_t(i)].pan : st.channels[size_t(i)].pan) = 0; }
                else if (d1 == 46 || d1 == 98) move(st, -8); else if (d1 == 47 || d1 == 99) move(st, 8);
                else if (d1 == 48 || d1 == 91) move(st, -1); else if (d1 == 49 || d1 == 92) move(st, 1);
                else if (d1 == 96) { row = std::max(0, row - 1); offset = 0; } else if (d1 == 97) { row = std::min(2, row + 1); offset = 0; }
                r.changed = true; return r;
            }
        }
        return handleRemoteMidi(st, rt, submixBus, m, n, mem);
    }

    // Everything the surface should show now; only what changed since the last call is returned. clear() sends all of it again.
    std::vector<std::vector<uint8_t>> feedback(const State& st, const RoutingMatrix& rt, int submixBus, int selectedChannel, const MackieLevels* lv = nullptr) {
        std::vector<std::vector<uint8_t>> out;
        const auto v = strips(st, row);
        offset = std::max(0, std::min(offset, std::max(0, int(v.size()) - 1)));
        std::string top, low;
        auto light = [&](int note, bool on) { put(out, 0x100 + note, {0x90, uint8_t(note), uint8_t(on ? 127 : 0)}); };
        const auto outs = strips(st, 2);
        for (int k = 0; k < 8; ++k) {
            const int i = offset + k < int(v.size()) ? v[size_t(offset + k)] : -1;
            float db = -120, pan = 0, pk = -120; bool mute = false, solo = false, sel = false; std::string name;
            if (i >= 0 && row == 2) { const auto& b = st.buses[size_t(i)]; db = b.volumeDb; pan = b.pan; mute = b.mute; solo = st.fn.cueBus == i; sel = submixBus == i; name = b.name; if (lv && size_t(i) < lv->out.size()) pk = lv->out[size_t(i)]; }
            else if (i >= 0) { const auto& c = st.channels[size_t(i)]; db = stripFaderDb(st, rt, i, submixBus, trim(st, i, submixBus)); pan = c.pan; mute = c.mute; solo = c.solo; sel = selectedChannel == i; name = c.name; if (lv && size_t(i) < lv->in.size()) pk = lv->in[size_t(i)]; }
            fader(out, k, i >= 0 ? db : -120.0f);
            light(k, k < int(outs.size()) && outs[size_t(k)] == submixBus); light(8 + k, solo); light(16 + k, mute); light(24 + k, sel);
            put(out, 0x200 + k, {0xB0, uint8_t(48 + k), uint8_t(i < 0 ? 0 : 0x10 | (1 + int(std::lround((pan + 1) * 5))))});   // ring: one dot, 6 = centre
            if (lv) { const int seg = pk >= 0 ? 12 : pk <= -60 ? 0 : 1 + int((pk + 60) / 60 * 11); out.push_back({0xD0, uint8_t(k << 4 | seg)}); }
            top += cell(name); low += cell(i < 0 ? "" : value(db));
        }
        const auto mons = monitorBuses(st);
        if (!mons.empty()) {
            const auto& b = st.buses[size_t(mons[size_t(monitorSelected(st))])];
            fader(out, 8, b.volumeDb); light(93, b.dim); light(42, b.mono); light(50, monitorSelected(st) != 0);
        }
        light(94, st.fn.talkback); light(44, anyChannelMute(st)); light(43, anyChannelSolo(st));
        bool allTrim = !st.channels.empty(); for (const auto& c : st.channels) allTrim = allTrim && c.trim;
        light(45, allTrim);
        if (fullDisplay) { text(out, 0x300, 0, top); text(out, 0x301, 56, low); }
        else {   // brief: which strip the block starts at, and the row
            static const char* rn[3] = {"In", "PB", "Out"}; char t[16]; std::snprintf(t, sizeof t, "%s %d", rn[row], offset + 1);
            text(out, 0x300, 0, cell(t));
        }
        return out;
    }
    void clear() { last_.clear(); faderSent_.fill(-1); }
    static constexpr int kFaderTop = 16380;   // the highest position the common units send

private:
    int at(const State& st, int k) const { const auto v = strips(st, row); return offset + k < int(v.size()) ? v[size_t(offset + k)] : -1; }
    void move(const State& st, int d) { offset = std::max(0, std::min(offset + d, std::max(0, int(strips(st, row).size()) - 1))); }
    static bool trim(const State& st, int c, int submixBus) { return st.channels[size_t(c)].trim || submixBus < 0 || submixBus >= int(st.buses.size()); }
    void fader(std::vector<std::vector<uint8_t>>& out, int k, float db) {
        const int v = db <= -119.5f ? 0 : int(std::lround(std::max(0.0f, std::min(1.0f, dbToOscFader(db))) * float(kFaderTop)));
        if (touched_[size_t(k)] || (faderSent_[size_t(k)] >= 0 && std::abs(v - faderSent_[size_t(k)]) <= 8)) return;
        faderSent_[size_t(k)] = v; out.push_back({uint8_t(0xE0 | k), uint8_t(v & 0x7F), uint8_t(v >> 7 & 0x7F)});
    }
    void put(std::vector<std::vector<uint8_t>>& out, int key, std::vector<uint8_t> m) { auto& l = last_[key]; if (l == m) return; l = m; out.push_back(std::move(m)); }
    void text(std::vector<std::vector<uint8_t>>& out, int key, int pos, const std::string& t) {
        std::vector<uint8_t> m{0xF0, 0x00, 0x00, 0x66, 0x14, 0x12, uint8_t(pos)}; for (char c : t) m.push_back(uint8_t(c)); m.push_back(0xF7); put(out, key, m);
    }
    static std::string cell(const std::string& s) {   // six characters and a space; the display has plain ASCII only
        std::string o; for (unsigned char c : s) { if (o.size() == 6) break; if (c >= 0x20 && c < 0x7F) o += char(c); }
        o.resize(7, ' '); return o;
    }
    static std::string value(float db) { if (db <= -59.9f) return "-oo"; char b[16]; std::snprintf(b, sizeof b, "%.1f", double(db)); return b; }
    std::map<int, std::vector<uint8_t>> last_;
    std::array<int, 9> faderSent_ = {{-1, -1, -1, -1, -1, -1, -1, -1, -1}}; std::array<bool, 9> touched_ = {};
};

}  // namespace wm::mixer
