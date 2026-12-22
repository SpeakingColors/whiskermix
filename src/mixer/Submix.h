// Submix workflow, as in TotalMix FX (RME Digiface USB User's Guide 19.3 and 21.2 to 21.4): an output is selected as the current submix and the
// channel faders show and set each channel's level in that output's mix. With Trim on, a channel's fader moves its level in every mix at once
// (the channel fader). Copy, mirror and clear work on one submix. Pure C++.
#pragma once
#include <algorithm>
#include "MixerModel.h"
#include "RoutingMatrix.h"

namespace wm::mixer {

constexpr float kFaderMinDb = -60.0f;   // a fader at its bottom means "not routed"

// What a channel strip's fader shows: the channel's send to the submix bus, or the channel fader when there is no submix or Trim is on.
inline float stripFaderDb(const State& st, const RoutingMatrix& rt, int ch, int submixBus, bool trim) {
    if (submixBus < 0 || trim || submixBus >= rt.outputs() || ch < 0 || ch >= rt.inputs()) return st.channels[size_t(ch)].gainDb;
    return rt.routed(ch, submixBus) ? rt.get(ch, submixBus) : -120.0f;
}
// Moves a channel strip's fader. In a submix this sets the send (at the bottom it removes the route); with Trim or no submix it sets the channel fader.
inline void setStripFader(State& st, RoutingMatrix& rt, int ch, int submixBus, bool trim, float db) {
    db = std::min(6.0f, std::max(-120.0f, db));
    if (ch < 0 || ch >= int(st.channels.size())) return;
    if (submixBus < 0 || trim || submixBus >= rt.outputs() || ch >= rt.inputs()) { st.channels[size_t(ch)].gainDb = db; return; }
    rt.set(ch, submixBus, db <= kFaderMinDb ? kNoRoute : db);
}
// Copies the whole mix of output `from` onto output `to` (a one-time copy, 21.2).
inline void copySubmix(RoutingMatrix& rt, int from, int to) {
    if (from < 0 || to < 0 || from >= rt.outputs() || to >= rt.outputs() || from == to) return;
    for (int i = 0; i < rt.inputs(); ++i) { rt.set(i, to, rt.get(i, from)); rt.setFlags(i, to, rt.flags(i, from)); }
}
// Removes every route to output `bus` (21.4).
inline void clearSubmix(RoutingMatrix& rt, int bus) {
    if (bus < 0 || bus >= rt.outputs()) return;
    for (int i = 0; i < rt.inputs(); ++i) { rt.set(i, bus, kNoRoute); rt.setFlags(i, bus, 0); }
}
// Mirror (21.3): output `to` plays exactly what `from` plays, kept in step by the caller after each change (here: a copy plus the bus level).
inline void mirrorSubmix(State& st, RoutingMatrix& rt, int from, int to) {
    copySubmix(rt, from, to);
    if (from >= 0 && to >= 0 && from < int(st.buses.size()) && to < int(st.buses.size())) { st.buses[size_t(to)].volumeDb = st.buses[size_t(from)].volumeDb; st.buses[size_t(to)].mute = st.buses[size_t(from)].mute; }
}
// The sends of one channel to every output, for copy, paste and clear in the channel's menu (TotalMix 21.5).
struct ChannelSends { std::vector<float> db; std::vector<int> flags; bool empty() const { return db.empty(); } };
inline ChannelSends copySends(const RoutingMatrix& rt, int ch) {
    ChannelSends s; if (ch < 0 || ch >= rt.inputs()) return s;
    for (int o = 0; o < rt.outputs(); ++o) { s.db.push_back(rt.get(ch, o)); s.flags.push_back(rt.flags(ch, o)); }
    return s;
}
inline void pasteSends(RoutingMatrix& rt, int ch, const ChannelSends& s) {
    if (ch < 0 || ch >= rt.inputs()) return;
    for (int o = 0; o < rt.outputs() && o < int(s.db.size()); ++o) { rt.set(ch, o, s.db[size_t(o)]); rt.setFlags(ch, o, s.flags[size_t(o)]); }
}
inline void clearSends(RoutingMatrix& rt, int ch) { if (ch >= 0 && ch < rt.inputs()) for (int o = 0; o < rt.outputs(); ++o) { rt.set(ch, o, kNoRoute); rt.setFlags(ch, o, 0); } }
// Solo works in the current submix only (19.3): with soloBus set, a solo silences the other channels on that output (and on the outputs that
// follow it) and leaves every other output alone. soloBus = -1: solo works on all outputs (FREE mode).
template <class S> inline bool soloAppliesTo(const S& st, int bus) {
    const int sb = st.fn.soloBus;   // an output that no longer exists counts as "no current submix": solo applies everywhere
    return sb < 0 || sb >= int(st.buses.size()) || busReference(st, bus) == busReference(st, sb);
}

}  // namespace wm::mixer
