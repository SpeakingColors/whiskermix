// OSC feedback: what WhiskerMix sends back to an OSC remote (TouchOSC and the like) so its faders, buttons and names follow the mixer.
// Pure C++. Addresses and value scales from RME's OSC table for TotalMix FX (OscTableTotalMix_121020.xls, "ScaleType" and "ScaleTypeVal"
// columns, page 1): faders 0..1 in the fader curve (see oscFaderToDb), pan 0..1, on/off 0 or 1, names as strings, and for the faders an extra
// "...Val" string in dB. The dB text follows what TotalMix was seen sending (totalmix-volume-control's tests: "-12.1 dB", "-38.2 dB", "-oo"
// for off); for values above 0 dB no sample was seen, WhiskerMix writes "+3.0 dB".
// Meter levels (/1/levelNLeft/Right and their "...Val" texts, "-6.5 dBFS") are in oscLevels(). RME's table does not describe their 0..1 scale;
// WhiskerMix sends 0 at -60 dBFS to 1 at 0 dBFS, evenly in dB. The text form is unambiguous. Not sent: select, pages 2 and 3.
// Like TotalMix (as totalmix-volume-control reports), messages go out in bundles.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "MasterSolo.h"
#include "RemoteOsc.h"
#include "Submix.h"

namespace wm::mixer {

struct OscOut {
    std::string address; bool isString = false; float f = 0.0f; std::string s;
    bool operator==(const OscOut& o) const { return address == o.address && isString == o.isString && (isString ? s == o.s : f == o.f); }
};

// "-12.1 dB", "+3.0 dB", "0.0 dB", or "-oo" for off.
inline std::string oscDbText(float db) {
    if (db <= -119.5f) return "-oo";
    char b[32]; const float r = std::round(db * 10.0f) / 10.0f;
    std::snprintf(b, sizeof b, r > 0.0f ? "+%.1f dB" : "%.1f dB", double(r == 0.0f ? 0.0f : r));
    return b;
}

// Everything the remote should show for the current row, bank and submix (page 1 of the table).
inline std::vector<OscOut> oscFeedback(const State& st, const RoutingMatrix& rt, const OscContext& ctx, int submixBus) {
    std::vector<OscOut> o;
    auto num = [&](const std::string& a, float v) { OscOut m; m.address = a; m.f = v; o.push_back(m); };
    auto str = [&](const std::string& a, const std::string& v) { OscOut m; m.address = a; m.isString = true; m.s = v; o.push_back(m); };
    auto onOff = [&](const std::string& a, bool on) { num(a, on ? 1.0f : 0.0f); };
    const bool sub = submixBus >= 0 && submixBus < int(st.buses.size());
    // strips of the bank
    for (int k = 0; k < OscContext::kBank; ++k) {
        const std::string n = std::to_string(k + 1);
        const int idx = oscStrip(st, ctx.row, ctx.bankStart + k);
        float db = -120.0f, pan = 0.0f; bool mute = false, solo = false; std::string name;
        if (idx >= 0 && ctx.row == 2) { const auto& b = st.buses[size_t(idx)]; db = b.volumeDb; pan = b.pan; mute = b.mute; solo = st.fn.cueBus == idx; name = b.name; }
        else if (idx >= 0) { const auto& c = st.channels[size_t(idx)]; db = stripFaderDb(st, rt, idx, submixBus, c.trim || !sub); pan = c.pan; mute = c.mute; solo = c.solo; name = c.name; }
        num("/1/volume" + n, idx >= 0 && db > -119.5f ? dbToOscFader(db) : 0.0f);
        str("/1/volume" + n + "Val", idx >= 0 ? oscDbText(db) : "");
        num("/1/pan" + n, idx >= 0 ? std::min(1.0f, std::max(0.0f, (pan + 1.0f) * 0.5f)) : 0.5f);
        onOff("/1/mute/1/" + n, mute); onOff("/1/solo/1/" + n, solo);
        str("/1/trackname" + n, name);
    }
    str("/1/labelSubmix", sub ? st.buses[size_t(submixBus)].name : "");
    // monitor section: the playing monitor
    const auto mv = monitorBuses(st);
    if (!mv.empty()) {
        const auto& b = st.buses[size_t(mv[size_t(monitorSelected(st))])];
        num("/1/mastervolume", b.volumeDb > -119.5f ? dbToOscFader(b.volumeDb) : 0.0f);
        str("/1/mastervolumeVal", oscDbText(b.volumeDb));
        onOff("/1/mainDim", b.dim); onOff("/1/mainSpeakerB", monitorSelected(st) != 0); onOff("/1/mainMono", st.buses[size_t(mv[0])].mono);
    }
    onOff("/1/mainMuteFx", st.fn.muteFx); onOff("/1/mainExtIn", st.fn.extInput); onOff("/1/mainTalkback", st.fn.talkback);
    onOff("/1/globalMute", anyChannelMute(st)); onOff("/1/globalSolo", anyChannelSolo(st));
    bool allTrim = !st.channels.empty(); for (const auto& c : st.channels) allTrim = allTrim && c.trim;
    onOff("/1/trim", allTrim);
    return o;
}

// Peak levels of the strips of the bank. level(isBus, index, side) gives dBFS.
template <class F> inline std::vector<OscOut> oscLevels(const State& st, const OscContext& ctx, F&& level) {
    std::vector<OscOut> o;
    for (int k = 0; k < OscContext::kBank; ++k) for (int side = 0; side < 2; ++side) {
        const int idx = oscStrip(st, ctx.row, ctx.bankStart + k); const bool bus = ctx.row == 2;
        const bool two = idx >= 0 && (bus ? st.buses[size_t(idx)].stereo : st.channels[size_t(idx)].stereoLinked);
        const float db = idx >= 0 ? level(bus, idx, two ? side : 0) : -120.0f; const std::string a = "/1/level" + std::to_string(k + 1) + (side ? "Right" : "Left");
        OscOut m; m.address = a; m.f = std::min(1.0f, std::max(0.0f, std::round((db + 60.0f) / 60.0f * 1000.0f) / 1000.0f)); o.push_back(m);
        char b[32]; if (db <= -119.5f) std::snprintf(b, sizeof b, "-oo"); else std::snprintf(b, sizeof b, "%.1f dBFS", double(db));
        OscOut t; t.address = a + "Val"; t.isString = true; t.s = b; o.push_back(t);
    }
    return o;
}

// Keeps what was sent last, so only changes go out. clear() makes the next call send everything again (new remote, new bank, now and then).
class OscFeedbackCache {
public:
    std::vector<OscOut> changed(const std::vector<OscOut>& all) {
        std::vector<OscOut> out;
        for (const auto& m : all) { auto it = last_.find(m.address); if (it == last_.end() || !(it->second == m)) { out.push_back(m); last_[m.address] = m; } }
        return out;
    }
    void clear() { last_.clear(); }
private:
    std::map<std::string, OscOut> last_;
};

namespace oscdetail {
inline void putStr(std::vector<uint8_t>& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); do b.push_back(0); while (b.size() % 4); }
inline void put32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back(uint8_t(v >> (i * 8))); }
}
// One OSC message (",f" or ",s").
inline std::vector<uint8_t> encodeOscMessage(const OscOut& m) {
    std::vector<uint8_t> b; oscdetail::putStr(b, m.address); oscdetail::putStr(b, m.isString ? ",s" : ",f");
    if (m.isString) oscdetail::putStr(b, m.s);
    else { uint32_t u; static_assert(sizeof u == sizeof m.f, "float size"); std::memcpy(&u, &m.f, 4); oscdetail::put32(b, u); }
    return b;
}
// Bundles ("#bundle", time tag 1 = now) of at most maxBytes each, so every packet fits a UDP datagram on a normal network.
inline std::vector<std::vector<uint8_t>> encodeOscBundles(const std::vector<OscOut>& msgs, size_t maxBytes = 1400) {
    std::vector<std::vector<uint8_t>> out; std::vector<uint8_t> cur;
    auto start = [&] { cur.clear(); oscdetail::putStr(cur, "#bundle"); oscdetail::put32(cur, 0); oscdetail::put32(cur, 1); };
    start(); const size_t empty = cur.size();
    for (const auto& m : msgs) {
        const auto e = encodeOscMessage(m);
        if (cur.size() > empty && cur.size() + 4 + e.size() > maxBytes) { out.push_back(cur); start(); }
        oscdetail::put32(cur, uint32_t(e.size())); cur.insert(cur.end(), e.begin(), e.end());
    }
    if (cur.size() > empty) out.push_back(cur);
    return out;
}

}  // namespace wm::mixer
