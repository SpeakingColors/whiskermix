// Master mute and solo, exclusive solo, Cue and PFL (RME Digiface USB User's Guide 19.3, 19.5 "Global Mute Solo", 19.7.1).
//  - The master Mute / Solo button switches all mutes / solos off, and a second press switches the same ones on again.
//  - Exclusive solo: only one solo at a time.
//  - Cue on an output strip: that output's mix plays on the Cue/PFL destination (Assign, "Cue/PFL to"; the playing monitor when none
//    is assigned). Only one output is cued at a time.
//  - PFL (Settings, Solo mode "PFL (live)"): a soloed channel plays pre-fader on the Cue/PFL destination instead of soloing in place.
#pragma once
#include <vector>
#include "MixerModel.h"

namespace wm::mixer {

struct MasterMemory { std::vector<int> mutes, solos; };   // what the master buttons switched off (runtime only)

inline bool anyChannelMute(const State& st) { for (auto& c : st.channels) if (c.mute) return true; return false; }
inline bool anyChannelSolo(const State& st) { for (auto& c : st.channels) if (c.solo) return true; return false; }

// Returns true when something changed.
inline bool toggleMasterMute(State& st, MasterMemory& mem) {
    if (anyChannelMute(st)) { mem.mutes.clear(); for (size_t i = 0; i < st.channels.size(); ++i) if (st.channels[i].mute) { mem.mutes.push_back(int(i)); st.channels[i].mute = false; } return true; }
    bool any = false; for (int i : mem.mutes) if (i >= 0 && i < int(st.channels.size())) { st.channels[size_t(i)].mute = true; any = true; }
    return any;
}
inline bool toggleMasterSolo(State& st, MasterMemory& mem) {
    if (anyChannelSolo(st)) { mem.solos.clear(); for (size_t i = 0; i < st.channels.size(); ++i) if (st.channels[i].solo) { mem.solos.push_back(int(i)); st.channels[i].solo = false; } return true; }
    bool any = false; for (int i : mem.solos) if (i >= 0 && i < int(st.channels.size())) { st.channels[size_t(i)].solo = true; any = true; }
    return any;
}
inline void setSolo(State& st, int c, bool on, bool exclusive) {
    if (c < 0 || c >= int(st.channels.size())) return;
    if (on && exclusive) for (auto& x : st.channels) x.solo = false;
    st.channels[size_t(c)].solo = on;
}
// Cue button of output b: on (and every other cue off), or off when it was on.
inline void toggleCue(State& st, int b) { if (b < 0 || b >= int(st.buses.size())) return; st.fn.cueBus = st.fn.cueBus == b ? -1 : b; }

// Where Cue and PFL play: the output assigned "Cue/PFL to" (control room role 7), else the playing monitor (playingMonitor, -1 = none).
template <class S> inline int cueDestination(const S& st, int playingMonitor) {
    for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].controlRoom && st.buses[i].crRole == 7) return int(i);
    return playingMonitor;
}

}  // namespace wm::mixer
