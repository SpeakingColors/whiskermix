// Save and load a mixer state as JSON (workspace files). Small hand-written writer/reader, no dependencies.
// Numbers are written and read without the C locale (always a dot), every loaded value is checked: not-a-number and
// infinite values are dropped, everything is clamped to a safe range, and a damaged or truncated file is refused.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "MixerModel.h"
#include "RoutingMatrix.h"
#include "Groups.h"

namespace wm::mixer {

// EQ and compressor settings are stored as flat "fx*" keys inside each channel object.
#define WM_FX_FIELDS(X) X(lowCutHz) X(lowGain) X(lowFreq) X(midGain) X(midFreq) X(midQ) X(mid2Gain) X(mid2Freq) X(mid2Q) X(highGain) X(highFreq) \
    X(threshDb) X(ratio) X(attackMs) X(releaseMs) X(makeupDb) X(kneeDb)

#define WM_BUS_FIELDS(X) X(reverb.p.decay) X(reverb.p.dampHz) X(reverb.p.preDelayMs) X(reverb.p.size) X(reverb.p.modDepth) X(reverb.p.color) \
    X(reverb.shimmerSemis) X(reverb.shimmerAmount) X(reverb.shimmer2Semis) X(reverb.shimmer2Amount) X(reverb.wetHpHz) X(reverb.wetLpHz) X(reverb.mix) X(delay.timeMs) X(delay.feedback) X(delay.shiftSemis) \
    X(delay.dampHz) X(delay.mix) X(delay.shimmerAmount) X(chorus.rateHz) X(chorus.depth) X(chorus.width) X(chorus.mix)

// Most a state may hold; the audio engine is built for the same numbers (checked there).
constexpr size_t kStateMaxChannels = 64, kStateMaxBuses = 24, kStateMaxName = 64;

inline std::string jsonEscape(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size() && i < kStateMaxName; ++i) {
        const char c = s[i];
        if (static_cast<unsigned char>(c) < 0x20) continue;   // no control characters in a name
        if (c == '"' || c == '\\') o.push_back('\\');
        o.push_back(c);
    }
    return o;
}

