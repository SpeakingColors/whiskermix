// The features added for TotalMix parity in 0.6.0: per-route mute and phase, No Trim, talkback per output, DAW mode, room EQ,
// subwoofer crossover, expander, auto level, limiter lookahead, snapshots with routing, send copy / paste.
#include <cassert>
#include <cstdio>
#include <vector>
#include "../src/engine/AudioEngine.h"
#include "../src/mixer/StateJson.h"
#include "../src/mixer/Groups.h"
using namespace wm; using namespace wm::mixer;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)
struct Rig {
    Mixer m; RoutingMatrix rt; engine::AudioEngine e; int nb; std::vector<std::vector<float>> in, out; double ph = 0; float hz = 1000; std::vector<double> acc = std::vector<double>(48); int cnt = 0;
    Rig(int c, int b) : m(c, b), rt(c, b), e(m, rt), nb(b), in(64, std::vector<float>(512)), out(48, std::vector<float>(512)) {}
    void run(int blocks) {
        e.sync(); std::vector<const float*> ip; std::vector<float*> op; for (auto& v : in) ip.push_back(v.data()); for (auto& v : out) op.push_back(v.data());
        std::fill(acc.begin(), acc.end(), 0.0); cnt = 0;
        for (int k = 0; k < blocks; ++k) { for (int i = 0; i < 512; ++i) { const float s = 0.5f * float(std::sin(ph)); ph += 6.283185307 * hz / 48000; for (auto& v : in) v[size_t(i)] = s; } e.process(ip.data(), op.data(), 512);
            if (k >= blocks / 2) { cnt += 512; for (size_t o = 0; o < 48; ++o) for (float x : out[o]) acc[o] += double(x) * x; } }
    }
    float rms(int o) { return float(std::sqrt(acc[size_t(o)] / std::max(1, cnt))); }   // over the second half of the last run
    float db(int o) { return 20 * std::log10(rms(o) + 1e-9f); }
};
int main() {
    { Rig r(2, 2); r.rt.set(0, 0, 0); r.rt.set(0, 1, 0); r.run(2 * 40); const float on = r.rms(0); CHECK(on > 0.1f);
      r.rt.setMuted(0, 0, true); r.run(2 * 40); CHECK(r.rms(0) < 1e-5f && std::fabs(r.rms(2) - on) < 1e-3f);   // only that route
      CHECK(r.rt.get(0, 0) == 0.0f); r.rt.setMuted(0, 0, false); r.rt.setInverted(0, 0, true); r.run(2 * 40);
      for (int i = 0; i < 512; ++i) CHECK(std::fabs(r.out[0][size_t(i)] + r.out[2][size_t(i)]) < 1e-3f); }
    { Rig r(1, 2); r.rt.set(0, 0, 0); r.rt.set(0, 1, 0); r.m.state().buses[1].noTrim = true; r.m.state().channels[0].gainDb = -20; r.run(2 * 60);
      CHECK(std::fabs(r.db(2) - r.db(0) - 20) < 0.1f); r.m.state().channels[0].mute = true; r.run(2 * 60); CHECK(r.rms(2) < 1e-5f); }
    { Rig r(2, 2); auto& s = r.m.state(); s.channels[0].playback = true; s.channels[0].stereoLinked = false; s.channels[0].hwFirst = 1; s.channels[0].gainDb = -30; s.channels[0].mute = true; s.channels[1].hwFirst = 0;
      s.buses[1].hwFirst = 0; s.buses[1].stereo = true; s.buses[0].hwFirst = 8; r.rt.set(1, 0, 0); s.fn.dawMode = true; r.run(2 * 60);
      CHECK(r.rms(0) < 1e-5f && r.rms(2) < 1e-5f && std::fabs(r.rms(3) - 0.35355f) < 1e-3f); }   // hardware 2 = right side, 0 dB
    { for (float f : {30.0f, 80.0f, 1000.0f}) { Rig r(1, 3); r.hz = f; r.rt.set(0, 0, 0); r.run(2 * 100); const float full = r.db(0);
        auto& b = r.m.state().buses[0]; b.subBus = 2; b.subHz = 80; r.run(2 * 200); const float hi = r.db(0), lo = r.db(4); std::printf("  %4.0f Hz: monitor %+.1f dB, sub %+.1f dB\n", f, hi - full, lo - full);
        if (f < 50) { CHECK(hi - full < -24 && std::fabs(lo - full) < 0.7f); }
        if (f == 80) { CHECK(std::fabs(hi - full + 6) < 0.6f && std::fabs(lo - full + 6) < 0.6f); }
        if (f > 500) { CHECK(std::fabs(hi - full) < 0.1f && lo - full < -60); }
        if (f < 50) { b.volumeDb = -10; r.run(2 * 200); CHECK(std::fabs(r.db(4) - lo + 10) < 0.2f); b.mute = true; r.run(2 * 200); CHECK(r.rms(4) < 1e-4f); b.mute = false; b.volumeDb = 0; b.subOn = false; r.run(2 * 200); CHECK(std::fabs(r.db(0) - full) < 0.2f && r.rms(4) < 1e-4f); } } }
    { Rig r(1, 1); r.rt.set(0, 0, 0); r.run(2 * 60); const float a = r.db(0); auto& b = r.m.state().buses[0]; b.roomEqOn = true; b.room.eqOn = true; b.room.midGain = -6; b.room.midFreq = 1000; r.run(2 * 100); CHECK(std::fabs(r.db(0) - a + 6) < 0.2f);
      b.room.midGain = 0; b.room.mid2Gain = 4; b.room.mid2Freq = 1000; r.run(2 * 100); CHECK(std::fabs(r.db(0) - a - 4) < 0.2f); }
    { using namespace wm::engine; ChannelChain c; c.prepare(48000); FxChainParams p; std::vector<float> x(48000 * 4);
      auto tone = [&](float a) { for (size_t i = 0; i < x.size(); ++i) x[i] = a * float(std::sin(double(i) * 0.13)); }; auto tail = [&] { double s = 0; for (size_t i = x.size() - 4800; i < x.size(); ++i) s += double(x[i]) * x[i]; return float(10 * std::log10(s / 4800 + 1e-15)); };
      p.s[kExpander].on = true; tone(0.5f); c.process(p, x.data(), int(x.size())); CHECK(std::fabs(tail() + 9.03f) < 0.2f); tone(0.001f); c.process(p, x.data(), int(x.size())); std::printf("  expander: -63 dB in, %.1f dB out\n", tail()); CHECK(tail() < -83);
      p = {}; p.s[kAutoLevel].on = true; p.s[kAutoLevel].p[1] = 0.3f; for (float a : {0.05f, 0.4f}) { c.reset(); tone(a); c.process(p, x.data(), int(x.size())); std::printf("  auto level: %.1f dB\n", tail()); CHECK(std::fabs(tail() + 20) < 0.5f); }
      p = {}; p.s[kLimiter].on = true; p.s[kLimiter].p[0] = -6; p.s[kLimiter].p[3] = 12; for (float la : {0.0f, 2.0f, 10.0f}) { c.reset(); p.s[kLimiter].p[2] = la; uint32_t sd = 1; for (auto& v : x) { sd = sd * 1664525u + 1013904223u; v = float(sd >> 8) / 8388608.0f - 1; } c.process(p, x.data(), int(x.size())); float pk = 0; for (float v : x) pk = std::max(pk, std::fabs(v)); CHECK(pk <= 0.5013f); } }
    { Mixer m(2, 2); RoutingMatrix rt(2, 2); rt.set(0, 1, -6); rt.setMuted(0, 1, true); rt.setInverted(1, 1, true); m.state().buses[1].talkTo = m.state().buses[1].noTrim = m.state().buses[1].hidden = true; m.state().buses[0].subBus = 1; m.state().buses[0].room.mid2Gain = 3; m.state().buses[1].emoji = "x";
      State s = m.state(); RoutingMatrix q(2, 2); CHECK(fromJson(toJson(m.state(), rt), s, q)); CHECK(q.muted(0, 1) && !q.muted(0, 0) && q.inverted(1, 1) && q.get(0, 1) == -6 && s.buses[1].talkTo && s.buses[1].noTrim && s.buses[1].hidden && s.buses[0].subBus == 1 && s.buses[0].room.mid2Gain == 3 && s.buses[1].emoji == "x");
      m.store("a", rt); rt.set(0, 1, 0); rt.setMuted(0, 1, false); CHECK(m.recall("a", rt) && rt.get(0, 1) == -6 && rt.muted(0, 1)); CHECK(m.renameSnapshot("a", "b") && !m.recall("a", rt) && m.eraseSnapshot("b"));
      auto c = copySends(rt, 0); clearSends(rt, 0); CHECK(!rt.routed(0, 1)); pasteSends(rt, 1, c); CHECK(rt.get(1, 1) == -6 && rt.muted(1, 1) && !rt.inverted(1, 1)); }
    { Mixer m(2, 2); RoutingMatrix rt(2, 2); rt.set(0, 0, 0); rt.set(0, 1, 0); storeGroup(m.state(), kMuteGroup, 0, {0}); toggleGroup(m.state(), kMuteGroup, 0, &rt, 1); CHECK(rt.muted(0, 1) && !rt.muted(0, 0) && !m.state().channels[0].mute); toggleGroup(m.state(), kMuteGroup, 0, &rt, 1); CHECK(!rt.muted(0, 1)); }
    std::puts("parity: passed"); return 0;
}
