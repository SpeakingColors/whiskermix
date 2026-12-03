// Level meters (Digiface USB User's Guide 19.3, 19.6): peak, RMS, overs after N full scale samples, the right side of stereo strips, hold.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../src/engine/AudioEngine.h"
#include "../src/engine/LevelMeter.h"
using namespace wm;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main() {
    using namespace engine;
    const float sr = 48000.0f, a = rmsCoef(sr);
    // a full scale sine: peak 0 dBFS, RMS -3.01 dB after the meter settles; +3 dB makes both read 0
    { LevelMeter m; MeterTap t; std::vector<float> x(96000); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.999f * std::sin(2.0f * 3.14159265f * 997.0f * float(i) / sr);
      m.block(x.data(), int(x.size()), a, 3, t);
      CHECK(std::fabs(linToDb(t.peak.load()) - linToDb(0.999f)) < 0.01f);
      const float r = msToDb(t.ms.load()); CHECK(std::fabs(r - (linToDb(0.999f) - 3.0103f)) < 0.1f);
      CHECK(t.overs.load() == 0); }
    // overs: N consecutive samples at or above full scale make one over; a shorter run does not; runs carry across blocks
    { LevelMeter m; MeterTap t; float two[2] = {1.0f, -1.0f}, three[3] = {1.0f, 1.2f, -1.0f}, quiet[1] = {0.5f};
      m.block(two, 2, a, 3, t); CHECK(t.overs.load() == 0);
      m.block(quiet, 1, a, 3, t); m.block(three, 3, a, 3, t); CHECK(t.overs.exchange(0) == 1);
      m.block(two, 2, a, 3, t); CHECK(t.overs.load() == 0);   // still the same run of full scale samples: no second over
      m.block(quiet, 1, a, 3, t); m.block(two, 2, a, 3, t); m.block(two, 2, a, 3, t); CHECK(t.overs.load() == 1);   // 2 + 2 in a row across blocks
      LevelMeter one; MeterTap t1; one.block(two, 2, a, 1, t1); CHECK(t1.overs.load() == 1); }
    // RMS time constant: a step to 0.5 reaches about 63 % of its mean square after 300 ms
    { LevelMeter m; MeterTap t; std::vector<float> x(size_t(0.3f * sr), 0.5f); m.block(x.data(), int(x.size()), a, 3, t);
      CHECK(std::fabs(t.ms.load() / 0.25f - (1.0f - std::exp(-1.0f))) < 0.01f); }
    // hold: the held peak stays for the hold time, then follows; OVR stays lit as long as the hold
    { MeterHold h; h.update(-3.0f, true, 0.0, 2.0f); CHECK(h.holdDb == -3.0f && h.ovr);
      h.update(-20.0f, false, 1.0, 2.0f); CHECK(h.holdDb == -3.0f && h.ovr);
      h.update(-20.0f, false, 2.5, 2.0f); CHECK(h.holdDb == -20.0f && !h.ovr);
      h.update(-30.0f, false, 2.6, 0.0f); CHECK(h.holdDb == -30.0f); }
    // engine: a stereo strip meters its own right side; a mono strip's right side reads silence; output overs
    {
        mixer::Mixer mx(2, 1); mixer::RoutingMatrix rt(2, 1); mx.state().channels[0].stereoLinked = true; rt.set(0, 0, 0.0f);
        AudioEngine e(mx, rt); e.prepare(256);
        std::vector<float> l(256, 0.5f), r(256, 0.1f), c1(256, 0.25f); std::vector<std::vector<float>> out(2, std::vector<float>(256));
        const float* in[2] = {l.data(), c1.data()}; const float* inR[2] = {r.data(), nullptr}; float* op[2] = {out[0].data(), out[1].data()};
        e.sync(); e.processStereo(in, inR, op, 256);
        CHECK(std::fabs(e.inputPeakDb(0, 0) - linToDb(0.5f)) < 0.01f && std::fabs(e.inputPeakDb(0, 1) - linToDb(0.1f)) < 0.01f);
        CHECK(e.inputPeakDb(1, 1) == -120.0f && e.inputRmsDb(0) > -120.0f);
        mx.state().channels[0].stereoLinked = false; e.sync(); e.process(in, op, 256);   // mono now: right side silent
        CHECK(e.inputPeakDb(0, 1) == -120.0f);
        std::vector<float> hot(256, 1.5f); const float* in2[2] = {hot.data(), c1.data()}; e.setOverSamples(3);
        e.process(in2, op, 256); CHECK(e.takeInputOvers(0) == 1 && e.takeInputOvers(0) == 0 && e.takeOutputOvers(0) >= 1);
    }
    std::printf("meter: passed\n");
    return 0;
}
