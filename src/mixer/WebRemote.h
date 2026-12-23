// Phone remote: a small web page any phone or tablet on the same network can open to work the mixer (faders of the chosen mix, mute, solo,
// monitor volume, dim, mono, talkback, monitor choice, snapshots). Off by default; every request needs the six digit code from Settings.
// This file is the part without sockets: request parsing, the state as JSON and the commands. The app owns the listener (app/WebRemoteServer.h).
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#include "MasterSolo.h"
#include "MixerModel.h"
#include "StateJson.h"
#include "Submix.h"

namespace wm::mixer {

struct HttpRequest { std::string method, path, code, body; bool complete = false, bad = false; };
constexpr size_t kHttpMax = 8192;

// Parses what arrived so far. complete = headers and body are all there; bad = not a request this server answers.
inline HttpRequest parseHttp(const std::string& d) {
    HttpRequest r; if (d.size() > kHttpMax) { r.bad = true; return r; }
    const size_t he = d.find("\r\n\r\n"); if (he == std::string::npos) return r;
    const size_t l1 = d.find("\r\n"), a = d.find(' '), b = a == std::string::npos ? a : d.find(' ', a + 1);
    if (a == std::string::npos || b == std::string::npos || b > l1) { r.bad = true; return r; }
    r.method = d.substr(0, a); r.path = d.substr(a + 1, b - a - 1); size_t len = 0;
    if (r.method != "GET" && r.method != "POST") { r.bad = true; return r; }
    for (size_t p = l1 + 2; p < he + 2;) {
        const size_t e = d.find("\r\n", p); std::string h = d.substr(p, e - p); p = e + 2; const size_t c = h.find(':'); if (c == std::string::npos) continue;
        std::string k = h.substr(0, c), v = h.substr(c + 1); for (auto& x : k) if (x >= 'A' && x <= 'Z') x = char(x + 32); while (!v.empty() && v[0] == ' ') v.erase(0, 1);
        if (k == "x-code") r.code = v.substr(0, 16); else if (k == "content-length") { if (v.empty() || v.size() > 5 || v.find_first_not_of("0123456789") != std::string::npos) { r.bad = true; return r; } len = size_t(std::atoi(v.c_str())); }
    }
    if (len > kHttpMax) { r.bad = true; return r; }
    if (d.size() < he + 4 + len) return r;
    r.body = d.substr(he + 4, len); r.complete = true; return r;
}

// The whole mixer as the page needs it. level(isBus, index) = peak in dBFS.
inline std::string webState(const State& st, const RoutingMatrix& rt, const std::vector<std::string>& snaps, const std::string& status, const std::function<float(bool, int)>& level) {
    auto n = [](float v) { char b[24]; std::snprintf(b, sizeof b, "%.1f", double(std::isfinite(v) ? std::max(-120.0f, v) : -120.0f)); for (char* c = b; *c; ++c) if (*c == ',') *c = '.'; return std::string(b); };
    std::string o = "{\"st\":\"" + jsonEscape(status) + "\",\"ch\":[";
    for (int c = 0; c < int(st.channels.size()); ++c) {
        const auto& ch = st.channels[size_t(c)]; if (c) o += ",";
        o += "{\"n\":\"" + jsonEscape(ch.name) + "\",\"p\":" + (ch.playback ? "1" : "0") + ",\"h\":" + (ch.hidden ? "1" : "0") + ",\"m\":" + (ch.mute ? "1" : "0") + ",\"s\":" + (ch.solo ? "1" : "0") + ",\"t\":" + (ch.trim ? "1" : "0") + ",\"g\":" + n(ch.gainDb) + ",\"l\":" + n(level(false, c)) + ",\"f\":[";
        for (int b = 0; b < rt.outputs(); ++b) { if (b) o += ","; const int q = b < int(st.buses.size()) ? mixSource(st, b) : b; o += c < rt.inputs() && rt.routed(c, q) ? n(rt.get(c, q)) : "-120"; }
        o += "]}";
    }
    o += "],\"bus\":[";
    for (int b = 0; b < int(st.buses.size()); ++b) { const auto& bu = st.buses[size_t(b)]; if (b) o += ","; o += "{\"n\":\"" + jsonEscape(bu.name) + "\",\"v\":" + n(bu.volumeDb) + ",\"m\":" + (bu.mute ? "1" : "0") + ",\"h\":" + (bu.hidden || bu.followOf >= 0 ? "1" : "0") + ",\"l\":" + n(level(true, b)) + "}"; }
    o += "],\"mon\":["; const auto mons = monitorBuses(st); for (size_t k = 0; k < mons.size(); ++k) o += (k ? "," : "") + std::to_string(mons[k]);
    o += "],\"sel\":" + std::to_string(monitorSelected(st)) + ",\"dim\":" + (!mons.empty() && st.buses[size_t(mons[size_t(monitorSelected(st))])].dim ? "1" : "0") + ",\"mono\":" + (!mons.empty() && st.buses[size_t(mons[0])].mono ? "1" : "0") + ",\"talk\":" + (st.fn.talkback ? "1" : "0") + ",\"snap\":[";
    for (size_t i = 0; i < snaps.size(); ++i) o += (i ? ",\"" : "\"") + jsonEscape(snaps[i]) + "\"";
    return o + "]}";
}

struct WebResult { bool changed = false; std::string snapshot; };
// One command per line: "f <channel> <output> <dB>", "m|s <channel> <0|1>", "v <output> <dB>", "bm <output> <0|1>", "mon <n>", "dim|mono|talk <0|1>",
// "recall", "snap <name>". Anything else is ignored. The maximum monitor volume from Settings holds here too.
inline WebResult webCommand(State& st, RoutingMatrix& rt, const std::string& line) {
    WebResult r; std::vector<std::string> w; for (size_t p = 0; p < line.size();) { size_t e = line.find(' ', p); if (e == std::string::npos) e = line.size(); if (e > p) w.push_back(line.substr(p, e - p)); p = e + 1; }
    if (w.empty()) return r;
    auto num = [&](size_t i, float& v) { return i < w.size() && detail::parseNum(w[i].c_str(), w[i].c_str() + w[i].size(), v) && std::isfinite(v); };
    float a = 0, b = 0, c = 0; const int nc = int(st.channels.size()), nb = int(st.buses.size());
    if (w[0] == "snap") { r.snapshot = line.size() > 5 ? line.substr(5) : std::string(); return r; }
    if (w[0] == "recall") { r.changed = applyMonitorCmd(st, MonitorCmd::Recall); return r; }
    if (!num(1, a)) return r;
    const int i = a < -1.0f || a > 1000.0f ? -1 : int(a);
    if (w[0] == "f" && num(2, b) && num(3, c) && i >= 0 && i < nc && b >= 0 && b < float(nb)) {
        const int bus = int(b), q = mixSource(st, bus); if (q != bus && q < rt.outputs()) { copySubmix(rt, q, bus); st.buses[size_t(bus)].ownMix = true; }
        setStripFader(st, rt, i, bus, st.channels[size_t(i)].trim, c); r.changed = true;
    } else if (w[0] == "m" && num(2, b) && i >= 0 && i < nc) { st.channels[size_t(i)].mute = b > 0.5f; r.changed = true; }
    else if (w[0] == "s" && num(2, b) && i >= 0 && i < nc) { st.channels[size_t(i)].solo = b > 0.5f; r.changed = true; }
    else if (w[0] == "v" && num(2, b) && i >= 0 && i < nb) { st.buses[size_t(i)].volumeDb = b <= -59.9f ? -120.0f : std::min(b, isMonitorBus(st, i) ? std::min(kMonitorMaxDb, st.fn.monitorCapDb) : kMonitorMaxDb); r.changed = true; }
    else if (w[0] == "bm" && num(2, b) && i >= 0 && i < nb) { st.buses[size_t(i)].mute = b > 0.5f; r.changed = true; }
    else if (w[0] == "mon") r.changed = selectMonitor(st, i);
    else if (w[0] == "talk") { st.fn.talkback = i > 0; r.changed = true; }
    else if (w[0] == "dim" || w[0] == "mono") { for (int k : monitorBuses(st)) (w[0] == "dim" ? st.buses[size_t(k)].dim : st.buses[size_t(k)].mono) = i > 0; r.changed = true; }
    return r;
}

// Refuses for ten seconds after five wrong codes in a row, so the six digits cannot be tried out.
class CodeGuard {
public:
    enum Answer { Ok, Wrong, Locked };
    Answer check(const std::string& given, const std::string& code, long long nowMs) {
        if (nowMs < until_) return Locked;
        if (code.size() == 6 && given == code) { wrong_ = 0; return Ok; }
        if (++wrong_ >= 5) { wrong_ = 0; until_ = nowMs + 10000; }
        return Wrong;
    }
private:
    int wrong_ = 0; long long until_ = 0;
};

}  // namespace wm::mixer
