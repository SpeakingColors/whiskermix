// Control room functions (TotalMix behaviour): Talkback, Listenback, External input, Recall, Mute FX, "Main fed by".
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../src/engine/AudioEngine.h"
#include "../src/mixer/StateJson.h"
#include "../src/mixer/Layout.h"
#include "../src/backends/digiface/DigifaceSync.h"
using namespace wm;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

// 3 channels (0 = music, 1 = talkback mic, 2 = external stereo input), buses: 0 = Main (A), 1 = Phones 1, 2 = FX return
static void setup(mixer::Mixer& m, mixer::RoutingMatrix& r) {
    auto& B = m.state().buses;
    B[0].name = "Main"; B[0].controlRoom = true; B[0].crRole = 1;
    B[1].name = "Phones"; B[1].controlRoom = true; B[1].crRole = 3;
    B[2].name = "FX"; B[2].fxReturn = true;
    r.set(0, 0, 0.0f); r.set(0, 1, 0.0f);   // music to Main and Phones
}
static float lvl(const std::vector<std::vector<float>>& o, int bus) { return std::fabs(o[size_t(bus) * 2][255]); }

int main() {
    mixer::Mixer m(3, 3); mixer::RoutingMatrix r(3, 3); setup(m, r);
    engine::AudioEngine e(m, r); e.prepare(256);
    std::vector<std::vector<float>> in(3, std::vector<float>(256, 0.0f)), out(6, std::vector<float>(256));
    in[0].assign(256, 0.5f);   // music
    auto run = [&]() { std::vector<const float*> ip; for (auto& v : in) ip.push_back(v.data()); std::vector<float*> op; for (auto& v : out) op.push_back(v.data()); e.sync(); for (int i = 0; i < 80; ++i) e.process(ip.data(), op.data(), 256); };
    run(); const float main0 = lvl(out, 0), ph0 = lvl(out, 1);
    CHECK(main0 > 0.1f && ph0 > 0.1f);
    auto& f = m.state().fn;
    // Talkback: phones lowered by talkDim, the mic goes to the phones (not to Main), Main unchanged
    f.talkIn = 1; f.talkDimDb = -20.0f; in[1].assign(256, 0.3f);
    run(); CHECK(std::fabs(lvl(out, 1) - ph0) < 0.01f && std::fabs(lvl(out, 0) - main0) < 0.01f);    // mic not routed and talkback off: nothing changes
    f.talkback = true; run();
    const float expected = ph0 * 0.1f + 0.3f * 0.70710678f;   // music dimmed by 20 dB plus the mic at its fader (mono, centre pan)
    CHECK(std::fabs(lvl(out, 1) - expected) < 0.02f);
    CHECK(std::fabs(lvl(out, 0) - main0) < 0.01f);
    f.talkback = false; in[1].assign(256, 0.0f);
    // External input: Main plays only the external input at its gain; Phones unchanged
    f.extIn = 2; f.extGainDb = -6.0206f; in[2].assign(256, 0.4f); f.extInput = true; run();
    CHECK(std::fabs(lvl(out, 0) - 0.4f * 0.5f * 0.70710678f) < 0.01f && std::fabs(lvl(out, 1) - ph0) < 0.01f);
    f.extInput = false; in[2].assign(256, 0.0f);
    // Listenback: Main lowered, listenback mic on Main
    f.listenIn = 1; f.listenDimDb = -20.0f; in[1].assign(256, 0.3f); f.listenback = true; run();
    CHECK(std::fabs(lvl(out, 0) - (main0 * 0.1f + 0.3f * 0.70710678f)) < 0.02f);
    f.listenback = false; in[1].assign(256, 0.0f);
    // "Main fed by" unticked: the strip leaves the monitors but stays on the phones; ticking it brings the old routing back
    m.state().channels[0].mainFeedOff = true; run(); CHECK(lvl(out, 0) < 1e-3f && lvl(out, 1) > 0.1f);
    m.state().channels[0].mainFeedOff = false; run(); CHECK(std::fabs(lvl(out, 0) - main0) < 0.01f);
    // Mute FX: the FX send stops
    m.state().channels[0].fxSendDb = 0.0f; run(); CHECK(lvl(out, 2) > 0.1f);
    f.muteFx = true; run(); CHECK(lvl(out, 2) < 1e-3f);
    f.muteFx = false; m.state().channels[0].fxSendDb = -60.0f;
    // Recall: the playing monitor goes to the stored level and leaves dim
    m.state().buses[0].volumeDb = -30.0f; m.state().buses[0].dim = true; f.recallDb = -12.0f;
    CHECK(mixer::applyMonitorCmd(m.state(), mixer::MonitorCmd::Recall) && m.state().buses[0].volumeDb == -12.0f && !m.state().buses[0].dim);
    CHECK(mixer::applyMonitorCmd(m.state(), mixer::MonitorCmd::TalkbackToggle) && f.talkback && mixer::applyMonitorCmd(m.state(), mixer::MonitorCmd::TalkbackToggle) && !f.talkback);
    // saved and loaded
    f.extIn = 2; f.talkIn = 1; f.muteFx = true; f.recallDb = -7.5f; m.state().channels[2].mainFeedOff = true;
    { mixer::State back; CHECK(mixer::fromJson(mixer::toJson(m.state()), back)); CHECK(back.fn.extIn == 2 && back.fn.talkIn == 1 && back.fn.muteFx && back.fn.recallDb == -7.5f && back.channels[2].mainFeedOff && back.buses.size() == 3); }
    { mixer::State bad = m.state(); bad.fn.extIn = 99; bad.fn.talkIn = -9; mixer::sanitizeState(bad); CHECK(bad.fn.extIn == -1 && bad.fn.talkIn == -1); }
    // the Digiface hardware Main mix follows external input and "Main fed by"
    {
        mixer::Mixer h(2, 1); h.state().channels[0].hwFirst = 0; h.state().channels[1].hwFirst = 2; h.state().buses[0].hwFirst = 0; h.state().buses[0].controlRoom = true; h.state().buses[0].crRole = 1;
        h.state().channels[0].gainDb = 0.0f; h.state().channels[1].gainDb = 0.0f;
        CHECK(mixer::mainMixGainDb(h.state(), 0, 0.0f) == 0.0f);
        h.state().fn.extInput = true; h.state().fn.extIn = 1; h.state().fn.extGainDb = -3.0f;
        CHECK(mixer::mainMixGainDb(h.state(), 0, 0.0f) == -120.0f && mixer::mainMixGainDb(h.state(), 1, 0.0f) == -3.0f);
        h.state().fn.extInput = false; h.state().channels[0].mainFeedOff = true; CHECK(mixer::mainMixGainDb(h.state(), 0, 0.0f) == -120.0f);
        digiface::RecordingTransport t; digiface::Sync s(t); s.sync(h); CHECK(!t.bulk.empty());
    }
    {   // the start layout uses I/O names (TotalMix style); software-only strips keep their names; the studio layout is kept as an example
        auto d = mixer::defaultLayout(), st = mixer::studioLayout();
        CHECK(d.size() == st.size());
        for (size_t i = 0; i < d.size(); ++i) {
            if (d[i].row == mixer::Row::ControlRoom) CHECK(d[i].name == "Main" || d[i].name == "Main B");
            else if (d[i].hw >= 0) CHECK(d[i].name == mixer::ioName(d[i].hw, d[i].stereo) && d[i].emoji.empty());
            else CHECK(d[i].name == st[i].name);
        }
        CHECK(mixer::ioName(0, true) == "ADAT 1/2" && mixer::ioName(6, false) == "ADAT 7" && mixer::ioName(32, true) == "PH 33/34" && mixer::ioName(-1, true).empty());
        CHECK(d[0].name == "ADAT 1/2" && st[0].name == "SYNTH");
    }
    std::printf("control room: passed\n");
    return 0;
}
