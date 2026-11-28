// Monitor outputs (speaker sets A, B, C, ...): selection, commands, engine silencing and the Digiface hardware writes.
#include <cstdio>
#include <cstdlib>
#include "../src/mixer/MixerModel.h"
#include "../src/backends/digiface/DigifaceSync.h"
#include "../src/mixer/StateJson.h"
using namespace wm::mixer;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

static State make(bool withC) {
    State s; s.buses.resize(withC ? 4 : 3);
    s.buses[0].name = "A"; s.buses[0].controlRoom = true; s.buses[0].crRole = 1; s.buses[0].hwFirst = 0;
    s.buses[1].name = "B"; s.buses[1].controlRoom = true; s.buses[1].crRole = 2; s.buses[1].hwFirst = 2;
    s.buses[2].name = "Phones"; s.buses[2].controlRoom = true; s.buses[2].crRole = 3; s.buses[2].hwFirst = 32;
    if (withC) { s.buses[3].name = "HDMI"; s.buses[3].controlRoom = true; s.buses[3].crRole = 8; s.buses[3].hwFirst = -1; }
    return s;
}

int main() {
    // order and letters; phones are never monitors
    { State s = make(true); auto v = monitorBuses(s); CHECK(v.size() == 3 && v[0] == 0 && v[1] == 1 && v[2] == 3);
      CHECK(monitorLetter(0) == 'A' && monitorLetter(2) == 'C' && isMonitorRole(8) && !isMonitorRole(3) && !isMonitorRole(7)); }
    // without C it still behaves like the old Main / Speaker B pair
    { State s = make(false); CHECK(monitorBuses(s).size() == 2 && monitorSelected(s) == 0);
      CHECK(selectMonitor(s, 1) && monitorSelected(s) == 1 && s.buses[1].solo && !s.buses[0].solo); CHECK(!selectMonitor(s, 2)); }
    // old states without roles: first two control room buses are A and B, a third plain one is C
    { State s; s.buses.resize(3); for (auto& b : s.buses) b.controlRoom = true;
      auto v = monitorBuses(s); CHECK(v.size() == 3 && v[0] == 0 && v[1] == 1 && v[2] == 2); }
    // select, step with wrap-around, only one soloed
    { State s = make(true); CHECK(monitorSelected(s) == 0);
      CHECK(stepMonitor(s, 1) == 1); CHECK(stepMonitor(s, 1) == 2); CHECK(s.buses[3].solo && !s.buses[0].solo && !s.buses[1].solo);
      CHECK(stepMonitor(s, 1) == 0); CHECK(stepMonitor(s, -1) == 2); CHECK(monitorSelected(s) == 2); }
    // one monitor only: nothing to switch
    { State s; s.buses.resize(1); s.buses[0].controlRoom = true; s.buses[0].crRole = 1; CHECK(stepMonitor(s, 1) == -1); CHECK(monitorSelected(s) == 0); }
    // commands act on the selected monitor
    { State s = make(true); selectMonitor(s, 2); s.buses[3].volumeDb = -30.0f;
      CHECK(applyMonitorCmd(s, MonitorCmd::VolumeUp, 2.0f) && s.buses[3].volumeDb == -28.0f);
      CHECK(applyMonitorCmd(s, MonitorCmd::VolumeDown, 5.0f) && s.buses[3].volumeDb == -33.0f && s.buses[0].volumeDb == 0.0f);
      s.buses[3].volumeDb = 6.0f; CHECK(!applyMonitorCmd(s, MonitorCmd::VolumeUp, 2.0f) && s.buses[3].volumeDb == 6.0f);   // never above the fader top (+6 dB), and never pulled down to 0
      s.buses[3].volumeDb = 5.0f; CHECK(applyMonitorCmd(s, MonitorCmd::VolumeUp, 2.0f) && s.buses[3].volumeDb == 6.0f);
      s.buses[3].volumeDb = -119.0f; CHECK(applyMonitorCmd(s, MonitorCmd::VolumeDown, 5.0f) && s.buses[3].volumeDb == -120.0f);
      CHECK(applyMonitorCmd(s, MonitorCmd::MuteToggle) && s.buses[3].mute && applyMonitorCmd(s, MonitorCmd::MuteToggle) && !s.buses[3].mute);
      CHECK(applyMonitorCmd(s, MonitorCmd::DimToggle) && s.buses[3].dim);
      CHECK(applyMonitorCmd(s, MonitorCmd::SelectA) && monitorSelected(s) == 0 && applyMonitorCmd(s, MonitorCmd::SelectB) && monitorSelected(s) == 1);
      CHECK(applyMonitorCmd(s, MonitorCmd::SelectC) && monitorSelected(s) == 2 && !applyMonitorCmd(s, MonitorCmd::SelectD)); }
    // linked volumes move together (once each)
    { State s = make(true); s.buses[0].link = s.buses[1].link = true; s.buses[0].volumeDb = -20; s.buses[1].volumeDb = -10;
      CHECK(applyMonitorCmd(s, MonitorCmd::VolumeUp, 3.0f) && s.buses[0].volumeDb == -17 && s.buses[1].volumeDb == -7); }
    // customizable: many monitors, ordered by role
    { State s; s.buses.resize(5); for (int i = 0; i < 5; ++i) { s.buses[size_t(i)].controlRoom = true; }
      s.buses[0].crRole = 1; s.buses[1].crRole = 2; s.buses[2].crRole = 10; s.buses[3].crRole = 8; s.buses[4].crRole = 9;
      auto v = monitorBuses(s); CHECK(v.size() == 5 && v[2] == 3 && v[3] == 4 && v[4] == 2); }
    // Digiface hardware: the selected hardware monitor plays, the other hardware monitor is written as 0; a software monitor (C) silences both
    {
        wm::digiface::RecordingTransport tr; wm::digiface::Sync sync(tr); wm::mixer::Mixer m(0, 4);
        m.state() = make(true); for (auto& b : m.state().buses) b.volumeDb = -10.0f;
        sync.setMonitors(monitorBuses(m.state()), 0); sync.sync(m);
        auto outA = sync.outputs(); const auto idxA = wm::digiface::outputVolume(0, true, -10.0f)[0].index, idxB = wm::digiface::outputVolume(2, true, -10.0f)[0].index;
        CHECK(outA.at(idxA) == wm::digiface::outputVolume(0, true, -10.0f)[0].value);
        CHECK(outA.at(idxB) == wm::digiface::outputVolume(2, true, -120.0f)[0].value);
        sync.setMonitors(monitorBuses(m.state()), 1); sync.sync(m);
        CHECK(sync.outputs().at(idxA) == wm::digiface::outputVolume(0, true, -120.0f)[0].value);
        CHECK(sync.outputs().at(idxB) == wm::digiface::outputVolume(2, true, -10.0f)[0].value);
        sync.setMonitors(monitorBuses(m.state()), 2); sync.sync(m);   // C = HDMI, not on the Digiface
        CHECK(sync.outputs().at(idxA) == wm::digiface::outputVolume(0, true, -120.0f)[0].value);
        CHECK(sync.outputs().at(idxB) == wm::digiface::outputVolume(2, true, -120.0f)[0].value);
    }
    // 5.1 monitor: three stereo buses, the last two follow the first
    {
        State s = make(true);                                  // bus 3 = C (HDMI, role 8)
        s.buses.resize(6);
        s.buses[3].name = kSurroundNames[0];
        s.buses[4].name = kSurroundNames[1]; s.buses[4].followOf = 3;
        s.buses[5].name = kSurroundNames[2]; s.buses[5].followOf = 3;
        auto c = surroundCompanions(s, 3); CHECK(c.size() == 2 && c[0] == 4 && c[1] == 5);
        CHECK(busReference(s, 4) == 3 && busReference(s, 5) == 3 && busReference(s, 3) == 3 && busReference(s, 0) == 0);
        auto mons = monitorBuses(s); CHECK(mons.size() == 3);   // companions are never monitors of their own
        // survives saving and loading, and bad group data is cleaned up
        State back; CHECK(wm::mixer::fromJson(wm::mixer::toJson(s), back)); CHECK(back.buses.size() == 6 && back.buses[4].followOf == 3 && back.buses[5].followOf == 3 && back.buses[3].followOf == -1);
        State bad = s; bad.buses[4].followOf = 4; bad.buses[5].followOf = 99; bad.buses[0].followOf = 99; bad.buses[1].followOf = 4;
        sanitizeBusGroups(bad); CHECK(bad.buses[4].followOf == -1 && bad.buses[5].followOf == -1 && bad.buses[0].followOf == -1 && bad.buses[1].followOf == -1);   // self, out of range and chains are cleared
        // link commands for the six sink ports
        auto cmds = surroundLinkCommands({kSurroundNames[0], kSurroundNames[1], kSurroundNames[2]}, {"sink:FL", "sink:FR", "sink:FC", "sink:LFE", "sink:RL", "sink:RR"});
        CHECK(cmds.size() == 6 && cmds[0] == std::string("pw-link \"whiskermix:System out 5.1 FL/FR L\" \"sink:FL\"") && cmds[3] == std::string("pw-link \"whiskermix:System out 5.1 FC/LFE R\" \"sink:LFE\"") && cmds[5] == std::string("pw-link \"whiskermix:System out 5.1 SL/SR R\" \"sink:RR\""));
        CHECK(surroundLinkCommands({"a"}, {}).empty());
        auto pt = surroundPassthrough(10, 3, c); CHECK(pt.size() == 3 && pt[0] == std::make_pair(10, 3) && pt[1] == std::make_pair(11, 4) && pt[2] == std::make_pair(12, 5) && surroundPassthrough(10, 3, {4}).empty());
    }
    std::printf("monitor: passed\n");
    return 0;
}
