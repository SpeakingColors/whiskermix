// Receives OSC over UDP for remote control (Settings, Remote control, OSC). A background thread reads packets and queues the parsed
// messages for the message thread. WhiskerMix only listens; it sends nothing back. Any device on the network that can reach the port can
// control the mixer while OSC is on.
#pragma once
#include <juce_core/juce_core.h>
#include <mutex>
#include <vector>
#include "../mixer/RemoteOsc.h"

class RemoteOscIn : private juce::Thread {
public:
    RemoteOscIn() : juce::Thread("WhiskerMix OSC") {}
    ~RemoteOscIn() override { close(); }
    // Starts listening on this UDP port (or keeps listening when already on it). Returns false when the port cannot be opened.
    bool open(int port) {
        if (sock && port == openPort) return true;
        close();
        auto s = std::make_unique<juce::DatagramSocket>(false);
        if (!s->bindToPort(port)) return false;
        sock = std::move(s); openPort = port; startThread();
        return true;
    }
    void close() { signalThreadShouldExit(); if (sock) sock->shutdown(); stopThread(1000); sock.reset(); openPort = -1; std::lock_guard<std::mutex> l(mu); q.clear(); }
    bool isOpen() const { return sock != nullptr; }
    int port() const { return openPort; }
    std::vector<wm::mixer::OscMessage> poll() { std::lock_guard<std::mutex> l(mu); std::vector<wm::mixer::OscMessage> out; out.swap(q); return out; }
private:
    void run() override {
        std::vector<uint8_t> buf(8192);
        while (!threadShouldExit() && sock) {
            if (sock->waitUntilReady(true, 100) != 1) continue;
            const int n = sock->read(buf.data(), int(buf.size()), false);
            if (n <= 0) continue;
            auto ms = wm::mixer::parseOscPacket(buf.data(), size_t(n));
            std::lock_guard<std::mutex> l(mu);
            for (auto& m : ms) { if (q.size() >= 512) q.erase(q.begin()); q.push_back(std::move(m)); }
        }
    }
    std::unique_ptr<juce::DatagramSocket> sock; int openPort = -1; std::mutex mu; std::vector<wm::mixer::OscMessage> q;
};
