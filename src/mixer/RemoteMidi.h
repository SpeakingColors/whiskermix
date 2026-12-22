// MIDI remote control, after the RME Digiface USB User's Guide, chapter 22.5 "MIDI Control" (TotalMix FX). Pure C++, no MIDI I/O.
// Documented and used here:
//  - Control Change 7 (Volume) on MIDI channel 1: Main Out volume (here: the monitor that is playing; linked monitors follow);
//  - Note On on MIDI channel 1: Dim 93, Mono 42, Talkback 94, Recall 95, Speaker B 50, Snapshot 1-8 = 54-61, Trim Gains 45,
//    Master Mute 44, Master Solo 43;
//  - Control Change 102-117 on MIDI channels 1-4 (top row), 5-8 (middle row), 9-12 (bottom row): one fader each;
//  - MIDI channel 13: CC 102 = Trim Gains on/off, CC 104 + n = select output channel n + 1 as the submix (104/105 = 1/2, ...).
// Not documented, WhiskerMix's own choices (say so in docs):
//  - the value curve: 0 = off, 104 = 0 dB, 127 = +6 dB are from the manual's examples; between them WhiskerMix is linear in dB
//    (1..104 = -60..0 dB, 104..127 = 0..+6 dB). CC 7 uses the same curve;
//  - fader numbers count the strips of a row in order, a stereo strip taking two numbers (as TotalMix counts channels). The manual's
//    rule gives 16 faders per MIDI channel (channel 1 = faders 1-16, channel 2 = 17-32, ...); its own example "B1 6A 0 = input 5"
//    does not fit that rule. WhiskerMix follows the rule;
//  - Speaker B steps to the next monitor (A, B, C, ...); Master Mute / Solo work like the master buttons (off, then the same ones on again);
//  - Cue Main Out / Phones 1-4 (notes 62-66) switch the cue on, the same note again switches it off.
// Mackie Control surfaces: Mackie.h. OSC: RemoteOsc.h.
#pragma once
#include <algorithm>
#include <cstdint>
#include "MixerModel.h"
#include "RoutingMatrix.h"
#include "Submix.h"
#include "MasterSolo.h"