namespace detail {
// A number with a fixed count of decimals, always with a dot, whatever the locale. Not-a-number and infinity are written as 0.
inline std::string num(double v, int decimals) {
    if (!std::isfinite(v)) v = 0;
    if (v > 1e9) v = 1e9;
    if (v < -1e9) v = -1e9;
    long long scale = 1; for (int i = 0; i < decimals; ++i) scale *= 10;
    const long long q = std::llround(std::fabs(v) * double(scale));
    char t[64];
    std::snprintf(t, sizeof t, "%s%lld.%0*lld", (v < 0 && q != 0) ? "-" : "", q / scale, decimals, q % scale);
    return t;
}
// Reads a number at p (digits, optional dot, optional exponent), without the C locale. Returns false when there is no number or it is not
// finite; out is then left alone. *stop (when given) is set to the first character after the number.
inline bool parseNum(const char* p, const char* end, float& out, const char** stop = nullptr) {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    const char* q = p; bool neg = false;
    if (q < end && (*q == '-' || *q == '+')) { neg = *q == '-'; ++q; }
    double v = 0; int digits = 0;
    while (q < end && *q >= '0' && *q <= '9') { v = v * 10 + (*q - '0'); ++q; if (++digits > 40) return false; }
    if (q < end && *q == '.') { ++q; double f = 0.1; while (q < end && *q >= '0' && *q <= '9') { v += (*q - '0') * f; f *= 0.1; ++q; if (++digits > 40) return false; } }
    if (digits == 0) return false;
    if (q < end && (*q == 'e' || *q == 'E')) {
        const char* r = q + 1; bool eneg = false; int ex = 0, ed = 0;
        if (r < end && (*r == '-' || *r == '+')) { eneg = *r == '-'; ++r; }
        while (r < end && *r >= '0' && *r <= '9') { ex = ex * 10 + (*r - '0'); ++r; if (++ed > 4) return false; }
        if (ed > 0) { v *= std::pow(10.0, eneg ? -ex : ex); q = r; }
    }
    if (neg) v = -v;
    if (!std::isfinite(v) || std::fabs(v) > 1e9) return false;
    out = float(v); if (stop) *stop = q;
    return true;
}
// Index of the '}' that closes the object opening at p (which must be '{'), skipping strings; npos when the text ends first.
inline size_t objEnd(const std::string& s, size_t p) {
    int depth = 0; bool str = false;
    for (size_t i = p; i < s.size(); ++i) {
        const char c = s[i];
        if (str) { if (c == '\\') ++i; else if (c == '"') str = false; continue; }
        if (c == '"') str = true;
        else if (c == '{') ++depth;
        else if (c == '}') { if (--depth == 0) return i; }
    }
    return std::string::npos;
}
// Value of "key" inside [from, to). Strings come back unescaped (at most kStateMaxName bytes kept).
inline bool field(const std::string& s, size_t from, size_t to, const char* key, std::string& out) {
    const std::string k = std::string("\"") + key + "\":";
    size_t p = s.find(k, from);
    if (p == std::string::npos || p >= to) return false;
    p += k.size();
    if (p >= s.size()) return false;
    if (s[p] == '"') {
        ++p; out.clear();
        while (p < s.size() && p < to && s[p] != '"') {
            if (s[p] == '\\' && p + 1 < s.size()) ++p;
            if (out.size() < kStateMaxName) out.push_back(s[p]);
            ++p;
        }
    } else {
        size_t e = s.find_first_of(",}]", p);
        if (e == std::string::npos || e > to) e = to;
        out = s.substr(p, e - p);
    }
    return true;
}
// Number field clamped to [lo, hi]; dst keeps its value when the field is missing or not a finite number.
inline void numField(const std::string& s, size_t from, size_t to, const char* key, float& dst, float lo, float hi) {
    std::string v; float f;
    if (!field(s, from, to, key, v)) return;
    if (!parseNum(v.c_str(), v.c_str() + v.size(), f)) return;
    dst = f < lo ? lo : f > hi ? hi : f;
}
inline void intField(const std::string& s, size_t from, size_t to, const char* key, int& dst, int lo, int hi) {
    float f = float(dst); numField(s, from, to, key, f, float(lo), float(hi)); dst = int(std::lround(f));
}
inline void boolField(const std::string& s, size_t from, size_t to, const char* key, bool& dst) {
    std::string v; if (field(s, from, to, key, v)) dst = v == "1";
}
}  // namespace detail

