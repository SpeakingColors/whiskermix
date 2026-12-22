// Fader, mute and solo groups (RME Digiface USB User's Guide 19.3 "Fader" and 19.5.2 "Groups").
//  - Temporary fader group: Shift-click faders to add them; the faders of the group move together, by the same number of dB.
//  - Stored groups: 4 places each for fader, mute and solo groups. Storing takes what is set now (the temporary fader group, the
//    channels muted now, the channels soloed now). Switching a mute or solo group on mutes or solos its members; off releases them.
//    A fader group that is on gangs its members like the temporary group.
// In SUBMIX mode a mute group mutes its channels in the current submix only, as in TotalMix (per-route mute); in FREE mode it uses the
// channel mute, which works on every output.
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "MixerModel.h"
#include "RoutingMatrix.h"
#include "Submix.h"

namespace wm::mixer {

enum GroupKind { kFaderGroup = 0, kMuteGroup = 1, kSoloGroup = 2 };

inline void storeGroup(State& st, int kind, int slot, std::vector<int> members) {
    if (kind < 0 || kind > 2 || slot < 0 || slot > 3) return;
    members.erase(std::remove_if(members.begin(), members.end(), [&](int c) { return c < 0 || c >= int(st.channels.size()); }), members.end());
    std::sort(members.begin(), members.end()); members.erase(std::unique(members.begin(), members.end()), members.end());
    st.groups.members[kind][slot] = members; st.groups.on[kind][slot] = false;
}
// What a store takes for mute and solo groups: the channels muted / soloed now.
inline std::vector<int> mutedNow(const State& st) { std::vector<int> v; for (size_t i = 0; i < st.channels.size(); ++i) if (st.channels[i].mute) v.push_back(int(i)); return v; }
inline std::vector<int> soloedNow(const State& st) { std::vector<int> v; for (size_t i = 0; i < st.channels.size(); ++i) if (st.channels[i].solo) v.push_back(int(i)); return v; }

// Switches a group on or off. Mute / solo groups set their members; returns true when something changed.
inline bool toggleGroup(State& st, int kind, int slot, RoutingMatrix* rt = nullptr, int submixBus = -1) {
    if (kind < 0 || kind > 2 || slot < 0 || slot > 3) return false;
    bool& on = st.groups.on[kind][slot]; on = !on;
    for (int c : st.groups.members[kind][slot]) {
        if (c < 0 || c >= int(st.channels.size())) continue;
        if (kind == kMuteGroup) {
            if (rt && submixBus >= 0 && submixBus < rt->outputs() && c < rt->inputs()) rt->setMuted(c, submixBus, on); else st.channels[size_t(c)].mute = on;
        }
        if (kind == kSoloGroup) st.channels[size_t(c)].solo = on;
    }
    return true;
}

// Channels that move with channel ch: the temporary group (when ch is in it) and every active fader group holding ch.
inline std::vector<int> gangOf(const State& st, int ch, const std::vector<int>& temp) {
    std::vector<int> v;
    auto has = [ch](const std::vector<int>& g) { return std::find(g.begin(), g.end(), ch) != g.end(); };
    if (has(temp)) v.insert(v.end(), temp.begin(), temp.end());
    for (int s = 0; s < 4; ++s) if (st.groups.on[kFaderGroup][s] && has(st.groups.members[kFaderGroup][s])) v.insert(v.end(), st.groups.members[kFaderGroup][s].begin(), st.groups.members[kFaderGroup][s].end());
    std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end()), v.end());
    v.erase(std::remove_if(v.begin(), v.end(), [&](int c) { return c == ch || c < 0 || c >= int(st.channels.size()); }), v.end());
    return v;
}
// Moves the other members of ch's gang by deltaDb (each in its own mode: submix send or channel fader, as its fader shows).
inline void moveGang(State& st, RoutingMatrix& rt, int ch, int submixBus, const std::vector<int>& temp, float deltaDb) {
    if (deltaDb == 0.0f) return;
    for (int c : gangOf(st, ch, temp)) {
        const bool trim = st.channels[size_t(c)].trim;
        const float now = stripFaderDb(st, rt, c, submixBus, trim);
        if (now <= kFaderMinDb && deltaDb < 0.0f) continue;   // already at the bottom
        setStripFader(st, rt, c, submixBus, trim, std::min(6.0f, std::max(kFaderMinDb, now <= kFaderMinDb ? kFaderMinDb + deltaDb : now + deltaDb)));
    }
}
// After channels are added, removed, split or joined: drop members that no longer exist.
inline void sanitizeGroups(State& st) {
    for (auto& k : st.groups.members) for (auto& g : k) g.erase(std::remove_if(g.begin(), g.end(), [&](int c) { return c < 0 || c >= int(st.channels.size()); }), g.end());
}

// Saved form (inside the "cr" block): "kind.slot.on.m-m-m|..." with digits only.
inline std::string groupsToString(const State& st) {
    std::string o;
    for (int k = 0; k < 3; ++k) for (int s = 0; s < 4; ++s) {
        const auto& g = st.groups.members[k][s];
        if (g.empty() && !st.groups.on[k][s]) continue;
        if (!o.empty()) o += "|";
        o += std::to_string(k) + "." + std::to_string(s) + "." + (st.groups.on[k][s] ? "1" : "0") + ".";
        for (size_t i = 0; i < g.size(); ++i) o += (i ? "-" : "") + std::to_string(g[i]);
    }
    return o;
}
inline void groupsFromString(State& st, const std::string& s) {
    st.groups = GroupSet{};
    size_t p = 0;
    while (p < s.size()) {
        size_t e = s.find('|', p); if (e == std::string::npos) e = s.size();
        const std::string t = s.substr(p, e - p); p = e + 1;
        int k = -1, sl = -1, on = 0; size_t i = 0;
        auto num = [&](int& v) { v = 0; bool any = false; while (i < t.size() && t[i] >= '0' && t[i] <= '9' && v < 100000) { v = v * 10 + (t[i] - '0'); ++i; any = true; } return any; };
        if (!num(k) || i >= t.size() || t[i++] != '.' || !num(sl) || i >= t.size() || t[i++] != '.' || !num(on) || i >= t.size() || t[i++] != '.') continue;
        if (k > 2 || sl > 3) continue;
        std::vector<int> m; int c = 0;
        while (i < t.size() && m.size() < 64) { if (!num(c)) break; m.push_back(c); if (i < t.size() && t[i] == '-') ++i; else break; }
        st.groups.members[k][sl] = m; st.groups.on[k][sl] = on != 0;
    }
    sanitizeGroups(st);
}

}  // namespace wm::mixer
