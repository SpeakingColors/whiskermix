// Mackie Control: RME's element table, feedback to the surface, and text options in the settings file.
#include <cstdio>
#include "../src/mixer/Layout.h"
#include "../src/mixer/Mackie.h"
#include "../src/mixer/Settings.h"
using namespace wm::mixer;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    auto b = buildFromLayout(studioLayout()); auto& st = b.mixer.state(); auto& rt = b.routing; MackieSurface s;
    int sub = 0; for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].name == "Main") sub = int(i);
    auto msg = [&](std::vector<uint8_t> m) { return s.handle(st, rt, sub, m.data(), int(m.size())); };
    auto fader = [&](int ch, float db) { const int v = int(std::lround(dbToOscFader(db) * 16380)); return msg({uint8_t(0xE0 | ch), uint8_t(v & 127), uint8_t(v >> 7)}); };
    auto has = [](const std::vector<std::vector<uint8_t>>& v, std::vector<uint8_t> m) { return std::find(v.begin(), v.end(), m) != v.end(); };
    // faders: strip 2 of the inputs in the current submix; 0 takes the route away; master fader = Main Out
    CHECK(fader(1, -10).changed && std::fabs(stripFaderDb(st, rt, 1, sub, false) + 10) < 0.05f);
    CHECK(msg({0xE1, 0, 0}).changed && !rt.routed(1, sub));
    CHECK(fader(8, -30).changed && std::fabs(st.buses[size_t(sub)].volumeDb + 30) < 0.05f);
    // V-Pot: right 5 steps, left 5 steps, press = centre
    CHECK(msg({0xB0, 16, 5}).changed && std::fabs(st.channels[0].pan - 0.1f) < 1e-4f && msg({0xB0, 16, 0x45}).changed && st.channels[0].pan == 0);
    msg({0xB0, 16, 63}); CHECK(st.channels[0].pan == 1); msg({0x90, 32, 127}); CHECK(st.channels[0].pan == 0);
    // mute, solo, select, releases do nothing
    CHECK(msg({0x90, 16, 127}).changed && st.channels[0].mute && !msg({0x90, 16, 0}).changed && st.channels[0].mute); msg({0x90, 16, 127});
    msg({0x90, 9, 127}); CHECK(st.channels[1].solo); msg({0x90, 9, 127}); msg({0x90, 26, 127}); CHECK(s.selected == 2);
    // bank and channel steps, rows; REC picks the submix; every other button is the note of chapter 22.5
    msg({0x90, 47, 127}); CHECK(s.offset == 8); msg({0x90, 48, 127}); CHECK(s.offset == 7); msg({0x90, 46, 127}); CHECK(s.offset == 0); msg({0x90, 46, 127}); CHECK(s.offset == 0);
    msg({0x90, 97, 127}); CHECK(s.row == 1); fader(0, 0); CHECK(st.channels[11].name == "COMPUTER" && std::fabs(stripFaderDb(st, rt, 11, sub, false)) < 0.05f);
    msg({0x90, 97, 127}); CHECK(s.row == 2); fader(3, -20); CHECK(std::fabs(st.buses[size_t(MackieSurface::strips(st, 2)[3])].volumeDb + 20) < 0.05f);
    CHECK(msg({0x90, 2, 127}).submixBus == MackieSurface::strips(st, 2)[2]);
    CHECK(msg({0x90, 93, 127}).changed && st.buses[size_t(sub)].dim && msg({0x90, 94, 127}).changed && st.fn.talkback && msg({0x90, 56, 127}).snapshot == 2);
    CHECK(msg({0x90, 62, 127}).changed && st.fn.cueBus == sub && msg({0x90, 62, 127}).changed && st.fn.cueBus == -1);
    // feedback: names and lights once, then nothing until something changes
    msg({0x90, 96, 127}); msg({0x90, 96, 127}); CHECK(s.row == 0); s.clear(); st.channels[0].mute = true;
    auto f = s.feedback(st, rt, sub, 2); CHECK(has(f, {0x90, 16, 127}) && has(f, {0x90, 17, 0}) && has(f, {0x90, 26, 127}) && has(f, {0x90, 93, 127}) && has(f, {0xB0, 48, 0x16}));
    bool lcd = false; for (auto& m : f) if (m.size() == 64 && m[0] == 0xF0 && m[6] == 0) lcd = std::string(m.begin() + 7, m.begin() + 21) == "SYNTH  B1     "; CHECK(lcd);
    CHECK(s.feedback(st, rt, sub, 2).empty()); st.channels[0].mute = false; f = s.feedback(st, rt, sub, 2); CHECK(f.size() == 2 || f.size() == 1); CHECK(has(f, {0x90, 16, 0}));
    // the motor follows the mixer, not a fader that is held; our own position coming back changes nothing
    st.channels[0].trim = true; st.channels[0].gainDb = 0; f = s.feedback(st, rt, sub, 2); std::vector<uint8_t> mv; for (auto& m : f) if (m[0] == 0xE0) mv = m; CHECK(!mv.empty() && !msg(mv).changed);
    msg({0x90, 104, 127}); st.channels[0].gainDb = -20; for (auto& m : s.feedback(st, rt, sub, 2)) CHECK(m[0] != 0xE0); msg({0x90, 104, 0}); bool moved = false; for (auto& m : s.feedback(st, rt, sub, 2)) moved |= m[0] == 0xE0; CHECK(moved);
    MackieLevels lv; lv.in.assign(st.channels.size(), -120); lv.in[0] = 0; f = s.feedback(st, rt, sub, 2, &lv); CHECK(has(f, {0xD0, 0x0C}) && has(f, {0xD0, 0x10}));
    // short and odd messages never break anything
    for (int a = 0x80; a < 0x100; ++a) for (int d = 0; d < 128; ++d) { uint8_t m[3] = {uint8_t(a), uint8_t(d), 127}; for (int n = 0; n <= 3; ++n) s.handle(st, rt, sub, m, n); }
    Settings t, u; t.setStr("rcIn2", "X-Touch \"One\""); t.setOpt("a", 2); CHECK(u.fromJson(t.toJson()) && u.getStr("rcIn2") == "X-Touch One" && u.getOpt("a", 0) == 2 && u.getStr("none").empty());
    std::puts("mackie: passed"); return 0;
}
