// Opens the MIDI input chosen for remote control (Settings, Remote control) and queues its short messages for the message thread.
// With Mackie Control on and an output port chosen it also answers the surface (lights, motors, display); see Mackie.h for how a wired loop goes quiet.
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class RemoteMidiIn : public juce::MidiInputCallback {
public:
    ~RemoteMidiIn() override { close(); }
    // Opens the port with this name (or closes when the name is empty or the port is gone). Returns true when a port is open.
    bool open(const std::string& name) {
        if (name == openName && in) return true;
        close();
        if (name.empty()) return false;
        for (auto& d : juce::MidiInput::getAvailableDevices())
            if (d.name.toStdString() == name) { in = juce::MidiInput::openDevice(d.identifier, this); if (in) { in->start(); openName = name; } break; }
        return in != nullptr;
    }
    void close() { if (in) in->stop(); in.reset(); openName.clear(); std::lock_guard<std::mutex> l(mu); q.clear(); }
    bool isOpen() const { return in != nullptr; }
    const std::string& portName() const { return openName; }
    static std::vector<std::string> ports() { std::vector<std::string> v; for (auto& d : juce::MidiInput::getAvailableDevices()) v.push_back(d.name.toStdString()); return v; }
    // Message thread: the messages received since the last call (at most 512 are kept; a flood drops the oldest).
    std::vector<std::array<uint8_t, 3>> poll() { std::lock_guard<std::mutex> l(mu); std::vector<std::array<uint8_t, 3>> out; out.swap(q); return out; }
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override {
        if (m.getRawDataSize() != 3) return;   // every remote command used here has three bytes
        const auto* d = m.getRawData();
        std::lock_guard<std::mutex> l(mu);
        if (q.size() >= 512) q.erase(q.begin());
        q.push_back({d[0], d[1], d[2]});
    }
    // The output port that carries lights, motor faders and the display of a Mackie Control surface. Returns true when it was opened just now.
    bool openOut(const std::string& name) {
        if (name.empty()) { out.reset(); outName.clear(); return false; }
        if (out && name == outName) { for (auto& d : juce::MidiOutput::getAvailableDevices()) if (d.name.toStdString() == name) return false; }   // still there
        out.reset(); outName.clear();
        for (auto& d : juce::MidiOutput::getAvailableDevices()) if (d.name.toStdString() == name) { out = juce::MidiOutput::openDevice(d.identifier); if (out) outName = name; break; }
        return out != nullptr;
    }
    bool outOpen() const { return out != nullptr; }
    void send(const std::vector<uint8_t>& m) { if (out && !m.empty()) out->sendMessageNow(juce::MidiMessage(m.data(), int(m.size()))); }
    static std::vector<std::string> outPorts() { std::vector<std::string> v; for (auto& d : juce::MidiOutput::getAvailableDevices()) v.push_back(d.name.toStdString()); return v; }
private:
    std::unique_ptr<juce::MidiOutput> out; std::string outName;
    std::unique_ptr<juce::MidiInput> in; std::string openName; std::mutex mu; std::vector<std::array<uint8_t, 3>> q;
};