inline std::string toJson(const State& st) {
    using detail::num;
    auto b01 = [](bool v) { return v ? "1" : "0"; };
    std::string o = "{\"channels\":[";
    for (size_t i = 0; i < st.channels.size(); ++i) {
        const auto& c = st.channels[i];
        o += i ? ",{" : "{";
        o += "\"name\":\"" + jsonEscape(c.name) + "\",\"gain\":" + num(c.gainDb, 3) + ",\"pan\":" + num(c.pan, 3) + ",\"mute\":" + b01(c.mute) + ",\"solo\":" + b01(c.solo)
           + ",\"phaseL\":" + b01(c.phaseL) + ",\"phaseR\":" + b01(c.phaseR) + ",\"link\":" + b01(c.stereoLinked);
        o += std::string(",\"fxEq\":") + b01(c.fx.eqOn) + ",\"fxComp\":" + b01(c.fx.compOn);
#define X(k) o += ",\"fx_" #k "\":" + num(c.fx.k, 4);
        WM_FX_FIELDS(X)
#undef X
        for (int k = 0; k < wm::engine::kFxKinds; ++k) {   // chain FX: "cx<kind>on" and "cx<kind>p0..3"
            o += ",\"cx" + std::to_string(k) + "on\":" + b01(c.chain.s[k].on);
            for (int q = 0; q < 4; ++q) o += ",\"cx" + std::to_string(k) + "p" + std::to_string(q) + "\":" + num(c.chain.s[k].p[q], 4);
        }
        o += ",\"colour\":" + std::to_string(c.colour) + ",\"width\":" + num(c.width, 3) + ",\"ms\":" + b01(c.midSide) + ",\"fxSend\":" + num(c.fxSendDb, 2) + ",\"cue\":" + b01(c.cue)
           + ",\"trim\":" + b01(c.trim) + ",\"mfo\":" + b01(c.mainFeedOff) + ",\"hide\":" + b01(c.hidden) + ",\"nar\":" + b01(c.narrow) + ",\"hw\":" + std::to_string(c.hwFirst) + ",\"pb\":" + b01(c.playback) + (c.surround ? ",\"sur\":" + std::to_string(c.surround) : std::string()) + ",\"emoji\":\"" + jsonEscape(c.emoji) + "\"}";
    }
    o += "],\"buses\":[";
    for (size_t i = 0; i < st.buses.size(); ++i) {
        const auto& bu = st.buses[i];
        o += i ? ",{" : "{";
        o += "\"name\":\"" + jsonEscape(bu.name) + "\",\"volume\":" + num(bu.volumeDb, 3) + ",\"dim\":" + b01(bu.dim) + ",\"dimDb\":" + num(bu.dimDb, 1) + ",\"mono\":" + b01(bu.mono)
           + ",\"bmute\":" + b01(bu.mute) + ",\"crm\":" + b01(bu.controlRoom) + ",\"crr\":" + std::to_string(bu.crRole) + ",\"bpan\":" + num(bu.pan, 3) + ",\"blink\":" + b01(bu.link)
           + ",\"bsolo\":" + b01(bu.solo) + ",\"rvOn\":" + b01(bu.reverbOn) + ",\"dlOn\":" + b01(bu.delayOn) + ",\"chOn\":" + b01(bu.chorusOn) + ",\"rvType\":" + std::to_string(int(bu.reverb.type))
           + ",\"hw\":" + std::to_string(bu.hwFirst) + ",\"st\":" + b01(bu.stereo) + ",\"fol\":" + std::to_string(bu.followOf) + ",\"fxr\":" + b01(bu.fxReturn)
           + ",\"chk\":" + std::to_string(bu.check) + ",\"polL\":" + b01(bu.polL) + ",\"polR\":" + b01(bu.polR) + ",\"trim\":" + num(bu.trimDb, 2) + ",\"lim\":" + b01(bu.limiter)
           + ",\"own\":" + b01(bu.ownMix) + ",\"tkTo\":" + b01(bu.talkTo) + ",\"noTr\":" + b01(bu.noTrim) + ",\"loop\":" + b01(bu.loopback) + ",\"colour\":" + std::to_string(bu.colour) + ",\"emoji\":\"" + jsonEscape(bu.emoji) + "\",\"hide\":" + b01(bu.hidden) + ",\"nar\":" + b01(bu.narrow)
           + (bu.meterView ? ",\"mtv\":" + std::to_string(bu.meterView) : std::string()) + ",\"rmOn\":" + b01(bu.roomEqOn) + ",\"sub\":" + std::to_string(bu.subBus) + ",\"subOn\":" + b01(bu.subOn) + ",\"subHz\":" + num(bu.subHz, 1) + ",\"subDb\":" + num(bu.subDb, 1);
#define X(k) o += ",\"rm_" #k "\":" + num(bu.room.k, 4);
        WM_FX_FIELDS(X)
#undef X
#define X(k) o += ",\"bx_" #k "\":" + num(bu.k, 4);
        WM_BUS_FIELDS(X)
#undef X
        o += "}";
    }
    const auto& f = st.fn;
    o += "],\"cr\":{\"tb\":" + std::string(b01(f.talkback)) + ",\"lb\":" + b01(f.listenback) + ",\"ext\":" + b01(f.extInput) + ",\"mfx\":" + b01(f.muteFx)
       + ",\"tbIn\":" + std::to_string(f.talkIn) + ",\"lbIn\":" + std::to_string(f.listenIn) + ",\"extIn\":" + std::to_string(f.extIn)
       + ",\"tbDim\":" + num(f.talkDimDb, 1) + ",\"lbDim\":" + num(f.listenDimDb, 1) + ",\"extGain\":" + num(f.extGainDb, 1) + ",\"recall\":" + num(f.recallDb, 1) + ",\"soloBus\":" + std::to_string(f.soloBus) + ",\"cue\":" + std::to_string(f.cueBus) + ",\"grp\":\"" + groupsToString(st) + "\"}";
    return o + "}";
}

