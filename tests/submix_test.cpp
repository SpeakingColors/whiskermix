// SUBMIX workflow (TotalMix 19.3, 21.2 to 21.4): faders per output, trim, copy/mirror/clear, solo in the current submix only.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../src/engine/AudioEngine.h"
#include "../src/mixer/Submix.h"
#include "../src/mixer/StateJson.h"
#include "../src/backends/digiface/DigifaceSync.h"
using namespace wm;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main() {
    mixer::Mixer m(2, 2); mixer::RoutingMatrix r(2, 2);
    auto& st = m.state();
    st.buses[0].controlRoom = true; st.buses[0].crRole = 1;   // Main
    r.set(0, 0, 0.0f); r.set(1, 0, 0.0f); r.set(0, 1, -6.0f);
    // the fader shows the send in the current submix; FREE (bus -1) and Trim show the channel fader
    st.channels[0].gainDb = -3.0f;
    CHECK(mixer::stripFaderDb(st, r, 0, 1, false) == -6.0f && mixer::stripFaderDb(st, r, 0, -1, false) == -3.0f && mixer::stripFaderDb(st, r, 0, 1, true) == -3.0f);
    CHECK(mixer::stripFaderDb(st, r, 1, 1, false) == -120.0f);                       // not routed
    mixer::setStripFader(st, r, 1, 1, false, -10.0f); CHECK(r.routed(1, 1) && r.get(1, 1) == -10.0f && st.channels[1].gainDb == 0.0f);
    mixer::setStripFader(st, r, 1, 1, false, -60.0f); CHECK(!r.routed(1, 1));        // fader at the bottom removes the route
    mixer::setStripFader(st, r, 0, 1, true, -1.0f); CHECK(st.channels[0].gainDb == -1.0f && r.get(0, 1) == -6.0f);   // trim moves the channel fader
    // copy, mirror, clear
    mixer::copySubmix(r, 0, 1); CHECK(r.get(0, 1) == 0.0f && r.get(1, 1) == 0.0f);
    mixer::clearSubmix(r, 1); CHECK(!r.routed(0, 1) && !r.routed(1, 1) && r.routed(0, 0));
    st.buses[0].volumeDb = -20.0f; mixer::mirrorSubmix(st, r, 0, 1); CHECK(r.get(1, 1) == 0.0f && st.buses[1].volumeDb == -20.0f);
    // solo in the current submix only: soloing channel 0 with submix = bus 1 silences channel 1 on bus 1 but not on Main
    st.buses[0].volumeDb = 0.0f; st.buses[1].volumeDb = 0.0f; st.channels[0].gainDb = -120.0f; st.channels[1].gainDb = 0.0f;
    st.channels[0].solo = true; st.fn.soloBus = 1;
    engine::AudioEngine e(m, r); e.prepare(256);
    std::vector<std::vector<float>> in(2, std::vector<float>(256, 0.5f)), out(4, std::vector<float>(256));
    auto run = [&]() { std::vector<const float*> ip{in[0].data(), in[1].data()}; std::vector<float*> op; for (auto& v : out) op.push_back(v.data()); e.sync(); for (int i = 0; i < 80; ++i) e.process(ip.data(), op.data(), 256); };
    run(); CHECK(std::fabs(out[0][255]) > 0.1f && std::fabs(out[2][255]) < 1e-3f);
    st.fn.soloBus = -1; run(); CHECK(std::fabs(out[0][255]) < 1e-3f && std::fabs(out[2][255]) < 1e-3f);   // FREE: solo everywhere
    st.channels[0].solo = false;
    { mixer::State back; st.fn.soloBus = 1; CHECK(mixer::fromJson(mixer::toJson(st), back) && back.fn.soloBus == 1); }
    // hardware Main mix: channel fader plus the send to Main; not routed to Main = silent there
    {
        mixer::Mixer h(2, 2); mixer::RoutingMatrix hr(2, 2); auto& hs = h.state();
        hs.buses[0].controlRoom = true; hs.buses[0].crRole = 1; hs.channels[0].hwFirst = 0; hs.channels[1].hwFirst = 2;
        hs.channels[0].gainDb = -3.0f; hr.set(0, 0, -6.0f);
        digiface::RecordingTransport t; digiface::Sync sy(t); sy.setRouting(&hr);
        CHECK(std::fabs(sy.mainFaderDb(h, 0) - -9.0f) < 1e-4f && sy.mainFaderDb(h, 1) == -120.0f);
        digiface::Sync legacy(t); CHECK(legacy.mainFaderDb(h, 0) == -3.0f);              // without routing: channel fader only, as before
        hs.channels[1].solo = true; hs.fn.soloBus = 1; CHECK(std::fabs(sy.mainFaderDb(h, 0) - -9.0f) < 1e-4f);   // solo in another submix leaves Main alone
        hs.fn.soloBus = 7; CHECK(sy.mainFaderDb(h, 0) == -120.0f);   // a submix that no longer exists: solo applies everywhere, no out-of-range read
        hs.fn.soloBus = -1; CHECK(sy.mainFaderDb(h, 0) == -120.0f);
    }
    std::printf("submix: passed\n");
    return 0;
}
