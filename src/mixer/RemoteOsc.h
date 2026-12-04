// OSC remote control, after RME's "OSC table TotalMix" (OscTableTotalMix_121020.xls, for TotalMix FX 0.98beta4) and the Digiface USB
// User's Guide 19.7.3 and 22.7. Pure C++: an OSC 1.0 packet parser and the command handler; the app owns the UDP socket.
// What WhiskerMix sends back (feedback) is in OscFeedback.h.
// Handled (address -> what it does):
//   /setSubmix v            output channel v (0-based, single channels) becomes the current submix
//   /setBankStart v         channel v (0-based, single channels) starts the bank of the current row
//   /1/busInput, /1/busPlayback, /1/busOutput   choose the row (value 1)
//   /1/bank+ /1/bank- /1/track+ /1/track-       move the bank by 8 strips or by 1 (value 1)
//   /1/volume1..8           fader of strip n of the bank (current submix send for inputs and playbacks, volume for outputs)
//   /1/mastervolume         volume of the playing monitor
//   /1/pan1..8              pan 0..1 (0.5 = centre)
//   /1/mute/1/n, /1/solo/1/n  mute, solo (on an output: cue), value 0 or 1
//   /1/globalMute, /1/globalSolo, /1/trim, /1/mainDim, /1/mainSpeakerB, /1/mainRecall, /1/mainMuteFx, /1/mainMono,
//   /1/mainExtIn, /1/mainTalkback  toggles (value 1); /3/globalMute and /3/globalSolo too
//   /2/volume, /2/pan, /2/mute, /2/solo, /2/phase, /2/phaseRight, /2/cue   the first strip of the bank (track+/- move it)
//   /3/reverbEnable, /3/echoEnable  reverb / echo on the FX return bus; /3/undo, /3/redo
// Not documented in the table, WhiskerMix's own: the fader curve (0 = off, 0.819 (104/127) = 0 dB, 1 = +6 dB, the MIDI curve) and the bank size 8
// (the TotalMix default). Not handled: select, labels, levels, gain, phantom, autoset, loopback, stereo, width, sends, reverb and echo
// parameters (no matching WhiskerMix control, or no documented scale).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "RemoteMidi.h"

