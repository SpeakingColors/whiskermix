// Receives OSC over UDP for remote control (Settings, Remote control, OSC). A background thread reads packets and queues the parsed
// messages for the message thread. It remembers the address of the device that sent last, and send() replies to that device on the
// "OSC port out" (OSC feedback, see OscFeedback.h). Any device on the network that can reach the port can control the mixer while OSC is on.
#pragma once
#include <juce_core/juce_core.h>
#include <mutex>
#include <vector>
#include "../mixer/RemoteOsc.h"
#include "../mixer/OscFeedback.h"

class RemoteOscIn : private juce::Thread {
public:
    RemoteOscIn() : juce::Thread("WhiskerMix OSC") {}
    ~RemoteOscIn() override { close(); }
    // Starts listening on this UDP port (or keeps listening when already on it). Returns false when the port cannot be opened.
    bool open(int port, bool thisComputerOnly = false) {
        if (sock && port == openPort) return true;
        close();
        auto s = std::make_unique<juce::DatagramSocket>(false);
        if (!(thisComputerOnly ? s->bindToPort(port, "127.0.0.1") : s->bindToPort(port))) return false;
        sock = std::move(s); openPort = port; startThread();
        return true;
    }
    void close() { signalThreadShouldExit(); if (sock) sock->shutdown(); stopThread(1000); sock.reset(); out.reset(); openPort = -1; std::lock_guard<std::mutex> l(mu); q.clear(); lastIp = {}; }
    bool isOpen() const { return sock != nullptr; }
    int port() const { return openPort; }
    std::vector<wm::mixer::OscMessage> poll() { std::lock_guard<std::mutex> l(mu); std::vector<wm::mixer::OscMessage> res; res.swap(q); return res; }
    // The device that sent the last valid packet ("" before any).
    juce::String remoteIp() const { std::lock_guard<std::mutex> l(mu); return lastIp; }
    // Sends packets to the last remote on this port. Returns false when there is no remote yet or a send failed.
    bool send(int port, const std::vector<std::vector<uint8_t>>& packets) {
        return sendTo(remoteIp(), port, packets);
    }
    bool sendTo(const juce::String& ip, int port, const std::vector<std::vector<uint8_t>>& packets) {
        if (ip.isEmpty() || port < 1 || port > 65535) return false;
        if (!out) out = std::make_unique<juce::DatagramSocket>(false);
        bool ok = true;
        for (const auto& p : packets) ok = out->write(ip, port, p.data(), int(p.size())) == int(p.size()) && ok;
        return ok;
    }
private:
    void run() override {
        std::vector<uint8_t> buf(65536);   // the largest UDP packet: TotalMix sends big ones
        while (!threadShouldExit() && sock) {
            if (sock->waitUntilReady(true, 100) != 1) continue;
            juce::String ip; int senderPort = 0;
            const int n = sock->read(buf.data(), int(buf.size()), false, ip, senderPort);
            if (n <= 0) continue;
            auto ms = wm::mixer::parseOscPacket(buf.data(), size_t(n));
            std::lock_guard<std::mutex> l(mu);
            if (!ms.empty()) lastIp = ip;
            for (auto& m : ms) { if (q.size() >= 65536) q.erase(q.begin()); q.push_back(std::move(m)); }
        }
    }
    std::unique_ptr<juce::DatagramSocket> sock, out; int openPort = -1; mutable std::mutex mu; std::vector<wm::mixer::OscMessage> q; juce::String lastIp;
};
