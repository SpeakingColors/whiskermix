// WhiskerMix's own patch bay on Linux. It makes the devices other programs play to ("WhiskerMix Computer", "WhiskerMix 3/4", "WhiskerMix Chat")
// and record from ("WhiskerMix Stream", "WhiskerMix Mic"), connects them and the interface to the mixer's ports, puts the Digiface in the
// profile where every channel is its own port, and can make "WhiskerMix Computer" the system's output while the app runs.
// Everything it makes disappears with the app, and the system's output is put back.
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "LinkPlan.h"

namespace wm::pw {

class PipeGraph {
public:
    struct Config {
        std::string device;            // node name of the chosen output; empty = automatic (the Digiface, else the system's output)
        bool takeDefault = true;       // programs play into WhiskerMix (automatic device: only when it is the Digiface)
        bool catchDirect = false;      // a program that plays straight to the interface's channels 1 and 2 is led through the first playback strip
        bool hardwareMix = false;      // the Digiface mixes: it gets the playback channels before the faders, the mixer's own outputs stay out of it
        int quantum = 0, rate = 0;     // 0 = left to the system
        std::vector<StripIn> strips; std::vector<BusOut> buses;
        bool operator==(const Config& o) const { return device == o.device && takeDefault == o.takeDefault && catchDirect == o.catchDirect && hardwareMix == o.hardwareMix && quantum == o.quantum && rate == o.rate && strips == o.strips && buses == o.buses; }
    };
    struct Status {
        bool running = false, deviceFound = false, digiface = false, defaultTaken = false, hardwareMix = false, hdmi = false;
        std::string device;            // description of the interface in use
        std::string nodeName; int channelsIn = 0, channelsOut = 0, links = 0, missing = 0;
        int foreign = 0;               // programs that play straight to the interface, past WhiskerMix
        int caught = 0;                // channels of such programs that go through WhiskerMix now
        std::vector<std::pair<std::string, std::string>> devices;   // node name, description
    };
    PipeGraph();
    ~PipeGraph();
    bool start();
    void stop();                       // puts the system's output back
    void setConfig(const Config&);
    Status status() const;
private:
    struct Impl; Impl* d_;
};

}  // namespace wm::pw
