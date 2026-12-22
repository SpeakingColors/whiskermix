#include <cstdio>
#include <cstdlib>
#include <cmath>
#include "../src/backends/digiface/DigifaceSync.h"
#include "../src/backends/digiface/DigifaceMeters.h"
#include "../src/mixer/Layout.h"
using namespace wm::digiface;
using namespace wm::mixer;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)


int main() {
    // Layout: the user's TotalMix setup
    auto l = studioLayout();
    CHECK(countRow(l, Row::HardwareInput) == 11 && countRow(l, Row::SoftwarePlayback) == 10);
    CHECK(countRow(l, Row::HardwareOutput) == 10 && countRow(l, Row::ControlRoom) == 2);
    auto b = buildFromLayout(l);
    CHECK(b.mixer.state().channels.size() == 21 && b.mixer.state().buses.size() == 12);
    CHECK(b.mixer.state().channels[0].name == "SYNTH" && b.mixer.state().channels[0].stereoLinked && b.mixer.state().channels[0].hwFirst == 0);
    CHECK(b.mixer.state().channels[1].name == "B1" && b.mixer.state().channels[1].hwFirst == 2 && !b.mixer.state().channels[1].playback);
    CHECK(b.mixer.state().channels[11].name == "COMPUTER" && b.mixer.state().channels[11].gainDb == 0.0f && b.mixer.state().channels[11].playback);
    CHECK(b.mixer.state().channels[19].name == "PH" && b.mixer.state().channels[19].hwFirst == 32 && b.mixer.state().channels[19].stereoLinked);
    CHECK(b.mixer.state().buses[0].name == "Main" && b.mixer.state().buses[0].hwFirst == 0 && std::abs(b.mixer.state().buses[0].volumeDb + 42.1f) < 0.01f);
    CHECK(b.mixer.state().buses[1].name == "iLoud Micro" && b.mixer.state().buses[1].hwFirst == 2 && b.mixer.state().buses[2].name == "ADAT 5/6" && b.mixer.state().buses[2].hwFirst == 4);
    CHECK(b.mixer.state().buses[7].name == "INSERT" && !b.mixer.state().buses[7].stereo && b.mixer.state().buses[7].hwFirst == 14);
    CHECK(b.routing.routed(11, 0) && !b.routing.routed(0, 0));   // COMPUTER plays to Main, SYNTH starts at -inf

    // Bind words of the "all faders" capture: SYNTH (inputs 1+2) 0400 0601 0000 0201, B1 (input 3) 0402 0602 0002 0202, COMPUTER 0500 0701 0100 0301, PH 0520 0721 0120 0321
    CHECK(bindValue(2, false, 0) == 0x0400 && bindValue(3, false, 1) == 0x0601 && bindValue(0, false, 0) == 0 && bindValue(1, false, 1) == 0x0201);
    CHECK(bindValue(2, false, 2) == 0x0402 && bindValue(1, false, 2) == 0x0202 && bindValue(3, true, 1) == 0x0701 && bindValue(1, true, 33) == 0x0321);
    // Output volume: ADAT 5/6 = wIndex 0x0104/0x0105, PH = 0x0120/0x0121, INSERT (mono) = 0x010E only
    {
        auto o = outputVolume(4, true, 0.0f); CHECK(o.size() == 2 && o[0].index == 0x0104 && o[1].index == 0x0105 && o[0].value == 0x9000);
        auto ph = outputVolume(32, true, -10.0f); CHECK(ph[0].index == 0x0120 && ph[1].index == 0x0121);
        auto ins = outputVolume(14, false, 0.0f); CHECK(ins.size() == 1 && ins[0].index == 0x010E);
    }

    // ---- the route table, against a small model of the device: handle -> route and gain
    struct Device : Transport {
        std::map<int, uint16_t> bind, gain; std::map<int, uint16_t> ctl; int transfers = 0, words = 0;
        bool bulkOut(const std::vector<uint8_t>& b) override { ++transfers; for (size_t i = 0; i + 3 < b.size(); i += 4) { ++words; const uint16_t v = uint16_t(b[i] | b[i + 1] << 8); if (b[i + 3] == 0x40) bind[b[i + 2]] = v; else gain[b[i + 2]] = v; } return true; }
        bool controlOut(const ControlWrite& w) override { ctl[w.index] = w.value; return true; }
        double route(int out, bool pb, int ch) { double a = 0; for (auto& g : gain) if (g.second && bind.count(g.first) && bind[g.first] == bindValue(out, pb, ch)) a += decodeAmp(g.second); return a; }
        int live() { int n = 0; for (auto& g : gain) n += g.second != 0; return n; }
        int top() { int n = 0; for (auto& g : gain) if (g.second) n = std::max(n, g.first); return n; }
    } dev;
    auto nr = [](double a, double x) { return std::fabs(a - x) < 0.0006; };
    Sync s(dev); Mixer& m = b.mixer; auto& st = m.state(); RoutingMatrix& rt = b.routing; s.setRouting(&rt); s.setMainBuses(0, 1);
    CHECK(s.sync(m) > 0);
    // COMPUTER and BROWSER play on Main and, linked as in the capture, on Main B: 8 routes on handles 40..47; all of them stay alive at once
    CHECK(dev.live() == 8 && dev.top() == 0x47);
    for (int o : {0, 2}) for (int c : {0, 1, 2, 3}) { CHECK(nr(dev.route(o, true, c), c % 2 == 0) && nr(dev.route(o + 1, true, c), c % 2 == 1)); }
    CHECK(s.sync(m) == 0);                                           // idle: nothing is sent
    // B1 (mono input 3) at 0 dB: -3 dB on both sides (the capture shows 1.414 at +6 dB); the others keep playing; the next free handles 48..4B as in the capture
    rt.set(1, 0, 0.0f); st.channels[1].gainDb = 0; dev.words = 0; s.sync(m);
    CHECK(dev.words == 8 && dev.live() == 12 && dev.top() == 0x4B && nr(dev.route(0, false, 2), 0.7071) && nr(dev.route(1, false, 2), 0.7071) && nr(dev.route(0, true, 0), 1));
    dev.words = 0; st.channels[1].gainDb = -6; s.sync(m); CHECK(dev.words == 4 && nr(dev.route(3, false, 2), 0.35439));   // gain words only
    st.channels[1].mute = true; s.sync(m); CHECK(dev.live() == 8 && s.live().size() == 8); st.channels[1].mute = false; s.sync(m); CHECK(dev.live() == 12);
    // another output's mix (Phones, hardware 33+34): its own routes, Main untouched
    int ph = -1; for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].hwFirst == 32) ph = int(i);
    rt.set(0, ph, -20); st.channels[0].gainDb = 0; s.sync(m); CHECK(nr(dev.route(32, false, 0), 0.1) && nr(dev.route(33, false, 1), 0.1) && dev.route(0, false, 0) == 0);
    rt.setInverted(0, ph, true); s.sync(m); CHECK(nr(dev.route(32, false, 0), -0.1)); rt.setMuted(0, ph, true); s.sync(m); CHECK(dev.route(32, false, 0) == 0); rt.setMuted(0, ph, false); rt.setInverted(0, ph, false);
    // cue: the Phones mix (at its own volume, -10 dB) replaces what Main plays
    st.fn.cueBus = ph; s.sync(m); CHECK(nr(dev.route(0, false, 0), 0.1 * 0.31623) && dev.route(0, true, 0) == 0); st.fn.cueBus = -1; s.sync(m); CHECK(nr(dev.route(0, true, 0), 1));
    // solo, and PFL (pre fader)
    st.channels[1].solo = true; s.sync(m); CHECK(dev.route(0, true, 0) == 0 && nr(dev.route(0, false, 2), 0.35439)); st.fn.pfl = true; s.sync(m); CHECK(nr(dev.route(0, false, 2), 1)); st.fn.pfl = false; st.channels[1].solo = false; s.sync(m);
    // pan, phase, width, M/S on COMPUTER
    auto& pc = st.channels[11];
    pc.pan = 1; s.sync(m); CHECK(dev.route(0, true, 0) == 0 && nr(dev.route(1, true, 1), 1)); pc.pan = 0;
    pc.phaseR = true; s.sync(m); CHECK(nr(dev.route(1, true, 1), -1) && nr(dev.route(0, true, 0), 1)); pc.phaseR = false;
    pc.width = 0; s.sync(m); for (int o : {0, 1}) for (int c : {0, 1}) CHECK(nr(dev.route(o, true, c), 0.5)); pc.width = 1;
    pc.midSide = true; s.sync(m); CHECK(nr(dev.route(0, true, 0), 1) && nr(dev.route(0, true, 1), 1) && nr(dev.route(1, true, 0), 1) && nr(dev.route(1, true, 1), -1)); pc.midSide = false; s.sync(m);
    // Main mono, the captured 24-word burst: 16 routes at 0x8800 on handles 40..4F, among them playback 1..4 crossed (0700 0501 0702 0503 0300 0101 0302 0103)
    st.channels[1].mute = true; st.channels[0].mute = true; s.sync(m); st.buses[0].mono = st.buses[1].mono = true; s.sync(m);
    CHECK(dev.live() == 16 && dev.top() == 0x4F); for (int v : {0x0700, 0x0501, 0x0702, 0x0503, 0x0300, 0x0101, 0x0302, 0x0103, 0x0500, 0x0301}) CHECK(s.live().count(uint16_t(v)) && s.live().at(uint16_t(v)).value == 0x8800);
    st.buses[0].mono = st.buses[1].mono = false; s.sync(m); CHECK(dev.live() == 8);
    // DAW mode: playback n straight to output n
    st.fn.dawMode = true; s.sync(m); CHECK(nr(dev.route(4, true, 4), 1) && nr(dev.route(5, true, 5), 1) && nr(dev.route(32, true, 32), 1) && dev.route(0, true, 2) == 0 && nr(dev.route(14, true, 14), 0.5)); st.fn.dawMode = false; s.sync(m);
    CHECK(dev.live() == 8);
    // the whole table: 21 strips to every output; what does not fit is counted, not written over another route
    for (int c = 0; c < 20; ++c) for (int o = 0; o < rt.outputs(); ++o) { rt.set(c, o, 0); st.channels[size_t(c)].mute = false; st.channels[size_t(c)].gainDb = 0; }
    s.sync(m); CHECK(s.dropped() > 0 && dev.live() == kMaxHandles && nr(dev.route(0, false, 0), 1) && nr(dev.route(1, true, 33), 1));
    for (int c = 0; c < 20; ++c) for (int o = 0; o < rt.outputs(); ++o) rt.set(c, o, kNoRoute);
    s.sync(m); CHECK(dev.live() == 0);
    // Main volume, dim, trim, volume cap; speaker switch
    auto vol = [&](int i) { return 20 * std::log10(std::max(1e-9, decodeAmp(dev.ctl[0x0100 + i]))); };
    st.buses[0].volumeDb = -30; s.sync(m); CHECK(std::fabs(vol(0) + 30) < 0.1 && std::fabs(vol(1) + 30) < 0.1 && dev.ctl[0x0102] == 0);
    st.buses[0].dim = true; s.sync(m); CHECK(std::fabs(vol(0) + 50) < 0.1); st.buses[0].dim = false; st.buses[0].trimDb = 2; s.sync(m); CHECK(std::fabs(vol(0) + 28) < 0.1); st.buses[0].trimDb = 0;
    st.fn.monitorCapDb = -40; s.sync(m); CHECK(std::fabs(vol(0) + 40) < 0.1); st.fn.monitorCapDb = 6;
    s.setSpeakerB(true); s.sync(m); CHECK(dev.ctl[0x0100] == 0 && dev.ctl[0x0102] != 0); s.setSpeakerB(false); s.sync(m);
    CHECK(std::fabs(vol(32) + 10) < 0.05);
    // reconnect: the table is cleared and written again
    rt.set(11, 0, 0); s.sync(m); dev.words = 0; s.invalidate(); s.sync(m); CHECK(dev.words == kMaxHandles + 8 && dev.live() == 4);
    {   // the meters: average block, then peak block with its mark
        MeterReader r; uint8_t a[512] = {}, k[512] = {};
        auto w32 = [](uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); };
        CHECK(r.peakDb(0, 0) == -120.0f);
        const uint64_t ms = uint64_t(1) << 40; w32(a + 8 * 5, uint32_t(ms)); w32(a + 8 * 5 + 4, uint32_t(ms >> 32)); w32(k + 4 * 5, 1u << 26); for (int i = 72; i < 128; ++i) w32(k + 4 * i, 0xFFFFFFF2u);
        CHECK(r.feed(k, 512) == 2);                                   // joined in the middle: peaks are right, no average yet
        CHECK(r.feed(a, 512) == -1 && r.feed(k, 512) == 2 && std::fabs(r.peakDb(2, 5) + 6.02f) < 0.01f && std::fabs(r.rmsDb(2, 5) + 42.14f) < 0.01f && r.peakDb(2, 6) == -120.0f && r.count(0) == 0 && r.feed(a, 100) == -1);
    }

    std::puts("digiface sync + layout: passed");
        {   // a transfer that fails is not remembered as sent: everything goes out again once the device answers
        struct Flaky : wm::digiface::Transport { bool ok = false; int bulk = 0, ctl = 0;
            bool bulkOut(const std::vector<uint8_t>&) override { ++bulk; return ok; } bool controlOut(const wm::digiface::ControlWrite&) override { ++ctl; return ok; } } fl;
        wm::mixer::Mixer mf(2, 1); mf.state().channels[0].hwFirst = 0; mf.state().channels[1].hwFirst = 1; mf.state().buses[0].hwFirst = 0; mf.state().buses[0].volumeDb = -20.0f;
        wm::digiface::Sync sf(fl); sf.sync(mf); CHECK(sf.failed() && sf.outputs().empty());
        const int b1 = fl.bulk, c1 = fl.ctl; sf.sync(mf); CHECK(sf.failed() && fl.bulk > b1 && fl.ctl > c1);     // tried again, nothing was cached
        fl.ok = true; sf.sync(mf); CHECK(!sf.failed() && !sf.outputs().empty());
        const int b2 = fl.bulk, c2 = fl.ctl; sf.sync(mf); CHECK(fl.bulk == b2 && fl.ctl == c2);                  // now it is remembered: no repeats
    }
    {   // a new stereo bus may not land on channels another bus already uses
        wm::mixer::State st; st.buses.resize(3); st.buses[0].hwFirst = 0; st.buses[0].stereo = true; st.buses[1].hwFirst = 14; st.buses[1].stereo = false; st.buses[2].hwFirst = 15; st.buses[2].stereo = false;
        CHECK(!wm::mixer::hwPairFree(st, 14) && !wm::mixer::hwPairFree(st, 0) && wm::mixer::hwPairFree(st, 2) && wm::mixer::hwPairFree(st, 12) && wm::mixer::hwPairFree(st, 16));
    }
    return 0;
}
