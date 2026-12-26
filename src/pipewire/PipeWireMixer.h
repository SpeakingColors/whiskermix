#pragma once
#include <string>
#include <vector>
#include "../engine/AudioEngine.h"
namespace wm::pw {
class PipeWireMixer {
public:
    struct Impl;
    PipeWireMixer();
    ~PipeWireMixer();
    bool start(engine::AudioEngine&, const std::vector<std::string>& inputNames,
               const std::vector<std::string>& busNames, const std::string& nodeName = "WhiskerMix");
    void addInput(const std::string& name);   // live: new input port appears in PipeWire
    void addBus(const std::string& name);
    // The four "HW" ports: what the Digiface's playback channels 1 to 4 get while the Digiface mixes. strip = strip * 2 + side, -1 = none;
    // softGain = linear gain of each strip that has no Digiface channel (0 for all others).
    void setDirect(bool on, const int (&strip)[4], const std::vector<float>& softGain);
    int gaps() const; long long lastGap() const;   // how often the sound came too late since the start, and when last (seconds since 1970)
    int rate() const; int quantum() const;    // what PipeWire really runs at (0 = nothing yet)
    void run();
    void quit();
    void stop();
private:
    Impl* d_;
};
}