// Clamps every value of a state to a safe range (used after loading; harmless on a good state).
inline void sanitizeState(State& st) {
    auto cl = [](float& v, float lo, float hi, float def) { if (!std::isfinite(v)) v = def; v = v < lo ? lo : v > hi ? hi : v; };
    auto clampFx = [&](wm::engine::FxParams& x) {
        const wm::engine::FxParams d;
        cl(x.lowCutHz, 0, 2000, d.lowCutHz); cl(x.lowGain, -24, 24, d.lowGain); cl(x.lowFreq, 20, 20000, d.lowFreq);
        cl(x.midGain, -24, 24, d.midGain); cl(x.midFreq, 20, 20000, d.midFreq); cl(x.midQ, 0.1f, 20, d.midQ);
        cl(x.mid2Gain, -24, 24, d.mid2Gain); cl(x.mid2Freq, 20, 20000, d.mid2Freq); cl(x.mid2Q, 0.1f, 20, d.mid2Q);
        cl(x.highGain, -24, 24, d.highGain); cl(x.highFreq, 20, 20000, d.highFreq);
        cl(x.threshDb, -80, 0, d.threshDb); cl(x.ratio, 1, 40, d.ratio); cl(x.attackMs, 0.01f, 1000, d.attackMs);
        cl(x.releaseMs, 1, 5000, d.releaseMs); cl(x.makeupDb, -24, 36, d.makeupDb); cl(x.kneeDb, 0, 40, d.kneeDb);
    };
    auto hw = [](int& h, bool stereo) { if (h < -1 || h > (stereo ? 32 : 33)) h = -1; };
    for (auto& c : st.channels) {
        cl(c.gainDb, -120, 6, -120); cl(c.pan, -1, 1, 0); cl(c.width, 0, 2, 1); cl(c.fxSendDb, -60, 6, -60);
        if (c.colour < 0 || c.colour > 8) c.colour = 0;
        hw(c.hwFirst, c.stereoLinked);
        if (c.name.size() > kStateMaxName) c.name.resize(kStateMaxName);
        if (c.emoji.size() > kStateMaxName) c.emoji.resize(kStateMaxName);
        clampFx(c.fx);
        for (int k = 0; k < wm::engine::kFxKinds; ++k) for (int q = 0; q < 4; ++q) { const auto& s = wm::engine::fxSpec(k).k[q]; cl(c.chain.s[k].p[q], s.lo, s.hi, s.def); }
    }
    for (auto& b : st.buses) {
        cl(b.volumeDb, -120, 6, -120); cl(b.dimDb, -60, 0, -20); cl(b.pan, -1, 1, 0);
        if (b.crRole < 0 || b.crRole > 15) b.crRole = 0;
        clampFx(b.room); b.room.compOn = false; b.room.eqOn = b.roomEqOn;
        cl(b.chorus.rateHz, 0.05f, 5, 0.6f); cl(b.chorus.depth, 0, 100, 40); cl(b.chorus.width, 0, 100, 100); cl(b.chorus.mix, 0, 100, 50); if (b.colour < 0 || b.colour > 8) b.colour = 0; if (b.emoji.size() > kStateMaxName) b.emoji.resize(kStateMaxName);
        cl(b.subHz, 30, 200, 80); cl(b.subDb, -24, 12, 0);
        hw(b.hwFirst, b.stereo);
        if (b.name.size() > kStateMaxName) b.name.resize(kStateMaxName);
        if (int(b.reverb.type) < 0 || int(b.reverb.type) > int(wm::engine::ReverbType::Velvet)) b.reverb.type = wm::engine::ReverbType::Plate;
        const wm::engine::ReverbSettings rd; const wm::engine::ShimmerDelayParams dd;
        cl(b.reverb.p.decay, 0, 1, rd.p.decay); cl(b.reverb.p.dampHz, 20, 20000, rd.p.dampHz); cl(b.reverb.p.preDelayMs, 0, 500, rd.p.preDelayMs);
        cl(b.reverb.p.size, 0.1f, 10, rd.p.size); cl(b.reverb.p.modDepth, 0, 1, rd.p.modDepth); cl(b.reverb.p.color, -1, 1, rd.p.color);
        cl(b.reverb.shimmerSemis, -24, 24, rd.shimmerSemis); cl(b.reverb.shimmerAmount, 0, 1, rd.shimmerAmount);
        cl(b.reverb.shimmer2Semis, -24, 24, rd.shimmer2Semis); cl(b.reverb.shimmer2Amount, 0, 1, rd.shimmer2Amount);
        cl(b.reverb.wetHpHz, 10, 22050, rd.wetHpHz); cl(b.reverb.wetLpHz, 10, 22050, rd.wetLpHz); cl(b.reverb.mix, 0, 1, rd.mix);
        cl(b.delay.timeMs, 1, 2400, dd.timeMs); cl(b.delay.feedback, 0, 0.98f, dd.feedback); cl(b.delay.shiftSemis, -24, 24, dd.shiftSemis);
        cl(b.delay.dampHz, 20, 20000, dd.dampHz); cl(b.delay.mix, 0, 1, dd.mix); cl(b.delay.shimmerAmount, 0, 1, dd.shimmerAmount);
    }
    auto chIdx = [&](int& i) { if (i < -1 || i >= int(st.channels.size())) i = -1; };
    chIdx(st.fn.talkIn); chIdx(st.fn.listenIn); chIdx(st.fn.extIn);
    if (st.fn.soloBus < -1 || st.fn.soloBus >= int(st.buses.size())) st.fn.soloBus = -1;
    if (st.fn.cueBus < -1 || st.fn.cueBus >= int(st.buses.size())) st.fn.cueBus = -1;
    cl(st.fn.talkDimDb, -60, 0, -20); cl(st.fn.listenDimDb, -60, 0, -20); cl(st.fn.extGainDb, -60, 6, 0); cl(st.fn.recallDb, -120, 6, -10);
    sanitizeBusGroups(st);
    // a sub output must exist, must not be the output itself and must not have a sub of its own
    for (size_t i = 0; i < st.buses.size(); ++i) { int& sb = st.buses[i].subBus; if (sb < -1 || sb >= int(st.buses.size()) || sb == int(i)) sb = -1; }
    for (size_t i = 0; i < st.buses.size(); ++i) { int& sb = st.buses[i].subBus; if (sb >= 0) st.buses[size_t(sb)].subBus = -1; }
}

