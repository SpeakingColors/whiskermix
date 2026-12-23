// The listener of the phone remote (see mixer/WebRemote.h). One thread answers one short request at a time: the page, the state (which the message
// thread refreshes a few times a second) and commands (queued for the message thread). Nothing leaves the local network by itself.
#pragma once
#include "BinaryData.h"
#include <juce_core/juce_core.h>
#include <mutex>
#include "../mixer/WebRemote.h"

class WebRemoteServer : private juce::Thread {
public:
    WebRemoteServer() : juce::Thread("WhiskerMix phone remote") {}
    ~WebRemoteServer() override { close(); }
    bool open(int port, const std::string& code) {
        { std::lock_guard<std::mutex> l(mu); code_ = code; }
        if (sock && port == port_) return true;
        close(); auto s = std::make_unique<juce::StreamingSocket>(); if (!s->createListener(port)) return false;
        sock = std::move(s); port_ = port; startThread(); return true;
    }
    void close() { signalThreadShouldExit(); if (sock) sock->close(); stopThread(2000); sock.reset(); port_ = -1; }
    bool isOpen() const { return sock != nullptr; }
    void setState(std::string s) { std::lock_guard<std::mutex> l(mu); state_ = std::move(s); }
    bool wanted() const { return juce::Time::getMillisecondCounter() - asked_.load() < 3000; }   // a phone is looking: only then is the state worth building
    std::vector<std::string> poll() { std::lock_guard<std::mutex> l(mu); std::vector<std::string> v; v.swap(q_); return v; }
private:
    void run() override {
        while (!threadShouldExit() && sock) {
            if (sock->waitUntilReady(true, 200) != 1) continue;
            std::unique_ptr<juce::StreamingSocket> c(sock->waitForNextConnection()); if (c) serve(*c);
        }
    }
    void serve(juce::StreamingSocket& c) {
        std::string in; char b[2048]; wm::mixer::HttpRequest r; const auto t0 = juce::Time::getMillisecondCounter();
        while (!threadShouldExit() && juce::Time::getMillisecondCounter() - t0 < 800) {
            if (c.waitUntilReady(true, 200) != 1) continue;
            const int n = c.read(b, int(sizeof b), false); if (n <= 0) return;
            in.append(b, size_t(n)); r = wm::mixer::parseHttp(in); if (r.bad || r.complete) break;
        }
        if (!r.complete) { reply(c, "400 Bad Request", "text/plain", "bad request"); return; }
        if (r.method == "GET" && (r.path == "/" || r.path == "/index.html")) { reply(c, "200 OK", "text/html; charset=utf-8", std::string(BinaryData::remote_html, size_t(BinaryData::remote_htmlSize))); return; }
        if (r.path != "/state" && r.path != "/do") { reply(c, "404 Not Found", "text/plain", "not here"); return; }
        std::string code; { std::lock_guard<std::mutex> l(mu); code = code_; }
        const auto ok = guard.check(r.code, code, juce::Time::currentTimeMillis());
        if (ok != wm::mixer::CodeGuard::Ok) { reply(c, ok == wm::mixer::CodeGuard::Locked ? "429 Too Many Requests" : "403 Forbidden", "text/plain", "code"); return; }
        asked_.store(juce::Time::getMillisecondCounter());
        std::lock_guard<std::mutex> l(mu);
        if (r.path == "/do" && r.method == "POST") { for (size_t p = 0; p < r.body.size() && q_.size() < 256;) { size_t e = r.body.find('\n', p); if (e == std::string::npos) e = r.body.size(); if (e > p) q_.push_back(r.body.substr(p, e - p)); p = e + 1; } reply(c, "200 OK", "text/plain", "ok"); }
        else reply(c, "200 OK", "application/json", state_);
    }
    static void reply(juce::StreamingSocket& c, const char* status, const char* type, const std::string& body) {
        const std::string h = std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(body.size()) +
            "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'\r\nConnection: close\r\n\r\n" + body;
        for (size_t p = 0; p < h.size();) { if (c.waitUntilReady(false, 500) != 1) return; const int n = c.write(h.data() + p, int(std::min<size_t>(h.size() - p, 16384))); if (n <= 0) return; p += size_t(n); }
    }
    std::unique_ptr<juce::StreamingSocket> sock; int port_ = -1; std::mutex mu; std::string code_, state_ = "{}"; std::vector<std::string> q_; std::atomic<juce::uint32> asked_{0}; wm::mixer::CodeGuard guard;
};
