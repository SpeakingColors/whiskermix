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
        std::string screen;            // node name of the output speaker C plays on; empty = automatic
        bool surround = false;         // "WhiskerMix 5.1" exists and the HDMI output is put in 5.1
        bool surroundDefault = false;  // new programs play to "WhiskerMix 5.1" (speaker C plays now), not to "WhiskerMix Computer"
        int quantum = 0, rate = 0;     // 0 = left to the system
        std::vector<StripIn> strips; std::vector<BusOut> buses;
        bool operator==(const Config& o) const { return device == o.device && takeDefault == o.takeDefault && catchDirect == o.catchDirect && hardwareMix == o.hardwareMix && screen == o.screen && surround == o.surround && surroundDefault == o.surroundDefault && quantum == o.quantum && rate == o.rate && strips == o.strips && buses == o.buses; }
    };
    struct Status {
        bool running = false, deviceFound = false, digiface = false, defaultTaken = false, hardwareMix = false, hdmi = false;
        std::string device;            // description of the interface in use
        std::string nodeName; int channelsIn = 0, channelsOut = 0, links = 0, missing = 0;
        int foreign = 0;               // programs that play straight to the interface, past WhiskerMix
        int insists = 0;               // channels that go past WhiskerMix because their program keeps putting the direct connection back
        bool dawDevice = false;        // a program uses "WhiskerMix DAW"
        std::string screen, screenName; int screenChannels = 0;   // speaker C: node name, description, how many of FL FR FC LFE SL SR it has
        std::vector<std::pair<std::string, std::string>> screens;   // every output speaker C could play on
        int caught = 0;                // channels of such programs that go through WhiskerMix now
        std::vector<std::pair<std::string, std::string>> devices;   // node name, description
    };
    PipeGraph();
    ~PipeGraph();
    bool start();
    void stop();                       // puts the system's output back
    void setConfig(const Config&);
    Status status() const;
    std::string report();              // what plays where, as text to paste; without serial numbers. Waits up to a second
private:
    struct Impl; Impl* d_;
};

}  // namespace wm::pw