// Returns false, and leaves st alone, when the text is not a complete state (missing parts, truncated, too many channels or buses).
inline bool fromJson(const std::string& s, State& st) {
    using namespace detail;
    State n;
    const size_t cs = s.find("\"channels\":["), bs = s.find("\"buses\":[");
    if (cs == std::string::npos || bs == std::string::npos || bs < cs) return false;
    for (size_t p = s.find('{', cs + 12); p != std::string::npos && p < bs;) {
        const size_t e = objEnd(s, p);
        if (e == std::string::npos || e > bs) return false;      // truncated or damaged
        if (n.channels.size() >= kStateMaxChannels) return false;
        Channel c; std::string v;
        if (field(s, p, e, "name", v)) c.name = v;
        numField(s, p, e, "gain", c.gainDb, -120, 6); numField(s, p, e, "pan", c.pan, -1, 1);
        boolField(s, p, e, "mute", c.mute); boolField(s, p, e, "solo", c.solo); boolField(s, p, e, "phaseL", c.phaseL); boolField(s, p, e, "phaseR", c.phaseR);
        boolField(s, p, e, "link", c.stereoLinked);
        intField(s, p, e, "colour", c.colour, 0, 8); numField(s, p, e, "width", c.width, 0, 2); boolField(s, p, e, "ms", c.midSide);
        numField(s, p, e, "fxSend", c.fxSendDb, -60, 6); boolField(s, p, e, "cue", c.cue); boolField(s, p, e, "trim", c.trim); boolField(s, p, e, "mfo", c.mainFeedOff); boolField(s, p, e, "hide", c.hidden); boolField(s, p, e, "nar", c.narrow);
        intField(s, p, e, "hw", c.hwFirst, -1, 33); boolField(s, p, e, "pb", c.playback); intField(s, p, e, "sur", c.surround, 0, 3);
        if (field(s, p, e, "emoji", v)) c.emoji = v;
        boolField(s, p, e, "fxEq", c.fx.eqOn); boolField(s, p, e, "fxComp", c.fx.compOn);
#define X(k) numField(s, p, e, "fx_" #k, c.fx.k, -1e6f, 1e6f);
        WM_FX_FIELDS(X)
#undef X
        for (int k = 0; k < wm::engine::kFxKinds; ++k) {
            const std::string base = "cx" + std::to_string(k);
            boolField(s, p, e, (base + "on").c_str(), c.chain.s[k].on);
            for (int q = 0; q < 4; ++q) numField(s, p, e, (base + "p" + std::to_string(q)).c_str(), c.chain.s[k].p[q], -1e6f, 1e6f);
        }
        n.channels.push_back(c);
        p = s.find('{', e + 1);
    }
    bool sawCr = false;   // workspaces saved before the flag existed: the first two buses were the control room
    const size_t busEnd = [&] { size_t q = s.find("],\"cr\":{", bs); return q == std::string::npos ? s.size() : q; }();   // the bus list ends where the control room block starts
    for (size_t p = s.find('{', bs + 9); p != std::string::npos && p < busEnd;) {
        const size_t e = objEnd(s, p);
        if (e == std::string::npos) return false;                // truncated or damaged
        if (n.buses.size() >= kStateMaxBuses) return false;
        Bus b; std::string v;
        if (field(s, p, e, "name", v)) b.name = v;
        numField(s, p, e, "volume", b.volumeDb, -120, 6);
        boolField(s, p, e, "dim", b.dim); numField(s, p, e, "dimDb", b.dimDb, -60, 0); boolField(s, p, e, "mono", b.mono); boolField(s, p, e, "bmute", b.mute);
        numField(s, p, e, "bpan", b.pan, -1, 1); boolField(s, p, e, "blink", b.link); boolField(s, p, e, "bsolo", b.solo);
        if (field(s, p, e, "crm", v)) { b.controlRoom = v == "1"; sawCr = true; }
        intField(s, p, e, "crr", b.crRole, 0, 15);
        boolField(s, p, e, "rvOn", b.reverbOn); boolField(s, p, e, "dlOn", b.delayOn); boolField(s, p, e, "chOn", b.chorusOn);
        { int t = int(b.reverb.type); intField(s, p, e, "rvType", t, 0, int(wm::engine::ReverbType::Velvet)); b.reverb.type = wm::engine::ReverbType(t); }
        intField(s, p, e, "hw", b.hwFirst, -1, 33); boolField(s, p, e, "st", b.stereo);
        intField(s, p, e, "fol", b.followOf, -1, int(kStateMaxBuses));
        boolField(s, p, e, "fxr", b.fxReturn);
        intField(s, p, e, "chk", b.check, 0, 4); boolField(s, p, e, "polL", b.polL); boolField(s, p, e, "polR", b.polR); numField(s, p, e, "trim", b.trimDb, -12, 12); boolField(s, p, e, "lim", b.limiter);
        boolField(s, p, e, "own", b.ownMix); boolField(s, p, e, "tkTo", b.talkTo); boolField(s, p, e, "noTr", b.noTrim); boolField(s, p, e, "loop", b.loopback); intField(s, p, e, "colour", b.colour, 0, 8); if (field(s, p, e, "emoji", v)) b.emoji = v;
        boolField(s, p, e, "hide", b.hidden); boolField(s, p, e, "nar", b.narrow); intField(s, p, e, "mtv", b.meterView, 0, 2); boolField(s, p, e, "rmOn", b.roomEqOn);
        intField(s, p, e, "sub", b.subBus, -1, int(kStateMaxBuses)); boolField(s, p, e, "subOn", b.subOn); numField(s, p, e, "subHz", b.subHz, 30, 200); numField(s, p, e, "subDb", b.subDb, -24, 12);
#define X(k) numField(s, p, e, "rm_" #k, b.room.k, -1e6f, 1e6f);
        WM_FX_FIELDS(X)
#undef X
#define X(k) numField(s, p, e, "bx_" #k, b.k, -1e6f, 1e6f);
        WM_BUS_FIELDS(X)
#undef X
        n.buses.push_back(b);
        p = s.find('{', e + 1);
    }
    {   // control room functions (files written before they existed have none: defaults)
        const size_t cr = s.find("\"cr\":{");
        const size_t ce = cr == std::string::npos ? std::string::npos : s.find('}', cr);
        if (cr != std::string::npos && ce == std::string::npos) return false;   // truncated inside the control room block
        if (cr != std::string::npos && ce != std::string::npos) {
            auto& f = n.fn;
            boolField(s, cr, ce, "tb", f.talkback); boolField(s, cr, ce, "lb", f.listenback); boolField(s, cr, ce, "ext", f.extInput); boolField(s, cr, ce, "mfx", f.muteFx);
            intField(s, cr, ce, "tbIn", f.talkIn, -1, int(kStateMaxChannels)); intField(s, cr, ce, "lbIn", f.listenIn, -1, int(kStateMaxChannels)); intField(s, cr, ce, "extIn", f.extIn, -1, int(kStateMaxChannels));
            numField(s, cr, ce, "tbDim", f.talkDimDb, -60, 0); numField(s, cr, ce, "lbDim", f.listenDimDb, -60, 0); numField(s, cr, ce, "extGain", f.extGainDb, -60, 6); numField(s, cr, ce, "recall", f.recallDb, -120, 6); intField(s, cr, ce, "soloBus", f.soloBus, -1, int(kStateMaxBuses)); intField(s, cr, ce, "cue", f.cueBus, -1, int(kStateMaxBuses));
            {   // groups: digits and . - | only, longer than a name, so read here and not with field()
                const size_t gp = s.find("\"grp\":\"", cr);
                if (gp != std::string::npos && gp < ce) { const size_t a = gp + 7, b = s.find('"', a); if (b != std::string::npos && b <= ce && b - a < 4096) groupsFromString(n, s.substr(a, b - a)); }
            }
        }
    }
    if (!sawCr) for (size_t i = 0; i < n.buses.size() && i < 2; ++i) { n.buses[i].controlRoom = true; n.buses[i].crRole = int(i) + 1; }
    sanitizeState(n);
    st = n;
    return true;
}

