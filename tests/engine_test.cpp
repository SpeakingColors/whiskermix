#include <cstdio>
#include <thread>
#include <atomic>
#include <cstdlib>
#include "../src/engine/AudioEngine.h"
#include "../src/mixer/Layout.h"
#include "../src/mixer/StateJson.h"
using namespace wm;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
static bool near(float a, float b, float t = 0.02f) { return std::fabs(a - b) <= t; }

static void run(engine::AudioEngine& e, std::vector<std::vector<float>>& in, std::vector<std::vector<float>>& out, int blocks = 40) {
    std::vector<const float*> ip; for (auto& v : in) ip.push_back(v.data());
    std::vector<float*> op; for (auto& v : out) op.push_back(v.data());
    e.sync();
    for (int i = 0; i < blocks; ++i) e.process(ip.data(), op.data(), int(in[0].size()));
}

int main() {
    mixer::Mixer m(2, 1); mixer::RoutingMatrix r(2, 1);
    engine::AudioEngine e(m, r); e.prepare(256);
    std::vector<std::vector<float>> in(2, std::vector<float>(256, 0.5f)), out(2, std::vector<float>(256));
    run(e, in, out);
    CHECK(near(out[0][255], 0.0f, 1e-6f));            // nothing routed: silence
    r.set(0, 0, 0.0f);
    run(e, in, out);
    CHECK(near(out[0][255], 0.5f * 0.7071f));         // centre pan, constant power
    CHECK(near(out[1][255], 0.5f * 0.7071f));
    m.state().channels[0].pan = -1.0f; run(e, in, out);
    CHECK(near(out[0][255], 0.5f) && near(out[1][255], 0.0f));
    m.state().channels[0].pan = 0; m.state().channels[0].gainDb = -6.0206f; run(e, in, out);
    CHECK(near(out[0][255], 0.5f * 0.5f * 0.7071f));
    m.state().channels[0].gainDb = 0; m.state().channels[0].phaseL = true; run(e, in, out);
    CHECK(out[0][255] < 0);                           // phase invert
    m.state().channels[0].phaseL = false; m.state().channels[0].mute = true; run(e, in, out);
    CHECK(near(out[0][255], 0.0f, 1e-4f));            // mute
    m.state().channels[0].mute = false; m.state().channels[0].solo = true; r.set(1, 0, 0.0f); run(e, in, out);
    CHECK(near(out[0][255], 0.5f * 0.7071f));         // solo silences channel 2
    m.state().channels[0].solo = false; run(e, in, out);
    CHECK(near(out[0][255], 2 * 0.5f * 0.7071f));     // two channels sum
    m.state().buses[0].dim = true; run(e, in, out);
    CHECK(near(out[0][255], 2 * 0.5f * 0.7071f * 0.1f)); // dim -20 dB
    CHECK(near(e.inputPeakDb(0), -6.0206f, 0.1f));
    // zipper check: a gain jump must ramp, not step
    m.state().buses[0].dim = false; m.state().channels[1].mute = true; run(e, in, out);
    m.state().channels[1].mute = false;
    std::vector<const float*> ip{in[0].data(), in[1].data()}; std::vector<float*> op{out[0].data(), out[1].data()};
    e.sync(); e.process(ip.data(), op.data(), 256);
    CHECK(out[0][0] < out[0][255]);
    // EQ: +12 dB mid at 1 kHz boosts a 1 kHz sine by ~4x; low cut removes DC
    {
        mixer::Mixer m2(1, 1); mixer::RoutingMatrix r2(1, 1); r2.set(0, 0, 0.0f);
        m2.state().channels[0].pan = -1.0f;
        auto& fx = m2.state().channels[0].fx; fx.eqOn = true; fx.midGain = 12; fx.midFreq = 1000; fx.midQ = 1;
        engine::AudioEngine e2(m2, r2); e2.prepare(4800);
        std::vector<float> sine(4800), o0(4800), o1(4800);
        for (size_t i = 0; i < sine.size(); ++i) sine[i] = 0.1f * std::sin(2 * 3.14159265f * 1000.0f * float(i) / 48000.0f);
        const float* ip2[1] = {sine.data()}; float* op2[2] = {o0.data(), o1.data()};
        e2.sync(); for (int k = 0; k < 4; ++k) e2.process(ip2, op2, 4800);
        float pk = 0; for (size_t i = 2400; i < 4800; ++i) pk = std::max(pk, std::fabs(o0[i]));
        CHECK(near(pk, 0.1f * 3.98f, 0.03f));
        fx.eqOn = false; fx.compOn = true; fx.threshDb = -20; fx.ratio = 4; fx.kneeDb = 0; fx.attackMs = 1; fx.releaseMs = 50;
        e2.sync(); for (int k = 0; k < 6; ++k) e2.process(ip2, op2, 4800);   // 0.1 peak = -20 dB: no reduction
        CHECK(near(e2.gainReductionDb(0), 0.0f, 0.5f));
        for (auto& v : sine) { v *= 5.0f; }
        e2.sync();                           // -6 dB: 14 over, out = -20+3.5 -> GR ~ -10.5
        for (int k = 0; k < 6; ++k) e2.process(ip2, op2, 4800);
        CHECK(near(e2.gainReductionDb(0), -10.5f, 1.0f));
        engine::Biquad bq = engine::Biquad::peak(48000, 1000, 12, 1);
        CHECK(near(bq.magDb(48000, 1000), 12.0f, 0.1f));
        CHECK(near(engine::compOutDb(fx, -8), -20 + 12 / 4.0f, 0.01f));
    }
    // Off = bypass: with both sections off the output equals the same channel with no FX at all; switching on changes it, off restores it
    {
        auto render = [](bool eq, bool comp) {
            mixer::Mixer mm(1, 1); mixer::RoutingMatrix rr(1, 1); rr.set(0, 0, 0.0f); mm.state().channels[0].pan = -1.0f;
            auto& f = mm.state().channels[0].fx; f.eqOn = eq; f.compOn = comp; f.midGain = 12; f.lowCutHz = 400; f.threshDb = -30; f.ratio = 8;
            engine::AudioEngine ee(mm, rr); ee.prepare(2400);
            std::vector<float> sn(2400), o0(2400), o1(2400);
            for (size_t i = 0; i < sn.size(); ++i) sn[i] = 0.3f * std::sin(2 * 3.14159265f * 1000.0f * float(i) / 48000.0f);
            const float* ip[1] = {sn.data()}; float* op[2] = {o0.data(), o1.data()};
            ee.sync(); for (int k = 0; k < 3; ++k) ee.process(ip, op, 2400);
            return std::make_pair(o0[2399], ee.gainReductionDb(0));
        };
        auto none = render(false, false), eqOnly = render(true, false), compOnly = render(false, true);
        CHECK(near(none.first, 0.3f * std::sin(2 * 3.14159265f * 1000.0f * 2399.0f / 48000.0f), 1e-5f));   // untouched
        CHECK(none.second == 0.0f);
        CHECK(!near(eqOnly.first, none.first, 0.01f));
        CHECK(compOnly.second < -3.0f);
        // same engine: on, then off again: the signal is exactly the plain one and the reduction reads 0
        mixer::Mixer mm(1, 1); mixer::RoutingMatrix rr(1, 1); rr.set(0, 0, 0.0f); mm.state().channels[0].pan = -1.0f;
        auto& f = mm.state().channels[0].fx; f.eqOn = true; f.compOn = true; f.midGain = 12; f.threshDb = -30; f.ratio = 8;
        engine::AudioEngine ee(mm, rr); ee.prepare(2400);
        std::vector<float> sn(2400, 0.3f), o0(2400), o1(2400);
        const float* ip[1] = {sn.data()}; float* op[2] = {o0.data(), o1.data()};
        ee.sync(); for (int k = 0; k < 3; ++k) ee.process(ip, op, 2400);
        f.eqOn = false; f.compOn = false; ee.sync(); ee.process(ip, op, 2400);
        CHECK(near(o0[2399], 0.3f, 1e-5f)); CHECK(ee.gainReductionDb(0) == 0.0f);
    }
    // Live add: a channel appears while the engine is running, the old one keeps working
    {
        mixer::Mixer m3(1, 1); mixer::RoutingMatrix r3(1, 1); r3.set(0, 0, 0.0f);
        engine::AudioEngine e3(m3, r3); e3.prepare(256);
        std::vector<float> a(256, 0.5f), b(256, 0.25f), o0(256), o1(256);
        const float* ip1[1] = {a.data()}; float* op[2] = {o0.data(), o1.data()};
        e3.sync(); for (int k = 0; k < 40; ++k) e3.process(ip1, op, 256);
        CHECK(near(o0[255], 0.5f * 0.7071f));
        m3.addChannel(); r3.addInput(); r3.set(1, 0, 0.0f); m3.state().channels[1].pan = -1.0f; e3.sync();
        const float* ip2[2] = {a.data(), b.data()};
        for (int k = 0; k < 40; ++k) e3.process(ip2, op, 256);
        CHECK(near(o0[255], 0.5f * 0.7071f + 0.25f));
        CHECK(near(o1[255], 0.5f * 0.7071f));
        m3.removeLastChannel(); r3.resize(1, 1); e3.sync();
        for (int k = 0; k < 40; ++k) e3.process(ip1, op, 256);
        CHECK(near(o0[255], 0.5f * 0.7071f));
    }
    // Bus reverb: tail continues after the input stops
    {
        mixer::Mixer m4(1, 1); mixer::RoutingMatrix r4(1, 1); r4.set(0, 0, 0.0f);
        m4.state().buses[0].reverbOn = true; m4.state().buses[0].reverb.mix = 1.0f; m4.state().buses[0].reverb.type = wm::engine::ReverbType::Hall;
        engine::AudioEngine e4(m4, r4); e4.prepare(512); e4.sync();
        std::vector<float> a(512, 0.5f), o0(512), o1(512);
        const float* ip[1] = {a.data()}; float* op[2] = {o0.data(), o1.data()};
        for (int k = 0; k < 10; ++k) e4.process(ip, op, 512);   // let the gain ramp settle, feed signal
        std::fill(a.begin(), a.end(), 0.0f);
        float tail = 0; for (int k = 0; k < 40; ++k) { e4.process(ip, op, 512); for (float v : o0) tail += v * v; }
        CHECK(tail > 1e-5f);
    }
    // Triple buffer under a real writer/reader race: every block read must be internally consistent.
    {
        struct P { int a = 0, b = 0, c = 0; };
        engine::TripleBuffer<P> tb; std::atomic<bool> stop{false}; std::atomic<int> bad{0}; int last = 0; bool backwards = false;
        std::thread w([&] { for (int i = 1; i <= 200000; ++i) { auto& s = tb.writeSlot(); s.a = i; s.b = i; s.c = i; tb.publish(); } stop = true; });
        while (!stop) { const P& p = tb.acquire(); if (p.a != p.b || p.b != p.c) ++bad; if (p.a < last) backwards = true; last = p.a; }
        w.join();
        CHECK(bad == 0 && !backwards);
    }
    // Stereo pair, width, M/S decode and FX send
    {
        mixer::Mixer m2(2, 2); mixer::RoutingMatrix r2(2, 2);
        engine::AudioEngine e2(m2, r2); e2.prepare(256);
        std::vector<std::vector<float>> in2(2, std::vector<float>(256)), out2(4, std::vector<float>(256));
        for (int i = 0; i < 256; ++i) { in2[0][size_t(i)] = 0.6f; in2[1][size_t(i)] = 0.2f; }   // mid 0.4, side 0.2
        m2.state().channels[0].stereoLinked = true; r2.set(0, 0, 0.0f);
        run(e2, in2, out2);
        CHECK(near(out2[0][255], 0.6f) && near(out2[1][255], 0.2f));            // pair: left and right pass straight
        m2.state().channels[0].width = 0.0f; run(e2, in2, out2);
        CHECK(near(out2[0][255], 0.4f) && near(out2[1][255], 0.4f));            // width 0 = mono
        m2.state().channels[0].width = 2.0f; run(e2, in2, out2);
        CHECK(near(out2[0][255], 0.8f) && near(out2[1][255], 0.0f));            // width 2 doubles the side
        m2.state().channels[0].width = 1.0f; m2.state().channels[0].midSide = true; run(e2, in2, out2);
        CHECK(near(out2[0][255], 0.8f) && near(out2[1][255], 0.4f));            // M/S decode: L=M+S, R=M-S
        m2.state().channels[0].midSide = false; m2.state().channels[0].pan = 1.0f; run(e2, in2, out2);
        CHECK(near(out2[0][255], 0.0f) && near(out2[1][255], 0.2f));            // balance full right keeps right only
        m2.state().channels[0].pan = 0; m2.state().channels[0].fxSendDb = 0.0f; run(e2, in2, out2);
        CHECK(near(out2[2][255], 0.6f) && near(out2[3][255], 0.2f));            // FX send reaches the last bus
        m2.state().channels[0].fxSendDb = -60.0f; run(e2, in2, out2);
        CHECK(near(out2[2][255], 0.0f, 1e-4f));
    }
    {   // the studio layout has more than 8 buses: audio must still play (the engine once went silent above 8)
        auto b = mixer::buildFromLayout(mixer::studioLayout());
        engine::AudioEngine e3(b.mixer, b.routing); e3.prepare(256);
        const int nc = int(b.mixer.state().channels.size()), nb = int(b.mixer.state().buses.size());
        CHECK(nb > 8);
        std::vector<std::vector<float>> in3(size_t(nc), std::vector<float>(256, 0.5f)), out3(size_t(nb) * 2, std::vector<float>(256));
        b.mixer.state().channels[size_t(nc) - 9].gainDb = 0.0f;   // COMPUTER playback, routed to Main
        run(e3, in3, out3);
        CHECK(std::fabs(out3[0][255]) > 0.001f || std::fabs(out3[1][255]) > 0.001f);
    }
    {   // virtual playback feed: computer audio reaches the Computer strip, hardware strips read device inputs
        auto b = mixer::buildFromLayout(mixer::studioLayout());
        engine::AudioEngine e4(b.mixer, b.routing); e4.prepare(256); e4.sync();
        const auto& chs = b.mixer.state().channels; size_t pc = chs.size();
        for (size_t c = 0; c < chs.size(); ++c) if (chs[c].playback) { pc = c; break; }
        CHECK(pc < chs.size());
        const int nb = int(b.mixer.state().buses.size());
        engine::VirtualFeed vf;
        std::vector<float> tone(256, 0.5f); std::vector<std::vector<float>> o4(size_t(nb) * 2, std::vector<float>(256));
        std::vector<float*> op; for (auto& v : o4) op.push_back(v.data());
        std::vector<std::vector<float>> dev(16, std::vector<float>(256, 0.0f)); std::vector<const float*> dp; for (auto& v : dev) dp.push_back(v.data());
        for (int blk = 0; blk < 40; ++blk) e4.processMapped(dp.data(), 16, vf, op.data(), 256);
        CHECK(e4.inputPeakDb(int(pc)) < -100.0f);                                       // nothing delivered: silence
        for (int blk = 0; blk < 40; ++blk) { vf.write(size_t(chs[pc].hwFirst), tone.data(), 256); e4.processMapped(dp.data(), 16, vf, op.data(), 256); }
        CHECK(e4.inputPeakDb(int(pc)) > -8.0f);                                         // delivered: the strip meters it
    }
    {   // stereo strip reads its own right channel (hwFirst + 1), not the next strip
        auto b = mixer::buildFromLayout(mixer::studioLayout());
        engine::AudioEngine e5(b.mixer, b.routing); e5.prepare(256);
        auto& chs = b.mixer.state().channels; const int nb = int(b.mixer.state().buses.size());
        for (auto& c : chs) c.gainDb = -120.0f;
        b.mixer.state().buses[0].volumeDb = 0.0f; b.routing.set(0, 0, 0.0f);
        chs[0].gainDb = 0.0f; chs[0].pan = 0.0f;                       // SYNTH, stereo on hardware 0/1; B1 (hardware 2) stays muted
        CHECK(chs[0].stereoLinked && chs[0].hwFirst == 0);
        e5.sync();
        engine::VirtualFeed vf;
        std::vector<std::vector<float>> dev(16, std::vector<float>(256, 0.0f)); for (auto& x : dev[0]) x = 0.5f;   // left only
        std::vector<const float*> dp; for (auto& v : dev) dp.push_back(v.data());
        std::vector<std::vector<float>> o5(size_t(nb) * 2, std::vector<float>(256)); std::vector<float*> op; for (auto& v : o5) op.push_back(v.data());
        for (int blk = 0; blk < 60; ++blk) e5.processMapped(dp.data(), 16, vf, op.data(), 256);
        CHECK(std::fabs(o5[0][255]) > 0.01f);                          // Main left has the left input
        for (auto& x : dev[1]) x = 0.5f;                               // now right too
        for (int blk = 0; blk < 60; ++blk) e5.processMapped(dp.data(), 16, vf, op.data(), 256);
        CHECK(std::fabs(o5[1][255]) > 0.01f);                          // right output follows the right input
        for (auto& x : dev[2]) x = 0.5f;                               // B1 input (muted strip) must not leak into SYNTH's right
        for (auto& x : dev[1]) x = 0.0f;
        for (int blk = 0; blk < 60; ++blk) e5.processMapped(dp.data(), 16, vf, op.data(), 256);
        CHECK(std::fabs(o5[1][255]) < 0.005f);
    }
    {   // three monitor outputs (A, B, C): only the selected one plays, the others are silent
        mixer::Mixer m6(1, 3); mixer::RoutingMatrix r6(1, 3);
        for (int b = 0; b < 3; ++b) { auto& bu = m6.state().buses[size_t(b)]; bu.controlRoom = true; bu.crRole = b == 0 ? 1 : b == 1 ? 2 : 8; r6.set(0, b, 0.0f); }
        engine::AudioEngine e6(m6, r6); e6.prepare(256);
        std::vector<std::vector<float>> in6(1, std::vector<float>(256, 0.5f)), out6(6, std::vector<float>(256));
        auto run6 = [&]() { std::vector<const float*> ip{in6[0].data()}; std::vector<float*> op; for (auto& v : out6) op.push_back(v.data()); e6.sync(); for (int i = 0; i < 60; ++i) e6.process(ip.data(), op.data(), 256); };
        run6(); CHECK(std::fabs(out6[0][255]) > 0.01f && std::fabs(out6[2][255]) < 1e-4f && std::fabs(out6[4][255]) < 1e-4f);   // A plays
        mixer::selectMonitor(m6.state(), 2); run6(); CHECK(std::fabs(out6[0][255]) < 1e-4f && std::fabs(out6[2][255]) < 1e-4f && std::fabs(out6[4][255]) > 0.01f);   // C plays
    }
    {   // pink noise test signal: only on the playing monitor, at the asked level, through the monitor volume, and it stops by itself
        mixer::Mixer m7(1, 2); mixer::RoutingMatrix r7(1, 2);
        for (int b = 0; b < 2; ++b) { auto& bu = m7.state().buses[size_t(b)]; bu.controlRoom = true; bu.crRole = b == 0 ? 1 : 2; }
        engine::AudioEngine e7(m7, r7); e7.setSampleRate(48000.0f); e7.prepare(256);
        std::vector<std::vector<float>> in7(1, std::vector<float>(256, 0.0f)), out7(4, std::vector<float>(256));
        auto rms = [&](int k) { double s2 = 0; for (float x : out7[size_t(k)]) s2 += double(x) * x; return std::sqrt(s2 / 256.0); };
        auto run7 = [&](int blocks) { std::vector<const float*> ip{in7[0].data()}; std::vector<float*> op; for (auto& v : out7) op.push_back(v.data()); e7.sync(); for (int i = 0; i < blocks; ++i) e7.process(ip.data(), op.data(), 256); };
        run7(20); CHECK(rms(0) < 1e-6 && !e7.testNoiseOn());                       // off: silence
        e7.setTestNoise(true, -20.0f); CHECK(e7.testNoiseOn());
        double acc = 0; for (int i = 0; i < 100; ++i) { run7(1); acc += rms(0) * rms(0); } const double r = std::sqrt(acc / 100.0);
        CHECK(r > 0.07 && r < 0.14);                                               // about -20 dBFS RMS (0.1)
        CHECK(rms(2) < 1e-6 && rms(3) < 1e-6);                                     // monitor B stays silent
        m7.state().buses[0].volumeDb = -20.0f; run7(60); acc = 0; for (int i = 0; i < 100; ++i) { run7(1); acc += rms(0) * rms(0); }
        CHECK(std::sqrt(acc / 100.0) > 0.007 && std::sqrt(acc / 100.0) < 0.014);   // the monitor volume applies
        mixer::selectMonitor(m7.state(), 1); run7(60); CHECK(rms(0) < 1e-6 && rms(2) > 0.001);   // follows the selected monitor
        e7.setTestNoise(false); run7(2); CHECK(!e7.testNoiseOn() && rms(2) < 1e-6);
        e7.setTestNoise(true, 5.0f); e7.setTestNoise(false); e7.setTestNoise(true, -100.0f);   // level is clamped to -60..-10 dBFS
        run7(60); acc = 0; for (int i = 0; i < 100; ++i) { run7(1); acc += rms(2) * rms(2); } CHECK(std::sqrt(acc / 100.0) > 0.0007);   // clamped to -60 dBFS (0.001), not silent
        e7.setTestNoise(true, -20.0f); for (int i = 0; i < 60000; ++i) run7(1); CHECK(!e7.testNoiseOn());   // five minutes at 48 kHz: switches off by itself
    }
    {   // 5.1 monitor: FC/LFE and SL/SR follow the front pair; switching to another monitor silences all three; mute applies to all three
        mixer::Mixer m8(3, 5); mixer::RoutingMatrix r8(3, 5);
        auto& B = m8.state().buses;
        B[0].controlRoom = true; B[0].crRole = 1;                         // A (stereo)
        B[1].controlRoom = true; B[1].crRole = 8; B[1].hwFirst = -1; B[1].ownMix = true;      // C = 5.1 front pair
        B[2].followOf = 1; B[3].followOf = 1;                             // centre/LFE and surround
        for (int c = 0; c < 3; ++c) { r8.set(c, 1 + c, 0.0f); }           // strip c -> pair c of the 5.1 monitor
        engine::AudioEngine e8(m8, r8); e8.prepare(256);
        std::vector<std::vector<float>> in8(3, std::vector<float>(256, 0.5f)), out8(10, std::vector<float>(256));
        auto run8 = [&]() { std::vector<const float*> ip; for (auto& v : in8) ip.push_back(v.data()); std::vector<float*> op; for (auto& v : out8) op.push_back(v.data()); e8.sync(); for (int i = 0; i < 60; ++i) e8.process(ip.data(), op.data(), 256); };
        mixer::selectMonitor(m8.state(), 1); run8();
        CHECK(std::fabs(out8[2][255]) > 0.01f && std::fabs(out8[4][255]) > 0.01f && std::fabs(out8[6][255]) > 0.01f);   // all three pairs play
        {   // a monitor without a mix of its own plays the Main mix (TotalMix's Speaker B)
            mixer::Mixer m9(1, 2); mixer::RoutingMatrix r9(1, 2); for (int k = 0; k < 2; ++k) { m9.state().buses[size_t(k)].controlRoom = true; m9.state().buses[size_t(k)].crRole = k + 1; }
            r9.set(0, 0, 0.0f); engine::AudioEngine e9(m9, r9); e9.prepare(256); std::vector<float> i9(256, 0.5f); std::vector<std::vector<float>> o9(4, std::vector<float>(256)); const float* ip[1] = {i9.data()}; float* op[4] = {o9[0].data(), o9[1].data(), o9[2].data(), o9[3].data()};
            auto go = [&] { e9.sync(); for (int i = 0; i < 60; ++i) e9.process(ip, op, 256); };
            go(); CHECK(o9[0][255] > 0.3f && std::fabs(o9[2][255]) < 1e-6f); mixer::selectMonitor(m9.state(), 1); go(); CHECK(std::fabs(o9[0][255]) < 1e-6f && o9[2][255] > 0.3f);
            m9.state().buses[1].ownMix = true; go(); CHECK(std::fabs(o9[2][255]) < 1e-4f); r9.set(0, 1, 0.0f); go(); CHECK(o9[2][255] > 0.3f);
        }
        m8.state().buses[1].volumeDb = -6.0206f; run8(); const float f1 = std::fabs(out8[2][255]), f2 = std::fabs(out8[4][255]), f3 = std::fabs(out8[6][255]);
        CHECK(near(f1, f2, 0.01f) && near(f1, f3, 0.01f));                                                                 // same volume for all three
        m8.state().buses[1].mute = true; run8(); CHECK(std::fabs(out8[2][255]) < 1e-4f && std::fabs(out8[4][255]) < 1e-4f && std::fabs(out8[6][255]) < 1e-4f);
        m8.state().buses[1].mute = false; mixer::selectMonitor(m8.state(), 0); run8();
        CHECK(std::fabs(out8[2][255]) < 1e-4f && std::fabs(out8[4][255]) < 1e-4f && std::fabs(out8[6][255]) < 1e-4f);   // A plays: all of C is silent
    }
    {   // FX return: stays on the same bus when a bus is added later (it used to move to whatever bus was last)
        mixer::Mixer m9(1, 2); mixer::RoutingMatrix r9(1, 2);
        m9.state().channels[0].fxSendDb = 0.0f;
        CHECK(mixer::fxReturnIndex(m9.state()) == 1);
        m9.addBus("System out", -1, true); r9.addOutput();
        CHECK(mixer::fxReturnIndex(m9.state()) == 1 && m9.state().buses[1].fxReturn && !m9.state().buses[2].fxReturn);
        engine::AudioEngine e9(m9, r9); e9.prepare(256);
        std::vector<std::vector<float>> in9(1, std::vector<float>(256, 0.5f)), out9(6, std::vector<float>(256));
        std::vector<const float*> ip{in9[0].data()}; std::vector<float*> op; for (auto& v : out9) op.push_back(v.data());
        e9.sync(); for (int i = 0; i < 60; ++i) e9.process(ip.data(), op.data(), 256);
        CHECK(std::fabs(out9[2][255]) > 0.01f && std::fabs(out9[4][255]) < 1e-4f);   // the send plays on bus 1, not on the new bus
        mixer::State back; CHECK(mixer::fromJson(mixer::toJson(m9.state()), back) && mixer::fxReturnIndex(back) == 1);
        mixer::Mixer one(1, 1); CHECK(mixer::fxReturnIndex(one.state()) == -1);
    }
    {   // own left and right inputs per strip: a stereo strip never takes the next strip as its right side, and that next strip still plays
        mixer::Mixer mA(2, 1); mixer::RoutingMatrix rA(2, 1);
        mA.state().channels[0].stereoLinked = true; rA.set(0, 0, 0.0f); rA.set(1, 0, 0.0f);
        mA.state().channels[0].gainDb = -120.0f;                               // the stereo strip is down
        engine::AudioEngine eA(mA, rA); eA.prepare(256);
        std::vector<float> l0(256, 0.0f), r0(256, 0.0f), l1(256, 0.5f), sil(256, 0.0f), oL(256), oR(256);
        const float* inL[2] = {l0.data(), l1.data()}; const float* inRr[2] = {r0.data(), sil.data()}; float* op[2] = {oL.data(), oR.data()};
        eA.sync(); for (int i = 0; i < 60; ++i) eA.processStereo(inL, inRr, op, 256);
        CHECK(std::fabs(oL[255]) > 0.1f && std::fabs(oR[255]) > 0.1f);         // the mono strip after it is heard on both sides
        mA.state().channels[0].gainDb = 0.0f; mA.state().channels[1].gainDb = -120.0f; std::fill(r0.begin(), r0.end(), 0.25f);
        eA.sync(); for (int i = 0; i < 60; ++i) eA.processStereo(inL, inRr, op, 256);
        CHECK(std::fabs(oL[255]) < 1e-3f && std::fabs(oR[255]) > 0.05f);       // the stereo strip's right side comes from its own right input
    }
    for (int six = 0; six < 2; ++six) {   // 5.1: on its own pairs of a 5.1 monitor, folded down on the others
        mixer::Mixer q(6, 5); mixer::RoutingMatrix w(6, 5); auto& s = q.state();
        for (int c = 0; c < 6; c += 2) { s.channels[size_t(c)].stereoLinked = s.channels[size_t(c)].playback = true; s.channels[size_t(c)].surround = c / 2 + 1; w.set(c, 0, 0.0f); }
        for (int b = 0; b < 3; ++b) s.buses[size_t(b)].controlRoom = true;
        s.buses[0].crRole = 1; s.buses[1].crRole = 2; s.buses[2].crRole = 8; s.buses[3].followOf = s.buses[4].followOf = 2;
        engine::AudioEngine z(q, w); z.prepare(256); z.setSurroundOut(six == 1);
        for (int src = 0; src < 6; ++src) for (int mon = 0; mon < 3; mon += 2) {   // one speaker at a time, on A and on C
            mixer::selectMonitor(s, mon); std::vector<std::vector<float>> i6(6, std::vector<float>(256, 0.0f)), o6(10, std::vector<float>(256)); std::fill(i6[size_t(src)].begin(), i6[size_t(src)].end(), 0.5f);
            run(z, i6, o6, 200); float l = 0, rr = 0; const float k = 0.5f * 0.70710678f;
            switch (src) { case 0: l = 0.5f; break; case 1: rr = 0.5f; break; case 2: l = rr = k; break; case 4: l = k; break; case 5: rr = k; break; default: break; }
            const bool whole = mon == 2 && six == 1;
            for (int o = 0; o < 10; ++o) { const float want = whole ? (o == 4 + src ? 0.5f : 0.0f) : (o == mon * 2 ? l : o == mon * 2 + 1 ? rr : 0.0f); CHECK(near(o6[size_t(o)][255], want, 0.005f)); }
        }
        // ordinary stereo on the 5.1 monitor: front as it is, rear 3 dB lower, nothing on centre and sub; switch it off and the rear is silent; A never gets it
        w.set(0, 0, mixer::kNoRoute); s.channels[0].surround = 0; w.set(0, 0, 0.0f); s.channels[2].mute = s.channels[4].mute = true;
        for (int rear = 0; rear < 2; ++rear) for (int mon = 0; mon < 3; mon += 2) {
            z.setRearCopy(rear == 1); mixer::selectMonitor(s, mon); std::vector<std::vector<float>> i6(6, std::vector<float>(256, 0.0f)), o6(10, std::vector<float>(256)); std::fill(i6[0].begin(), i6[0].end(), 0.5f); std::fill(i6[1].begin(), i6[1].end(), 0.25f);
            run(z, i6, o6, 200); for (int o = 0; o < 10; ++o) { float want = o == mon * 2 ? 0.5f : o == mon * 2 + 1 ? 0.25f : 0.0f; if (mon == 2 && six == 1 && rear == 1 && o >= 8) want = (o == 8 ? 0.5f : 0.25f) * 0.70794578f; CHECK(near(o6[size_t(o)][255], want, 0.005f)); }
        }
        // six loud channels folded into two at 0 dB: never over full scale. A quiet one is not touched
        s.channels[0].surround = 1; s.channels[2].mute = s.channels[4].mute = false; mixer::selectMonitor(s, 0);
        for (float lv : {1.0f, 0.25f}) { std::vector<std::vector<float>> i6(6, std::vector<float>(256, lv)), o6(10, std::vector<float>(256)); run(z, i6, o6, 400); CHECK(lv > 0.5f ? o6[0][255] <= 0.967f && o6[0][255] > 0.9f : near(o6[0][255], 0.25f * 2.41421f, 0.01f)); }
        const auto t = mixer::toJson(s, w); mixer::State back; mixer::RoutingMatrix wb; CHECK(mixer::fromJson(t, back, wb) && back.channels[4].surround == 3 && back.buses[3].followOf == 2);
    }
    if (!fails) std::puts("engine_test: all passed");
    return fails ? 1 : 0;
}
