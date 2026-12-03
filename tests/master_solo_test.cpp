// Master mute/solo with restore, exclusive solo, Cue on outputs, PFL (Digiface USB User's Guide 19.3, 19.5, 19.7.1).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../src/engine/AudioEngine.h"
#include "../src/mixer/MasterSolo.h"
#include "../src/mixer/RemoteMidi.h"
#include "../src/mixer/StateJson.h"
using namespace wm;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main() {
    {   mixer::Mixer m(3, 1); auto& st = m.state(); mixer::MasterMemory mem;
        st.channels[0].mute = true; st.channels[2].mute = true;
        CHECK(mixer::toggleMasterMute(st, mem) && !mixer::anyChannelMute(st));
        CHECK(mixer::toggleMasterMute(st, mem) && st.channels[0].mute && !st.channels[1].mute && st.channels[2].mute);   // the same ones back
        st.channels[1].solo = true; mixer::toggleMasterSolo(st, mem); CHECK(!mixer::anyChannelSolo(st)); mixer::toggleMasterSolo(st, mem); CHECK(st.channels[1].solo);
        mixer::MasterMemory empty; st.channels[1].solo = false; CHECK(!mixer::toggleMasterSolo(st, empty));   // nothing to restore
        mixer::setSolo(st, 0, true, false); mixer::setSolo(st, 2, true, false); CHECK(st.channels[0].solo && st.channels[2].solo);
        mixer::setSolo(st, 1, true, true); CHECK(!st.channels[0].solo && st.channels[1].solo && !st.channels[2].solo);   // exclusive
        mixer::setSolo(st, 9, true, true); CHECK(st.channels[1].solo);                                                   // out of range: nothing
        // MIDI note 44 uses the same memory
        mixer::RoutingMatrix rt(3, 1); st.channels[2].mute = true; uint8_t on[3] = {0x90, 44, 127};
        mixer::handleRemoteMidi(st, rt, 0, on, 3, &mem); CHECK(!st.channels[2].mute); mixer::handleRemoteMidi(st, rt, 0, on, 3, &mem); CHECK(st.channels[2].mute); }
    // engine: channel 0 -> Main (bus 0) only, channel 1 -> output 1 (bus 1) only
    mixer::Mixer m(2, 3); mixer::RoutingMatrix rt(2, 3); auto& st = m.state();
    st.buses[0].controlRoom = true; st.buses[0].crRole = 1;
    rt.set(0, 0, 0.0f); rt.set(1, 1, 0.0f);
    engine::AudioEngine e(m, rt); e.prepare(256);
    std::vector<float> a(256, 0.5f), b(256, 0.25f); std::vector<std::vector<float>> out(6, std::vector<float>(256));
    auto run = [&]() { const float* in[2] = {a.data(), b.data()}; float* op[6]; for (int k = 0; k < 6; ++k) op[k] = out[size_t(k)].data(); e.sync(); for (int i = 0; i < 100; ++i) e.process(in, op, 256); };
    auto mono = [](float g, float pan0) { return g * std::cos((pan0 + 1.0f) * 0.78539816f); };
    run(); CHECK(std::fabs(out[0][255] - mono(0.5f, 0)) < 1e-3f);
    // Cue output 1: Main plays output 1's mix instead of its own; output 1 itself is unchanged
    st.buses[1].volumeDb = -6.0f; mixer::toggleCue(st, 1); run();
    const float cueL = mono(0.25f, 0) * std::pow(10.0f, -6.0f / 20.0f);
    CHECK(std::fabs(out[0][255] - cueL) < 1e-3f && std::fabs(out[2][255] - cueL) < 1e-3f);
    // Cue/PFL to Phones (role 7 on bus 2): Main is back to its own mix, bus 2 plays the cue
    st.buses[2].controlRoom = true; st.buses[2].crRole = 7; run();
    CHECK(std::fabs(out[0][255] - mono(0.5f, 0)) < 1e-3f && std::fabs(out[4][255] - cueL) < 1e-3f);
    mixer::toggleCue(st, 1); run(); CHECK(std::fabs(out[4][255]) < 1e-4f);
    // PFL: soloing channel 1 (pre fader, its fader at -20 dB) plays it on the Cue/PFL output; Main keeps channel 0 (no solo in place)
    st.fn.pfl = true; st.channels[1].solo = true; st.channels[1].gainDb = -20.0f; run();
    CHECK(std::fabs(out[4][255] - 0.25f) < 1e-3f && std::fabs(out[0][255] - mono(0.5f, 0)) < 1e-3f);
    st.fn.pfl = false; run(); CHECK(std::fabs(out[0][255]) < 1e-3f && std::fabs(out[4][255]) < 1e-4f);   // solo in place again: Main loses channel 0
    // cue is saved; pfl is not (it comes from the settings)
    { mixer::State back; st.fn.cueBus = 1; st.fn.pfl = true; CHECK(mixer::fromJson(mixer::toJson(st), back) && back.fn.cueBus == 1 && !back.fn.pfl); }
    st.fn.cueBus = 9; run();   // stale index: nothing breaks
    std::printf("master solo cue pfl: passed\n");
    return 0;
}
