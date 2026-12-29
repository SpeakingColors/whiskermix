// Which outputs are the speakers A, B, C, D ...: any output can become one, change its letter or stop being one, from one speaker up to eight.
// Pure C++, tests/speakers_test.cpp checks it.
#pragma once
#include <algorithm>
#include <vector>
#include "Layout.h"
#include "Submix.h"

namespace wm::mixer {

constexpr int kMaxSpeakers = 8;   // A to H

inline int speakerRank(const State& st, int bus) { const auto v = monitorBuses(st); for (size_t k = 0; k < v.size(); ++k) if (v[k] == bus) return int(k); return -1; }

// The output that plays on the screen or receiver (HDMI, TV_AC3) instead of a socket of the interface. STREAM and CHAT MIC are software outputs too, but programs record those.
inline bool isScreenBus(const State& st, int b) {
    if (b < 0 || b >= int(st.buses.size())) return false;
    const auto& x = st.buses[size_t(b)]; if (x.hwFirst >= 0 || x.followOf >= 0) return false;
    return isMonitorBus(st, b) || !surroundCompanions(st, b).empty() || x.name == "HDMI" || x.name == "System out";
}
inline int screenBus(const State& st) {
    for (int b : monitorBuses(st)) if (st.buses[size_t(b)].hwFirst < 0) return b;
    for (int b = 0; b < int(st.buses.size()); ++b) if (isScreenBus(st, b)) return b;
    return -1;
}
// Can this output be a speaker: a socket of the interface, or the screen output (one of those).
inline bool canBeSpeaker(const State& st, int b) {
    if (b < 0 || b >= int(st.buses.size()) || st.buses[size_t(b)].followOf >= 0) return false;
    return st.buses[size_t(b)].hwFirst >= 0 || screenBus(st) == b;
}

// Makes output `bus` speaker number `rank` (0 = A, 1 = B, ...), or no speaker at all (rank < 0).
//  - A letter that is taken: a speaker swaps with the one that has it, any other output replaces it.
//  - The letters stay without gaps: without B, C becomes B.
//  - The Main mix belongs to speaker A and moves along when another output becomes A. An output that stops being a speaker starts with an empty
//    mix, so it goes silent; only a mix of its own (Own mix) stays with it.
//  - A new speaker takes over dim, mono and link from the others and is never louder than the speaker that plays.
// The last speaker cannot be removed. Returns false when nothing changed.
inline bool setSpeaker(State& st, RoutingMatrix& rt, int bus, int rank) {
    if (bus < 0 || bus >= int(st.buses.size())) return false;
    const auto before = monitorBuses(st); auto v = before; const int pos = speakerRank(st, bus), n = int(v.size());
    if (rank < 0) { if (pos < 0 || n < 2) return false; v.erase(v.begin() + pos); }
    else if (!canBeSpeaker(st, bus)) return false;
    else if (pos >= 0) { rank = std::min(rank, n - 1); if (rank == pos) return false; std::swap(v[size_t(pos)], v[size_t(rank)]); }
    else if (rank < n) v[size_t(rank)] = bus;
    else { if (n >= kMaxSpeakers) return false; v.push_back(bus); }

    const int sel = monitorSelected(st), oldPlaying = sel >= 0 ? before[size_t(sel)] : -1, oldMain = n > 0 ? before[0] : -1;
    auto in = [](const std::vector<int>& l, int b) { return std::find(l.begin(), l.end(), b) != l.end(); };
    for (int b : v) if (!in(before, b)) {
        auto& x = st.buses[size_t(b)]; x.ownMix = false;
        if (oldPlaying >= 0) { const auto& p = st.buses[size_t(oldPlaying)]; x.dim = p.dim; x.dimDb = p.dimDb; x.mono = p.mono; x.link = p.link; x.volumeDb = std::min(x.volumeDb, p.volumeDb); }
        if (oldMain < 0) continue;
        for (auto& o : st.buses) if (o.subBus == b) o.subBus = -1;   // it was a subwoofer output
    }
    const int main = v[0];
    if (oldMain >= 0 && main != oldMain) {
        const bool swapOwn = in(v, oldMain) && st.buses[size_t(main)].ownMix; RoutingMatrix keep = rt;
        copySubmix(rt, oldMain, main); st.buses[size_t(main)].ownMix = false; st.buses[size_t(oldMain)].ownMix = swapOwn;
        if (swapOwn) for (int i = 0; i < rt.inputs(); ++i) { rt.set(i, oldMain, keep.get(i, main)); rt.setFlags(i, oldMain, keep.flags(i, main)); }
        else clearSubmix(rt, oldMain);
        if (st.fn.soloBus == oldMain) st.fn.soloBus = main;
    }
    for (int b : before) if (!in(v, b)) {
        auto& x = st.buses[size_t(b)]; x.controlRoom = false; x.crRole = 0; x.solo = x.link = x.dim = x.mono = false; x.subBus = -1;
        if (!x.ownMix) clearSubmix(rt, b);
        x.ownMix = false;
    }
    int plays = 0; for (size_t k = 0; k < v.size(); ++k) if (v[k] == oldPlaying) plays = int(k);
    if (!in(v, oldPlaying) && sel >= 0) plays = std::min(sel, int(v.size()) - 1);
    for (size_t k = 0; k < v.size(); ++k) { auto& x = st.buses[size_t(v[k])]; x.controlRoom = true; x.crRole = monitorRoleForRank(int(k)); x.solo = int(k) == plays; x.hidden = false; }
    return true;
}

// Sockets of an output: a stereo pair, or one mono speaker on the left (odd) or right (even) socket of that pair.
enum class Sockets { Stereo, MonoLeft, MonoRight };
inline Sockets socketsOf(const Bus& b) { return b.stereo ? Sockets::Stereo : b.hwFirst % 2 ? Sockets::MonoRight : Sockets::MonoLeft; }
inline bool canUseSockets(const State& st, int bus, Sockets s) {
    if (bus < 0 || bus >= int(st.buses.size()) || st.buses[size_t(bus)].hwFirst < 0) return false;
    const int base = st.buses[size_t(bus)].hwFirst / 2 * 2, lo = base + (s == Sockets::MonoRight ? 1 : 0), hi = base + (s == Sockets::MonoLeft ? 0 : 1);
    for (size_t i = 0; i < st.buses.size(); ++i) { const auto& o = st.buses[i]; if (int(i) != bus && o.hwFirst >= 0 && o.hwFirst <= hi && o.hwFirst + (o.stereo ? 1 : 0) >= lo) return false; }
    return true;
}
inline bool setSockets(State& st, int bus, Sockets s) {
    if (!canUseSockets(st, bus, s) || socketsOf(st.buses[size_t(bus)]) == s) return false;
    auto& b = st.buses[size_t(bus)]; const bool autoName = b.name == ioName(b.hwFirst, b.stereo);
    b.hwFirst = b.hwFirst / 2 * 2 + (s == Sockets::MonoRight ? 1 : 0); b.stereo = s == Sockets::Stereo;
    if (autoName) b.name = ioName(b.hwFirst, b.stereo);
    return true;
}

}  // namespace wm::mixer
