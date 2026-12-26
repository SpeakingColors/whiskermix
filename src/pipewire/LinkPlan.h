// Works out which PipeWire ports belong together. Pure C++, no PipeWire calls, so tests/link_plan_test.cpp can check it.
// Numbers are PipeWire's global port ids. Port lists are in channel order (index = channel).
#pragma once
#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace wm::pw {

struct StripIn { int hw = -1; bool stereo = false, playback = false; int soft = 0; };   // soft 1 = plays what the "WhiskerMix Chat" device gets
struct BusOut { int hw = -1; bool stereo = true; int role = 0; };   // role 1 = Stream, 2 = Mic, 3 / 4 / 5 = the HDMI output: front, centre and sub, surround
inline bool operator==(const StripIn& a, const StripIn& b) { return a.hw == b.hw && a.stereo == b.stereo && a.playback == b.playback && a.soft == b.soft; }
inline bool operator==(const BusOut& a, const BusOut& b) { return a.hw == b.hw && a.stereo == b.stereo && a.role == b.role; }

struct Ports {
    std::vector<unsigned> stripIn;    // WhiskerMix inputs: 2 per strip (left, right)
    std::vector<unsigned> busOut;     // WhiskerMix outputs: 2 per output (left, right)
    std::vector<unsigned> direct;     // WhiskerMix direct outputs: playback channels 1 to 4 before the faders, for the Digiface's own mixer
    std::vector<unsigned> devIn, devOut;            // the interface: what it plays, what it records
    std::vector<unsigned> computer, computer2, chat;   // what programs play to the WhiskerMix devices (left, right)
    std::vector<unsigned> stream, mic;              // the WhiskerMix devices programs record from (left, right)
    std::vector<unsigned> hdmi;                     // FL FR FC LFE SL SR, 0 = not there
};

// The interface's playback channel of a WhiskerMix output channel. Phones (32, 33) are the last pair at every rate.
inline int deviceChannel(int hw, int count, bool digiface) {
    if (hw < 0) return -1;
    if (hw < 32) { const int last = digiface && count % 8 == 2 ? count - 2 : count; return hw < last ? hw : -1; }
    if (!digiface || count % 8 != 2) return -1;
    const int k = count - 2 + (hw - 32); return k < count ? k : -1;
}

using Link = std::pair<unsigned, unsigned>;   // output port, input port
inline std::set<Link> planLinks(const std::vector<StripIn>& strips, const std::vector<BusOut>& buses, const Ports& p, bool digiface, bool inputs, bool hardwareMix) {
    std::set<Link> l;
    auto at = [](const std::vector<unsigned>& v, int i) { return i >= 0 && i < int(v.size()) ? v[size_t(i)] : 0u; };
    auto add = [&](unsigned o, unsigned i) { if (o && i) l.insert({o, i}); };
    for (int s = 0; s < int(strips.size()); ++s) {
        const auto& d = strips[size_t(s)]; const unsigned L = at(p.stripIn, s * 2), R = at(p.stripIn, s * 2 + 1);
        if (d.playback) {
            if (d.soft == 1) { add(at(p.chat, 0), L); add(at(p.chat, 1), d.stereo ? R : L); continue; }
            if (d.hw < 0 || d.hw > 3) continue;
            const auto& src = d.hw < 2 ? p.computer : p.computer2; const int k = d.hw % 2;
            add(at(src, k), L); if (d.stereo) add(at(src, k + 1), R);
        } else if (inputs && d.hw >= 0) { add(at(p.devOut, d.hw), L); if (d.stereo) add(at(p.devOut, d.hw + 1), R); }
    }
    for (int b = 0; b < int(buses.size()); ++b) {
        const auto& d = buses[size_t(b)]; const unsigned L = at(p.busOut, b * 2), R = at(p.busOut, b * 2 + 1);
        if (d.role == 1) { add(L, at(p.stream, 0)); add(R, at(p.stream, 1)); }
        else if (d.role == 2) { add(L, at(p.mic, 0)); add(R, at(p.mic, 1)); }
        else if (d.role >= 3) { add(L, at(p.hdmi, (d.role - 3) * 2)); add(R, at(p.hdmi, (d.role - 3) * 2 + 1)); }
        else if (d.hw >= 0 && !hardwareMix) {
            const int n = int(p.devIn.size());
            add(L, at(p.devIn, deviceChannel(d.hw, n, digiface))); if (d.stereo) add(R, at(p.devIn, deviceChannel(d.hw + 1, n, digiface)));
        }
    }
    if (hardwareMix) for (int k = 0; k < 4; ++k) add(at(p.direct, k), at(p.devIn, k));   // the Digiface mixes: it gets the playback channels as they are
    return l;
}

inline bool hasText(std::string s, const char* what) { for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c))); return s.find(what) != std::string::npos; }
// The value of "name" in the small JSON text PipeWire keeps for a default device: {"name":"alsa_output..."}
inline std::string nameInJson(const std::string& j) {
    size_t p = j.find("\"name\""); if (p == std::string::npos) return "";
    p = j.find(':', p); if (p == std::string::npos) return ""; p = j.find('"', p); if (p == std::string::npos) return "";
    const size_t e = j.find('"', p + 1); return e == std::string::npos ? "" : j.substr(p + 1, e - p - 1);
}

}  // namespace wm::pw
