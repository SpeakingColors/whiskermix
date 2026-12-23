// 0.7.0: matrix mono mode, post FX meters, Global OSC in both directions, the link to TotalMix (against a small simulated TotalMix).
#include <cassert>
#include <cstdio>
#include <vector>
#include "../src/engine/AudioEngine.h"
#include "../src/mixer/StateJson.h"
#include "../src/mixer/GlobalOsc.h"
#include "../src/mixer/WebRemote.h"
#include "../src/backends/digiface/DigifaceSync.h"
using namespace wm; using namespace wm::mixer;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)
using RM = RoutingMatrix;

// Runs a stereo strip with left = 0.5 and right = 0.25 (constant) and returns what bus 0 plays.
static void play(Mixer& m, RM& rt, float& l, float& r, float* meter = nullptr, bool post = false) {
    engine::AudioEngine e(m, rt); e.setPostFxMeters(post); std::vector<float> a(512, 0.5f), b(512, 0.25f); std::vector<std::vector<float>> o(48, std::vector<float>(512)); std::vector<float*> op; for (auto& v : o) op.push_back(v.data());
    std::vector<const float*> in(64, a.data()), inR(64, b.data()); e.sync(); for (int k = 0; k < 60; ++k) e.processStereo(in.data(), inR.data(), op.data(), 512);
    l = o[0][511]; r = o[1][511]; if (meter) { meter[0] = e.inputPeakDb(0, 0); meter[1] = e.inputPeakDb(0, 1); }
}
struct SimMix {   // the part of TotalMix this link needs: it stores what it is sent, echoes it and answers /sendall
    OscMap v; int refused = 1; std::vector<OscMessage> out; int writes = 0; OscMap other;   // other: what its snapshot 2 holds
    void in(const std::vector<OscOut>& ms) {
        for (auto& m : ms) {
            if (m.address == "/sendall") { if (refused-- > 0) continue; for (auto& kv : v) if (kv.second != 0.0f || kv.first.compare(0, 5, "/mix/") != 0) out.push_back({kv.first, {kv.second}, {}}); out.push_back({"/status/device", {}, {"Digiface USB"}}); }
            else if (m.address == "/snapshot/load/2") { v = other; out.push_back({"/snapshot/load/1", {0.0f}, {}}); out.push_back({"/snapshot/load/2", {2.0f}, {}}); }
            else if (m.address.compare(0, 5, "/send") == 0) out.push_back({"/status/connection", {1.0f}, {}});
            else { v[m.address] = m.f; ++writes; out.push_back({m.address, {m.f}, {}}); }
        }
    }
};
int main() {
    {   // matrix mono mode: every crosspoint, in the engine and in the Digiface's own mixer, with width, phase and balance
        for (int f = 0; f < 16; ++f) for (float width : {1.0f, 0.5f}) for (float pan : {0.0f, 0.5f}) for (bool ph : {false, true}) {
            Mixer m(1, 1); RM rt(1, 1); auto& c = m.state().channels[0]; c.stereoLinked = true; c.hwFirst = 0; c.width = width; c.pan = pan; c.phaseL = ph; m.state().buses[0].hwFirst = 0; rt.set(0, 0, -6);
            rt.setCross(0, 0, RM::LL, f & 1); rt.setCross(0, 0, RM::RR, f & 2); rt.setCross(0, 0, RM::LR, f & 4); rt.setCross(0, 0, RM::RL, f & 8);
            float l, r; play(m, rt, l, r);
            digiface::RecordingTransport t; digiface::Sync s(t); s.setRouting(&rt); double hw[2] = {0, 0}; const double in[2] = {0.5, 0.25};
            for (auto& kv : s.routes(m)) hw[(kv.first >> 9) & 1] += digiface::decodeAmp(kv.second) * in[kv.first & 1];
            CHECK(std::fabs(l - hw[0]) < 2e-3 && std::fabs(r - hw[1]) < 2e-3);
            if (width == 1.0f && pan == 0 && !ph) { const float g = 0.5012f; CHECK(std::fabs(l - g * ((f & 1 ? 0.5f : 0) + (f & 8 ? 0.25f : 0))) < 1e-3f && std::fabs(r - g * ((f & 2 ? 0.25f : 0) + (f & 4 ? 0.5f : 0))) < 1e-3f); }
        }
        Mixer m(1, 1); RM rt(1, 1); rt.set(0, 0, -3); rt.setMuted(0, 0, true); rt.setCross(0, 0, RM::RR, false); rt.setCross(0, 0, RM::LR, true); rt.setCross(0, 0, RM::RL, true); m.state().buses[0].loopback = true;
        for (int f = 0; f < 64; ++f) { rt.setFlags(0, 0, f); State s = m.state(); RM q(1, 1); CHECK(fromJson(toJson(m.state(), rt), s, q) && q.flags(0, 0) == f && q.get(0, 0) == -3 && s.buses[0].loopback); }
    }
    {   // post FX meters: a 12 dB cut shows after the effects only
        Mixer m(1, 1); RM rt(1, 1); auto& c = m.state().channels[0]; c.stereoLinked = true; c.fx.eqOn = true; c.fx.lowGain = -12; c.fx.lowFreq = 200; float l, r, a[2], b[2];
        play(m, rt, l, r, a, false); play(m, rt, l, r, b, true); std::printf("  meter before FX %.1f / %.1f dB, after %.1f / %.1f dB\n", a[0], a[1], b[0], b[1]);
        CHECK(std::fabs(a[0] + 6.02f) < 0.1f && std::fabs(a[1] + 12.04f) < 0.1f && std::fabs(b[0] + 18.0f) < 0.4f && std::fabs(b[1] + 24.0f) < 0.4f);
    }
    auto desk = [](Mixer& m, RM& rt) {
        auto& s = m.state(); s.channels[0].hwFirst = 0; s.channels[0].stereoLinked = true; s.channels[1].hwFirst = 2; s.channels[2].hwFirst = 0; s.channels[2].playback = true; s.channels[2].stereoLinked = true;
        s.buses[0].hwFirst = 0; s.buses[0].controlRoom = true; s.buses[0].crRole = 1; s.buses[1].hwFirst = 2; s.buses[1].controlRoom = true; s.buses[1].crRole = 2; s.buses[2].hwFirst = 32; s.buses[2].name = "Phones"; (void)rt; };
    {   // the table reads back to the same mix, value by value
        Mixer a(4, 3), b(4, 3); RM ra(4, 3), rb(4, 3); desk(a, ra); desk(b, rb); auto& s = a.state();
        ra.set(0, 0, -7.5f); ra.set(2, 2, 0); ra.set(1, 2, -40); s.channels[1].mute = true; s.channels[0].pan = -0.25f; s.channels[0].phaseR = true; s.buses[0].volumeDb = -18; s.buses[0].dim = true; s.buses[2].mute = true; s.buses[2].loopback = true; s.fn.talkback = true;
        for (auto& kv : globalOscParams(s, ra)) CHECK(applyGlobalOsc(b.state(), rb, {kv.first, {kv.second}, {}}).known);
        const auto x = globalOscParams(s, ra), y = globalOscParams(b.state(), rb); CHECK(x.size() == y.size()); for (auto& kv : x) CHECK(std::fabs(kv.second - y.at(kv.first)) < 1e-3f);
        CHECK(!x.count("/mix/in/0/2/faderlin") && x.count("/mix/in/0/32/faderlin"));   // monitor B plays the Main mix: no faders of its own
        CHECK(!applyGlobalOsc(b.state(), rb, {"/mix/in/99/0/faderlin", {1}, {}}).known && !applyGlobalOsc(b.state(), rb, {"/output/x/mute", {1}, {}}).known && !applyGlobalOsc(b.state(), rb, {"/1/volume1", {1}, {}}).known);
        CHECK(applyGlobalOsc(b.state(), rb, {"/snapshot/load/3", {1}, {}}).snapshot == 2 && applyGlobalOsc(b.state(), rb, {"/sendall", {2}, {}}).wantsAll);
        const float keep = b.state().buses[0].volumeDb; applyGlobalOsc(b.state(), rb, {"/output/0/faderlin", {NAN}, {}}); CHECK(b.state().buses[0].volumeDb == keep);
    }
    {   // the link: reads first, never writes while reading, then both ways, no echo fights, lost and found
        SimMix t; t.v = {{"/mix/in/0/0/faderlin", dbToOscFader(-12)}, {"/mix/in/0/0/balpan", 0.5f}, {"/mix/pb/0/0/faderlin", dbToOscFader(0)}, {"/mix/pb/0/32/faderlin", dbToOscFader(-3)}, {"/output/0/faderlin", dbToOscFader(-30)}, {"/output/32/faderlin", dbToOscFader(-20)},
                         {"/output/0/mute", 0}, {"/input/2/mute", 1}, {"/controlroom/dim", 0}, {"/controlroom/speakerb", 0}};
        Mixer m(4, 3); RM rt(4, 3); desk(m, rt); auto& s = m.state(); s.buses[0].volumeDb = 0; rt.set(1, 0, 0); s.channels[0].gainDb = -5; rt.set(3, 0, -1);   // strip 3 is software only
        TotalMixPeer p; uint32_t now = 1000; p.start(now); bool ch = false; int before = 0;
        auto step = [&](int ms) { for (int i = 0; i < ms; i += 33) { now += 33; t.in(p.tick(s, rt, now, ch)); auto in = t.out; t.out.clear(); for (auto& x : in) p.onMessage(s, rt, x, now); if (p.state() != TotalMixPeer::State_::Linked) before = t.writes; } };
        step(6000); CHECK(p.state() == TotalMixPeer::State_::Linked && before == 0 && t.writes == 0 && p.device() == "Digiface USB");
        CHECK(std::fabs(rt.get(0, 0) + 12) < 0.05f && s.channels[0].gainDb == 0 && s.channels[0].pan == 0.5f && std::fabs(s.buses[0].volumeDb + 30) < 0.05f && s.channels[1].mute && !rt.routed(1, 0) && rt.get(3, 0) == -1);
        rt.set(0, 0, -20); s.buses[0].dim = true; step(100); CHECK(std::fabs(oscFaderToDb(t.v["/mix/in/0/0/faderlin"]) + 20) < 0.05f && t.v["/controlroom/dim"] == 1 && t.writes == 2);
        rt.set(0, 0, -25); step(33); p.onMessage(s, rt, {"/mix/in/0/0/faderlin", {dbToOscFader(-20)}, {}}, now); CHECK(rt.get(0, 0) == -25);   // late echo of the older value: held back
        step(2000); const int w = t.writes; now += 500; p.onMessage(s, rt, {"/mix/in/0/0/balpan", {-0.5f}, {}}, now); p.onMessage(s, rt, {"/output/0/volume", {-33.0f}, {}}, now);
        CHECK(s.channels[0].pan == -0.5f && std::fabs(s.buses[0].volumeDb + 33) < 0.01f); step(1000); CHECK(t.writes == w);   // what came from there is not sent back
        p.onMessage(s, rt, {"/level/out/0", {-6.5f}, {}}, now); float db; CHECK(p.level(2, 0, db) && db == -6.5f && !p.level(2, 1, db));
        now += 5000; p.tick(s, rt, now, ch); CHECK(p.state() == TotalMixPeer::State_::Lost && (!p.level(2, 0, db) || db == -120.0f)); t.v["/output/0/faderlin"] = dbToOscFader(-10); s.buses[0].volumeDb = 0; step(5000);
        CHECK(p.state() == TotalMixPeer::State_::Linked && std::fabs(s.buses[0].volumeDb + 10) < 0.05f);   // TotalMix came back: its volume wins, nothing jumps
        {   // TotalMix's own snapshots: loading one reads the mix again; what is off there goes off here, and nothing is written into it
            rt.set(1, 0, -9); step(100); t.other = t.v; t.other["/mix/in/0/0/faderlin"] = dbToOscFader(-40); t.other["/mix/in/2/0/faderlin"] = 0; t.other["/output/0/faderlin"] = dbToOscFader(-50); const OscMap want = t.other; const int wr = t.writes;
            p.onMessage(s, rt, {"/snapshot/load/1", {2}, {}}, now); CHECK(p.info().snapshot == 1 && p.state() == TotalMixPeer::State_::Linked);
            p.loadSnapshot(2); step(3000); CHECK(p.state() == TotalMixPeer::State_::Linked && p.info().snapshot == 2 && t.writes == wr && t.v == want);
            CHECK(std::fabs(rt.get(0, 0) + 40) < 0.05f && !rt.routed(1, 0) && std::fabs(s.buses[0].volumeDb + 50) < 0.05f);
            p.onMessage(s, rt, {"/snapshot/load/2", {3}, {}}, now); step(400); CHECK(p.info().snapshotChanged && p.state() == TotalMixPeer::State_::Linked);
        }
        {   // names, pairs, connection and the values that are only read
            p.onMessage(s, rt, {"/input/2/name", {}, {"CAT"}}, now); p.onMessage(s, rt, {"/output/32/name", {}, {"PH"}}, now); p.onMessage(s, rt, {"/input/2/stereo", {1}, {}}, now); p.onMessage(s, rt, {"/input/0/stereo", {1}, {}}, now);
            CHECK(p.takeNames(s) == 2 && s.channels[1].name == "CAT" && s.buses[2].name == "PH" && p.takeNames(s) == 0 && p.pairMismatches(s).size() == 1 && p.pairMismatches(s)[0] == "CAT");
            p.onMessage(s, rt, {"/status/connection", {0}, {}}, now); CHECK(!p.info().connected); p.onMessage(s, rt, {"/controlroom/dimreduction", {-25}, {}}, now); CHECK(s.buses[0].dimDb == -25 && s.buses[1].dimDb == -25);
            p.onMessage(s, rt, {"/controlroom/linkab", {1}, {}}, now); CHECK(s.buses[0].link && s.buses[1].link); p.onMessage(s, rt, {"/mix/in/0/0/fader", {-300}, {}}, now); CHECK(!rt.routed(0, 0));
        }
        rt.set(0, 0, 0); step(100); rt.set(0, 0, kNoRoute); step(100); CHECK(t.v["/mix/in/0/0/faderlin"] == 0.0f);
    }
    {   // reference track: same loudness as the mix, the mix meters do not see it, no jump at the switch
        Mixer m(1, 1); RM rt(1, 1); rt.set(0, 0, 0); m.state().buses[0].controlRoom = true; m.state().buses[0].crRole = 1; engine::AudioEngine e(m, rt); e.sync();
        std::vector<float> song(48000 * 5); for (size_t i = 0; i < song.size(); ++i) song[i] = 0.8f * float(std::sin(double(i) * 6.283185307 * 1000 / 48000)); e.refTrack.load(song, song, 48000); CHECK(e.refTrack.loaded() && std::fabs(e.refTrack.lufs() - (20 * std::log10(0.8f))) < 0.2f);
        std::vector<float> a(512); std::vector<std::vector<float>> o(48, std::vector<float>(512)); std::vector<float*> op; for (auto& v : o) op.push_back(v.data()); std::vector<const float*> in(64, a.data()); double ph = 0; float last = 0, jump = 0;
        auto run = [&](int blocks) { double s = 0; for (int k = 0; k < blocks; ++k) { for (auto& x : a) { x = 0.1f * float(std::sin(ph)); ph += 6.283185307 * 1000 / 48000; } e.process(in.data(), op.data(), 512); for (float x : o[0]) { jump = std::max(jump, std::fabs(x - last)); last = x; if (k >= blocks / 2) s += double(x) * x; } } return 10 * std::log10(s / (512.0 * (blocks - blocks / 2)) + 1e-12); };
        const double mix = run(300); const float mixL = e.loudness().integrated.load(); e.refTrack.on = true; const double ref = run(300); std::printf("  mix %.2f dB, matched reference %.2f dB, largest step %.4f\n", mix, ref, jump);
        CHECK(std::fabs(mix - ref) < 0.15 && std::fabs(e.loudness().integrated.load() - mixL) < 0.1f && jump < 0.03f);
        e.refTrack.match = false; CHECK(std::fabs(run(300) - 20 * std::log10(0.8 / std::sqrt(2.0))) < 0.1); e.refTrack.trimDb = -6; CHECK(std::fabs(run(300) + 6 - 20 * std::log10(0.8 / std::sqrt(2.0))) < 0.1); e.refTrack.unload(); CHECK(std::fabs(run(300) - mix) < 0.1);
    }
    {   // classic OSC meter levels
        Mixer m(3, 1); m.state().channels[0].stereoLinked = true; OscContext c; auto v = oscLevels(m.state(), c, [](bool, int i, int s) { return i == 0 ? (s ? -30.0f : -6.0f) : -120.0f; });
        CHECK(v.size() == 32 && v[0].address == "/1/level1Left" && std::fabs(v[0].f - 0.9f) < 1e-3f && v[1].s == "-6.0 dBFS" && v[2].f == 0.5f && v[5].s == "-oo");
    }
    {   // phone remote: requests, commands, code
        auto r = parseHttp("POST /do HTTP/1.1\r\nHost: x\r\nX-Code: 123456\r\nContent-Length: 7\r\n\r\nm 0 1\nx"); CHECK(r.complete && r.method == "POST" && r.path == "/do" && r.code == "123456" && r.body == "m 0 1\nx");
        CHECK(!parseHttp("GET / HTTP/1.1\r\nHo").complete && parseHttp("PUT / HTTP/1.1\r\n\r\n").bad && parseHttp("GET /\r\n\r\n").bad && parseHttp("POST / H\r\nContent-Length: -5\r\n\r\n").bad && parseHttp("POST / H\r\nContent-Length: 99999\r\n\r\n").bad && !parseHttp("POST / H\r\nContent-Length: 5\r\n\r\nab").complete && parseHttp(std::string(9000, 'a')).bad);
        CodeGuard g; CHECK(g.check("", "", 0) == CodeGuard::Wrong); for (int i = 0; i < 4; ++i) CHECK(g.check("000000", "123456", 1) == CodeGuard::Wrong); CHECK(g.check("123456", "123456", 5000) == CodeGuard::Locked && g.check("123456", "123456", 10002) == CodeGuard::Ok);
        Mixer m(2, 3); RM rt(2, 3); auto& s = m.state(); s.buses[0].controlRoom = s.buses[1].controlRoom = true; s.buses[0].crRole = 1; s.buses[1].crRole = 2; s.fn.monitorCapDb = -10; rt.set(1, 0, -3); s.channels[0].name = "K\"ick";
        CHECK(webCommand(s, rt, "f 0 2 -7.5").changed && rt.get(0, 2) == -7.5f && webCommand(s, rt, "f 0 2 -120").changed && !rt.routed(0, 2) && webCommand(s, rt, "m 1 1").changed && s.channels[1].mute);
        CHECK(webCommand(s, rt, "v 0 5").changed && s.buses[0].volumeDb == -10.0f && webCommand(s, rt, "mon 1").changed && monitorSelected(s) == 1 && webCommand(s, rt, "dim 1").changed && s.buses[1].dim && webCommand(s, rt, "snap Mix 1").snapshot == "Mix 1");
        CHECK(webCommand(s, rt, "f 1 1 -9").changed && s.buses[1].ownMix && rt.get(1, 1) == -9 && rt.get(1, 0) == -3);   // moving a fader of monitor B gives it a mix of its own
        for (const char* bad : {"", " ", "f", "f 9 0 0", "f 0 9 0", "f -1 0 0", "f 0 0 nan", "v 77 0", "mon 9", "zz 1", "m 1e30 1", "bm -3 1"}) CHECK(!webCommand(s, rt, bad).changed);
        const auto j = webState(s, rt, {"A\"b"}, "ok", [](bool, int) { return -200.0f; }); CHECK(j.find("K\\\"ick") != std::string::npos && j.find("\"sel\":1") != std::string::npos && j.find("-200") == std::string::npos && j.back() == '}');
    }
    std::puts("gapfill: passed"); return 0;
}