namespace wm::mixer {

struct OscMessage { std::string address; std::vector<float> args; std::vector<std::string> strings; };   // string arguments go to strings

namespace oscdetail {
inline bool readString(const uint8_t* d, size_t n, size_t& p, std::string& out) {
    size_t e = p; while (e < n && d[e] != 0) ++e;
    if (e >= n) return false;
    out.assign(reinterpret_cast<const char*>(d + p), e - p);
    p = (e + 4) & ~size_t(3);   // the string, its 0 and padding to a multiple of 4
    return p <= n;
}
inline uint32_t be32(const uint8_t* d) { return (uint32_t(d[0]) << 24) | (uint32_t(d[1]) << 16) | (uint32_t(d[2]) << 8) | uint32_t(d[3]); }
inline void parse(const uint8_t* d, size_t n, std::vector<OscMessage>& out, int depth) {
    if (n < 4 || depth > 4 || out.size() >= 256) return;
    if (n >= 16 && std::memcmp(d, "#bundle", 8) == 0) {   // bundle: "#bundle", 8-byte time tag, then (size, element) pairs
        size_t p = 16;
        while (p + 4 <= n) { const uint32_t sz = be32(d + p); p += 4; if (sz == 0 || sz % 4 || sz > n - p) return; parse(d + p, sz, out, depth + 1); p += sz; }
        return;
    }
    if (d[0] != '/') return;
    OscMessage m; size_t p = 0;
    if (!readString(d, n, p, m.address)) return;
    std::string tags;
    if (p < n && d[p] == ',') { if (!readString(d, n, p, tags)) return; }
    for (size_t i = 1; i < tags.size(); ++i) {
        const char t = tags[i];
        if (t == 'f' || t == 'i') {
            if (p + 4 > n) return;
            const uint32_t u = be32(d + p); p += 4;
            if (t == 'f') { float f; std::memcpy(&f, &u, 4); m.args.push_back(f); } else m.args.push_back(float(int32_t(u)));
        } else if (t == 'T') m.args.push_back(1.0f);
        else if (t == 'F' || t == 'N') m.args.push_back(0.0f);
        else if (t == 's') { std::string s; if (!readString(d, n, p, s)) return; m.strings.push_back(std::move(s)); }
        else return;   // other types are not used by the TotalMix commands
    }
    out.push_back(std::move(m));
}
}  // namespace oscdetail

// Parses one UDP packet (a message or a bundle). Malformed parts are skipped.
inline std::vector<OscMessage> parseOscPacket(const uint8_t* d, size_t n) { std::vector<OscMessage> v; oscdetail::parse(d, n, v, 0); return v; }

// OSC fader value (0..1) <-> dB, TotalMix's own curve as measured by the totalmix-volume-control project (github.com/fgimian/totalmix-volume-control,
// MIT licence, Copyright (c) 2021 Fotis Gimian; VolumeManager.cs). RME does not publish it. Its tests pair fader values with the dB text TotalMix
// sends back (0.19964331 = "-38.2 dB", 0.2764855 = "-29.9 dB"), which these formulas give. Fader position p = v * 1023: from p 649 (-6 dB) up
// it is linear to +6 dB at 1023, below it a parabola down to -65 dB at p 0. WhiskerMix reads a value of 0 (or less) as off.
inline float oscFaderToDb(float v) {
    if (!(v > 0.0f)) return -120.0f;
    const float p = std::min(v, 1.0f) * 1023.0f;
    if (p >= 649.0f) return p * 0.0320855615f - 26.8235294118f;
    return p * p * (-1.0f / 11033.0f) + p * 0.1497326203f - 65.0f;
}
inline float dbToOscFader(float db) {
    const float v = db >= -6.0f ? (db + 26.8235294118f) * (1.0f / 0.0320855615f) / 1023.0f
                                : (826.0f - std::sqrt(std::max(0.0f, -34869.0f - 11033.0f * db))) / 1023.0f;
    return std::min(1.0f, std::max(0.0f, v));
}

struct OscContext { int row = 0; int bankStart = 0; static constexpr int kBank = 8; };   // row 0 inputs, 1 playbacks, 2 outputs; bankStart is a strip index in the row

struct OscResult : RemoteResult { bool undo = false, redo = false; };

// Strip index (channel or bus) for strip k of a row, counting strips (a stereo strip is one).
template <class S> inline int oscStrip(const S& st, int row, int k) {
    if (k < 0) return -1;
    if (row == 2) return k < int(st.buses.size()) ? k : -1;
    int n = 0;
    for (size_t c = 0; c < st.channels.size(); ++c) if (st.channels[c].playback == (row == 1)) { if (n == k) return int(c); ++n; }
    return -1;
}
template <class S> inline int oscRowSize(const S& st, int row) {
    if (row == 2) return int(st.buses.size());
    int n = 0; for (auto& c : st.channels) if (c.playback == (row == 1)) ++n; return n;
}

inline OscResult handleRemoteOsc(State& st, RoutingMatrix& rt, OscContext& ctx, int submixBus, const OscMessage& m, MasterMemory* mem = nullptr) {
    OscResult r;
    const std::string& a = m.address;
    const float v = m.args.empty() ? 1.0f : m.args[0];
    const bool press = v > 0.5f;
    auto stripRow = [&](int k) { return oscStrip(st, ctx.row, ctx.bankStart + k); };
    auto setFader = [&](int idx, float val) {
        if (idx < 0) return;
        const float db = oscFaderToDb(val);
        if (ctx.row == 2) { st.buses[size_t(idx)].volumeDb = std::min(kMonitorMaxDb, std::max(-120.0f, db)); r.changed = true; return; }
        const bool trim = st.channels[size_t(idx)].trim || submixBus < 0 || submixBus >= int(st.buses.size());
        setStripFader(st, rt, idx, submixBus, trim, val > 0.0f ? std::max(db, kFaderMinDb + 0.1f) : kFaderMinDb);
        r.changed = true;
    };
    auto setPan = [&](int idx, float val) { if (idx < 0) return; const float p = std::min(1.0f, std::max(-1.0f, val * 2.0f - 1.0f)); if (ctx.row == 2) st.buses[size_t(idx)].pan = p; else st.channels[size_t(idx)].pan = p; r.changed = true; };
    auto setMute = [&](int idx, bool on) { if (idx < 0) return; if (ctx.row == 2) st.buses[size_t(idx)].mute = on; else st.channels[size_t(idx)].mute = on; r.changed = true; };
    auto setSoloOrCue = [&](int idx, bool on) { if (idx < 0) return; if (ctx.row == 2) { if ((st.fn.cueBus == idx) != on) toggleCue(st, idx); } else st.channels[size_t(idx)].solo = on; r.changed = true; };
    auto num = [&](const std::string& s, size_t from) { int n = 0; bool any = false; for (size_t i = from; i < s.size() && s[i] >= '0' && s[i] <= '9' && n < 1000; ++i) { n = n * 10 + (s[i] - '0'); any = true; } return any ? n : -1; };
    auto starts = [&](const char* p) { return a.compare(0, std::strlen(p), p) == 0; };
    auto clampBank = [&]() { const int n = oscRowSize(st, ctx.row); ctx.bankStart = std::max(0, std::min(ctx.bankStart, n > 0 ? n - 1 : 0)); };

    if (a == "/setSubmix") { const int b = remoteStrip(st, 2, int(v)); if (b >= 0) { r.submixBus = b; r.changed = true; } return r; }
    if (a == "/setBankStart") { const int c = remoteStrip(st, ctx.row, int(v)); if (c < 0) return r; int k = 0; for (int i = 0; oscStrip(st, ctx.row, i) >= 0; ++i) if (oscStrip(st, ctx.row, i) == c) { k = i; break; } ctx.bankStart = k; return r; }
    const bool p1 = starts("/1/"), p2 = starts("/2/"), p3 = starts("/3/");
    if (!p1 && !p2 && !p3) return r;
    const std::string t = a.substr(3);
    if (t == "busInput" || t == "busPlayback" || t == "busOutput") { if (press) { ctx.row = t == "busInput" ? 0 : t == "busPlayback" ? 1 : 2; ctx.bankStart = 0; } return r; }
    if (t == "bank+" || t == "bank-" || t == "track+" || t == "track-") { if (press) { const int step = t[0] == 'b' ? OscContext::kBank : 1; ctx.bankStart += t.back() == '+' ? step : -step; clampBank(); } return r; }
    if (t == "globalMute") { if (press) { MasterMemory tmp; r.changed = toggleMasterMute(st, mem ? *mem : tmp); } return r; }
    if (t == "globalSolo") { if (press) { MasterMemory tmp; r.changed = toggleMasterSolo(st, mem ? *mem : tmp); } return r; }
    if (p3) {
        const int fx = fxReturnIndex(st);
        if ((t == "reverbEnable" || t == "echoEnable") && press && fx >= 0) { auto& b = st.buses[size_t(fx)]; if (t[0] == 'r') b.reverbOn = !b.reverbOn; else b.delayOn = !b.delayOn; r.changed = true; }
        if (t == "undo" && press) r.undo = true;
        if (t == "redo" && press) r.redo = true;
        return r;
    }
    if (p1) {
        if (t == "trim") { if (press) { bool all = !st.channels.empty(); for (auto& c : st.channels) all = all && c.trim; for (auto& c : st.channels) c.trim = !all; r.changed = true; } return r; }
        if (t == "mainDim") { if (press) r.changed = applyMonitorCmd(st, MonitorCmd::DimToggle); return r; }
        if (t == "mainSpeakerB") { if (press) r.changed = applyMonitorCmd(st, MonitorCmd::Next); return r; }
        if (t == "mainRecall") { if (press) r.changed = applyMonitorCmd(st, MonitorCmd::Recall); return r; }
        if (t == "mainMuteFx") { if (press) r.changed = applyMonitorCmd(st, MonitorCmd::MuteFxToggle); return r; }
        if (t == "mainExtIn") { if (press) r.changed = applyMonitorCmd(st, MonitorCmd::ExtInputToggle); return r; }
        if (t == "mainTalkback") { if (press) r.changed = applyMonitorCmd(st, MonitorCmd::TalkbackToggle); return r; }
        if (t == "mainMono") { if (press) { const auto mv = monitorBuses(st); if (!mv.empty()) { const bool on = !st.buses[size_t(mv[0])].mono; for (int i : mv) st.buses[size_t(i)].mono = on; r.changed = true; } } return r; }
        if (t == "mastervolume") { r.changed = remoteMainVolume(st, oscFaderToDb(v)); return r; }
        if (t.compare(0, 6, "volume") == 0) { const int n = num(t, 6); if (n >= 1 && n <= OscContext::kBank) setFader(stripRow(n - 1), v); return r; }
        if (t.compare(0, 3, "pan") == 0) { const int n = num(t, 3); if (n >= 1 && n <= OscContext::kBank) setPan(stripRow(n - 1), v); return r; }
        if (t.compare(0, 7, "mute/1/") == 0) { const int n = num(t, 7); if (n >= 1 && n <= OscContext::kBank) setMute(stripRow(n - 1), press); return r; }
        if (t.compare(0, 7, "solo/1/") == 0) { const int n = num(t, 7); if (n >= 1 && n <= OscContext::kBank) setSoloOrCue(stripRow(n - 1), press); return r; }
        r.ignored = true; return r;
    }
    // page 2: the first strip of the bank
    const int idx = stripRow(0);
    if (idx < 0) return r;
    if (t == "volume") setFader(idx, v);
    else if (t == "pan") setPan(idx, v);
    else if (t == "mute" && press) setMute(idx, ctx.row == 2 ? !st.buses[size_t(idx)].mute : !st.channels[size_t(idx)].mute);
    else if (t == "solo" && press && ctx.row != 2) setSoloOrCue(idx, !st.channels[size_t(idx)].solo);
    else if (t == "cue" && press && ctx.row == 2) { toggleCue(st, idx); r.changed = true; }
    else if ((t == "phase" || t == "phaseRight") && press && ctx.row != 2) { auto& c = st.channels[size_t(idx)]; if (t == "phase") c.phaseL = !c.phaseL; else c.phaseR = !c.phaseR; r.changed = true; }
    else r.ignored = true;
    return r;
}

}  // namespace wm::mixer