namespace detail { inline constexpr const char* kFlagChars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-_"; }
// Workspace file = state + routing matrix. "routing" comes first and holds no nested braces.
inline std::string toJson(const State& st, const RoutingMatrix& rt) {
    std::string g;
    for (size_t i = 0; i < rt.data().size(); ++i) { if (i) g += ","; g += detail::num(rt.data()[i], 2); }
    std::string fl; for (int i = 0; i < rt.inputs(); ++i) for (int o = 0; o < rt.outputs(); ++o) fl += detail::kFlagChars[rt.flags(i, o) & 63];   // per route, see RoutingMatrix: 1 = muted, 2 = phase, 3 = both, higher = crosspoints
    std::string body = toJson(st);   // starts with {"channels"
    return "{\"routing\":{\"in\":" + std::to_string(rt.inputs()) + ",\"out\":" + std::to_string(rt.outputs()) + ",\"f\":\"" + fl + "\",\"g\":[" + g + "]}," + body.substr(1);
}
// Loads state and routing together. On any problem returns false and changes neither. The routing always ends up with one row per
// channel and one column per bus of the loaded state (a file whose matrix has another size is fitted, missing cells are "no route").
inline bool fromJson(const std::string& s, State& st, RoutingMatrix& rt) {
    State ns;
    if (!fromJson(s, ns)) return false;
    const size_t r = s.find("\"routing\":{");
    if (r == std::string::npos) {                // older file: keep the current routing, fitted to the new state
        RoutingMatrix keep = rt; keep.resize(int(ns.channels.size()), int(ns.buses.size()));
        st = ns; rt = keep; return true;
    }
    const size_t re = s.find('}', r);
    if (re == std::string::npos) return false;
    int in = -1, out = -1;
    detail::intField(s, r, re, "in", in, 0, 256); detail::intField(s, r, re, "out", out, 0, 256);
    if (in < 0 || out < 0 || in > int(kStateMaxChannels) || out > int(kStateMaxBuses)) return false;   // corrupt file: never allocate a huge matrix
    const size_t gs = s.find("\"g\":[", r);
    if (gs == std::string::npos || gs > re) return false;
    const size_t ge = s.find(']', gs);
    if (ge == std::string::npos || ge > re) return false;
    RoutingMatrix n(in, out);
    size_t k = 0; const char* p = s.c_str() + gs + 5; const char* end = s.c_str() + ge;
    while (p < end && k < size_t(in) * size_t(out)) {
        float f; const char* stop = nullptr;
        if (!detail::parseNum(p, end, f, &stop)) break;
        n.set(int(k / size_t(out)), int(k % size_t(out)), f < kNoRoute ? kNoRoute : f > 6.0f ? 6.0f : f); ++k;
        p = stop; while (p < end && *p != ',') ++p; if (p < end) ++p;
    }
    const size_t fs = s.find("\"f\":\"", r);
    if (fs != std::string::npos && fs < re) for (size_t q = 0; q < size_t(in) * size_t(out); ++q) { const size_t at = fs + 5 + q; const char* c = at < re ? std::strchr(detail::kFlagChars, s[at]) : nullptr; if (!c || !*c) break; n.setFlags(int(q / size_t(out)), int(q % size_t(out)), int(c - detail::kFlagChars)); }
    n.resize(int(ns.channels.size()), int(ns.buses.size()));
    if (s.find("\"own\":") == std::string::npos)   // files from before 0.6: a monitor that already had a mix of its own keeps it
        for (int b = 0; b < n.outputs(); ++b) { if (b == crMainIndex(ns) || !isMonitorBus(ns, b)) continue; for (int i = 0; i < n.inputs(); ++i) if (n.routed(i, b)) ns.buses[size_t(b)].ownMix = true; }
    st = ns; rt = n;
    return true;
}

}  // namespace wm::mixer
