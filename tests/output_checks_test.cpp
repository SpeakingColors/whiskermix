// Output listen checks (left/right/side/swap), polarity, speaker trim and the safety limiter.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../src/engine/AudioEngine.h"
#include "../src/mixer/StateJson.h"
using namespace wm;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main() {
    // a stereo strip (own right input) to one output: left 0.4, right 0.1
    mixer::Mixer m(1, 1); mixer::RoutingMatrix rt(1, 1); auto& st = m.state(); st.channels[0].stereoLinked = true; rt.set(0, 0, 0.0f);
    engine::AudioEngine e(m, rt); e.prepare(256);
    std::vector<float> l(256, 0.4f), r(256, 0.1f); std::vector<std::vector<float>> out(2, std::vector<float>(256));
    auto run = [&]() { const float* in[1] = {l.data()}; const float* inR[1] = {r.data()}; float* op[2] = {out[0].data(), out[1].data()}; e.sync(); for (int i = 0; i < 200; ++i) e.processStereo(in, inR, op, 256); };
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
    auto& b = st.buses[0];
    run(); CHECK(near(out[0][255], 0.4f) && near(out[1][255], 0.1f));
    b.check = 1; run(); CHECK(near(out[0][255], 0.4f) && near(out[1][255], 0.4f));
    b.check = 2; run(); CHECK(near(out[0][255], 0.1f) && near(out[1][255], 0.1f));
    b.check = 3; run(); CHECK(near(out[0][255], 0.15f) && near(out[1][255], 0.15f));
    b.check = 4; run(); CHECK(near(out[0][255], 0.1f) && near(out[1][255], 0.4f));
    b.check = 0; b.polR = true; run(); CHECK(near(out[0][255], 0.4f) && near(out[1][255], -0.1f));
    b.polR = false; b.trimDb = -6.0f; b.volumeDb = -6.0f; run(); CHECK(near(out[0][255], 0.4f * std::pow(10.0f, -12.0f / 20.0f)));
    // limiter: a +12 dB boost would give 1.6; the limiter keeps every sample at or under -0.3 dBFS
    b.trimDb = 12.0f; b.volumeDb = 0.0f; b.limiter = true; run();
    float pk = 0; for (int k = 0; k < 2; ++k) for (float v : out[size_t(k)]) pk = std::fmax(pk, std::fabs(v));
    CHECK(pk <= 0.96606f && pk > 0.95f);
    b.limiter = false; run(); CHECK(out[0][255] > 1.5f);   // off: no limiting
    // saved and loaded
    { b.check = 3; b.polL = true; b.trimDb = -2.5f; b.limiter = true; mixer::State back; CHECK(mixer::fromJson(mixer::toJson(st), back));
      const auto& x = back.buses[0]; CHECK(x.check == 3 && x.polL && !x.polR && std::fabs(x.trimDb + 2.5f) < 0.01f && x.limiter); }
    // maximum monitor volume: a monitor at +6 dB with the cap at -10 dB plays at -10 dB; a non-monitor output is not capped
    {   mixer::Mixer h(1, 2); mixer::RoutingMatrix hr(1, 2); auto& hs = h.state(); hr.set(0, 0, 0.0f); hr.set(0, 1, 0.0f);
        hs.buses[0].controlRoom = true; hs.buses[0].crRole = 1; hs.buses[0].volumeDb = 6.0f; hs.buses[1].volumeDb = 6.0f; hs.fn.monitorCapDb = -10.0f;
        engine::AudioEngine he(h, hr); he.prepare(256); std::vector<float> x(256, 0.1f); std::vector<std::vector<float>> o(4, std::vector<float>(256));
        const float* in[1] = {x.data()}; float* op[4] = {o[0].data(), o[1].data(), o[2].data(), o[3].data()}; he.sync(); for (int i = 0; i < 200; ++i) he.process(in, op, 256);
        const float pan = std::cos(0.78539816f);
        CHECK(near(o[0][255], 0.1f * pan * std::pow(10.0f, -0.5f)) && near(o[2][255], 0.1f * pan * std::pow(10.0f, 0.3f))); }
    std::printf("output checks: passed\n");
    return 0;
}