namespace wm::mixer {

struct RemoteResult {
    bool changed = false;     // mixer state changed: sync the engine and repaint
    int snapshot = -1;        // load snapshot n (0-based)
    int submixBus = -1;       // make this output the current submix
    bool trimOff = false;     // a submix was selected: Trim Gains goes off (TotalMix 22.5)
    bool ignored = false;     // a documented message WhiskerMix does not support yet
};

inline float remoteCcToDb(int v) {
    if (v <= 0) return -120.0f;
    if (v >= 127) return 6.0f;
    if (v >= 104) return 6.0f * float(v - 104) / 23.0f;
    return -60.0f + 60.0f * float(v - 1) / 103.0f;
}

// Strip (channel or bus index) for 0-based fader number n of a row (0 top = hardware inputs, 1 middle = playbacks, 2 bottom = outputs).
template <class S> inline int remoteStrip(const S& st, int row, int n) {
    int pos = 0;
    if (row == 2) {
        for (size_t b = 0; b < st.buses.size(); ++b) { const int w = st.buses[b].stereo ? 2 : 1; if (n < pos + w) return int(b); pos += w; }
        return -1;
    }
    for (size_t c = 0; c < st.channels.size(); ++c) {
        const auto& ch = st.channels[c];
        if (ch.playback != (row == 1)) continue;
        const int w = ch.stereoLinked ? 2 : 1;
        if (n < pos + w) return int(c);
        pos += w;
    }
    return -1;
}

// Sets the playing monitor's volume; linked monitors move by the same amount.
template <class S> inline bool remoteMainVolume(S& st, float db) {
    const auto v = monitorBuses(st);
    if (v.empty()) return false;
    const int sel = v[size_t(monitorSelected(st))];
    const float nv = std::min(kMonitorMaxDb, std::max(-120.0f, db)), d = nv - st.buses[size_t(sel)].volumeDb;
    if (d == 0.0f) return false;
    st.buses[size_t(sel)].volumeDb = nv;
    if (st.buses[size_t(sel)].link) for (int i : v) if (i != sel && st.buses[size_t(i)].link) st.buses[size_t(i)].volumeDb = std::min(kMonitorMaxDb, std::max(-120.0f, st.buses[size_t(i)].volumeDb + d));
    return true;
}

// Handles one short MIDI message (status, data1, data2). submixBus is the current submix (the output the channel faders send to).
inline RemoteResult handleRemoteMidi(State& st, RoutingMatrix& rt, int submixBus, const uint8_t* m, int n, MasterMemory* mem = nullptr) {
    RemoteResult r;
    if (n < 3) return r;
    const int type = m[0] & 0xF0, ch = m[0] & 0x0F, d1 = m[1] & 0x7F, d2 = m[2] & 0x7F;
    if (type == 0xB0) {
        if (ch == 0 && d1 == 7) { r.changed = remoteMainVolume(st, remoteCcToDb(d2)); return r; }
        if (ch <= 11 && d1 >= 102 && d1 <= 117) {
            const int row = ch / 4, fader = (ch % 4) * 16 + (d1 - 102), idx = remoteStrip(st, row, fader);
            if (idx < 0) return r;
            const float db = remoteCcToDb(d2);
            if (row == 2) { auto& b = st.buses[size_t(idx)]; b.volumeDb = std::min(kMonitorMaxDb, std::max(-120.0f, db)); r.changed = true; return r; }
            // MIDI control always works in submix mode (22.1); a channel in Trim mode moves its channel fader
            const bool trim = st.channels[size_t(idx)].trim || submixBus < 0 || submixBus >= int(st.buses.size());
            setStripFader(st, rt, idx, submixBus, trim, d2 > 0 ? std::max(db, kFaderMinDb + 0.1f) : kFaderMinDb);   // only value 0 removes the route
            r.changed = true; return r;
        }
        if (ch == 12 && d1 == 102) {   // Trim Gains on/off: all channels
            bool all = !st.channels.empty(); for (auto& c : st.channels) all = all && c.trim;
            for (auto& c : st.channels) c.trim = !all;
            r.changed = true; return r;
        }
        if (ch == 12 && d1 >= 104 && d1 <= 117) {
            const int bus = remoteStrip(st, 2, d1 - 104);
            if (bus >= 0) { r.submixBus = bus; r.trimOff = true; for (auto& c : st.channels) c.trim = false; r.changed = true; }
            return r;
        }
        return r;
    }
    if (type == 0x90 && ch == 0 && d2 > 0) {   // Note On, channel 1; a Note On with velocity 0 is a release and does nothing
        switch (d1) {
            case 93: r.changed = applyMonitorCmd(st, MonitorCmd::DimToggle); return r;
            case 42: { const auto v = monitorBuses(st); if (v.empty()) return r; const bool on = !st.buses[size_t(v[0])].mono; for (int i : v) st.buses[size_t(i)].mono = on; r.changed = true; return r; }
            case 94: r.changed = applyMonitorCmd(st, MonitorCmd::TalkbackToggle); return r;
            case 95: r.changed = applyMonitorCmd(st, MonitorCmd::Recall); return r;
            case 50: r.changed = applyMonitorCmd(st, MonitorCmd::Next); return r;
            case 45: { bool all = !st.channels.empty(); for (auto& c : st.channels) all = all && c.trim; for (auto& c : st.channels) c.trim = !all; r.changed = true; return r; }
            case 44: { MasterMemory tmp; r.changed = toggleMasterMute(st, mem ? *mem : tmp); return r; }
            case 43: { MasterMemory tmp; r.changed = toggleMasterSolo(st, mem ? *mem : tmp); return r; }
            case 62: case 63: case 64: case 65: case 66: {   // Cue Main Out, Cue Phones 1-4: on, and off again
                int b = -1;
                if (d1 == 62) b = crMainIndex(st); else for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].controlRoom && st.buses[i].crRole == d1 - 60) b = int(i);
                if (b < 0) return r;
                st.fn.cueBus = st.fn.cueBus == b ? -1 : b; r.changed = true; return r;
            }
            default: if (d1 >= 54 && d1 <= 61) r.snapshot = d1 - 54; return r;
        }
    }
    return r;
}

}  // namespace wm::mixer
