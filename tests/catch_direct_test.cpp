// Needs a running PipeWire with a session manager: see tests/catch_direct.sh. A stand-in Digiface, a stand-in DAW that plays straight to it,
// and a stand-in mixer node; the real patch bay code must lead channels 1 and 2 through the mixer and leave the others alone.
#include "../src/pipewire/PipeGraph.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
int main() {
    wm::pw::PipeGraph g; wm::pw::PipeGraph::Config c; c.takeDefault = false; c.catchDirect = true;
    c.strips.push_back({0, true, true, 0}); c.buses.push_back({0, true, 0});
    if (!g.start()) { std::puts("no PipeWire"); return 1; }
    g.setConfig(c); std::string cmd;
    while (std::getline(std::cin, cmd)) {
        if (cmd == "off") { c.catchDirect = false; g.setConfig(c); } else if (cmd == "on") { c.catchDirect = true; g.setConfig(c); } else if (cmd == "quit") break;
        const auto s = g.status(); std::printf("caught %d foreign %d digiface %d missing %d\n", s.caught, s.foreign, s.digiface, s.missing); std::fflush(stdout);
    }
    g.stop(); return 0;
}
