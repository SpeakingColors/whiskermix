// OSC control: packet parser (OSC 1.0 messages and bundles) and the TotalMix OSC table commands WhiskerMix handles.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../src/mixer/RemoteOsc.h"
using namespace wm::mixer;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

static void pad(std::vector<uint8_t>& b, const std::string& s) { for (char c : s) b.push_back(uint8_t(c)); b.push_back(0); while (b.size() % 4) b.push_back(0); }
static std::vector<uint8_t> msg(const std::string& addr, float v) {
    std::vector<uint8_t> b; pad(b, addr); pad(b, ",f"); uint32_t u; std::memcpy(&u, &v, 4);
    b.push_back(uint8_t(u >> 24)); b.push_back(uint8_t(u >> 16)); b.push_back(uint8_t(u >> 8)); b.push_back(uint8_t(u)); return b;
}
static OscResult send(State& st, RoutingMatrix& rt, OscContext& cx, int sub, const std::string& a, float v, MasterMemory* mem = nullptr) {
    auto b = msg(a, v); auto ms = parseOscPacket(b.data(), b.size()); CHECK(ms.size() == 1 && ms[0].address == a); return handleRemoteOsc(st, rt, cx, sub, ms[0], mem);
}

int main() {
    // parser: float, int, T/F, a string argument, a bundle with two messages, truncated and garbage packets
    { auto b = msg("/1/volume1", 0.5f); auto m = parseOscPacket(b.data(), b.size()); CHECK(m.size() == 1 && m[0].args.size() == 1 && m[0].args[0] == 0.5f); }
    { std::vector<uint8_t> b; pad(b, "/x"); pad(b, ",isTF"); b.insert(b.end(), {0, 0, 0, 7}); pad(b, "hi");
      auto m = parseOscPacket(b.data(), b.size()); CHECK(m.size() == 1 && m[0].args.size() == 3 && m[0].args[0] == 7.0f && m[0].args[1] == 1.0f && m[0].args[2] == 0.0f); }
    { std::vector<uint8_t> b; pad(b, "#bundle"); for (int i = 0; i < 8; ++i) b.push_back(0);
      for (auto& e : {msg("/1/mainDim", 1.0f), msg("/1/volume2", 1.0f)}) { uint32_t n = uint32_t(e.size()); b.insert(b.end(), {uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n)}); b.insert(b.end(), e.begin(), e.end()); }
      auto m = parseOscPacket(b.data(), b.size()); CHECK(m.size() == 2 && m[1].address == "/1/volume2"); }
    { auto b = msg("/1/volume1", 0.5f); for (size_t cut = 0; cut < b.size(); ++cut) parseOscPacket(b.data(), cut); }   // never reads past the end
    { uint8_t junk[64]; for (int i = 0; i < 64; ++i) junk[i] = uint8_t(i * 37); parseOscPacket(junk, 64); std::vector<uint8_t> b; pad(b, "#bundle"); for (int i = 0; i < 8; ++i) b.push_back(0); b.insert(b.end(), {0xFF, 0xFF, 0xFF, 0xFC}); CHECK(parseOscPacket(b.data(), b.size()).empty()); }
    // commands: inputs mono, stereo, mono; playback; outputs Main (monitor), Phones
    Mixer mx(4, 2); RoutingMatrix rt(4, 2); auto& st = mx.state(); OscContext cx;
    st.channels[1].stereoLinked = true; st.channels[3].playback = true;
    st.buses[0].controlRoom = true; st.buses[0].crRole = 1;
    // TotalMix's OSC fader curve: the value/dB pairs from totalmix-volume-control's tests (VolumeManagerTests.cs), the first two being dB text
    // TotalMix sent back for those values
    { const float pr[][2] = {{0.19964331f, -38.2f}, {0.2764855f, -29.9f}, {0.2372316f, -34.0f}, {0.019291464f, -62.1f}, {0.16753459f, -42.0f}, {0.7715054f, -1.5f}, {0.90860224f, 3.0f}, {1.0f, 6.0f}};
      for (auto& q : pr) { CHECK(std::fabs(oscFaderToDb(q[0]) - q[1]) < 0.05f); CHECK(std::fabs(dbToOscFader(q[1]) - q[0]) < 0.0015f); } }
    CHECK(oscFaderToDb(0.0f) == -120.0f && oscFaderToDb(-1.0f) == -120.0f && oscFaderToDb(2.0f) == oscFaderToDb(1.0f) && dbToOscFader(-65.0f) == 0.0f && dbToOscFader(-200.0f) == 0.0f && dbToOscFader(12.0f) == 1.0f);
    for (int i = 1; i <= 1023; ++i) { const float v = float(i) / 1023.0f; CHECK(std::fabs(dbToOscFader(oscFaderToDb(v)) - v) < 1e-4f); CHECK(oscFaderToDb(v) > oscFaderToDb(float(i - 1) / 1023.0f) || i == 1); }   // round trip, rising
    const float v0 = dbToOscFader(0.0f);   // 0 dB
    send(st, rt, cx, 0, "/1/volume2", v0); CHECK(rt.routed(1, 0) && std::fabs(rt.get(1, 0)) < 1e-3f);   // strip 2 of the inputs = channel 1 (stereo counts once)
    send(st, rt, cx, 0, "/1/volume3", v0); CHECK(std::fabs(rt.get(2, 0)) < 1e-3f);
    send(st, rt, cx, 0, "/1/volume2", 0.0f); CHECK(!rt.routed(1, 0));
    send(st, rt, cx, 0, "/1/pan1", 0.0f); CHECK(st.channels[0].pan == -1.0f);
    send(st, rt, cx, 0, "/1/mute/1/3", 1.0f); CHECK(st.channels[2].mute); send(st, rt, cx, 0, "/1/mute/1/3", 0.0f); CHECK(!st.channels[2].mute);
    send(st, rt, cx, 0, "/1/solo/1/1", 1.0f); CHECK(st.channels[0].solo); st.channels[0].solo = false;
    // rows and banks
    send(st, rt, cx, 0, "/1/busPlayback", 1.0f); CHECK(cx.row == 1); send(st, rt, cx, 0, "/1/mute/1/1", 1.0f); CHECK(st.channels[3].mute);
    send(st, rt, cx, 0, "/1/busOutput", 1.0f); send(st, rt, cx, 0, "/1/volume2", v0); CHECK(std::fabs(st.buses[1].volumeDb) < 1e-3f);
    send(st, rt, cx, 0, "/1/solo/1/2", 1.0f); CHECK(st.fn.cueBus == 1); send(st, rt, cx, 0, "/1/solo/1/2", 0.0f); CHECK(st.fn.cueBus == -1);
    send(st, rt, cx, 0, "/1/track+", 1.0f); CHECK(cx.bankStart == 1); send(st, rt, cx, 0, "/1/bank+", 1.0f); CHECK(cx.bankStart == 1);   // only 2 outputs: stays on the last
    send(st, rt, cx, 0, "/1/track-", 0.0f); CHECK(cx.bankStart == 1);   // release does nothing
    send(st, rt, cx, 0, "/2/cue", 1.0f); CHECK(st.fn.cueBus == 1);
    send(st, rt, cx, 0, "/1/busInput", 1.0f); CHECK(cx.row == 0 && cx.bankStart == 0);
    send(st, rt, cx, 0, "/2/phase", 1.0f); CHECK(st.channels[0].phaseL);
    // control room
    send(st, rt, cx, 0, "/1/mainDim", 1.0f); CHECK(st.buses[0].dim); send(st, rt, cx, 0, "/1/mainDim", 0.0f); CHECK(st.buses[0].dim);
    send(st, rt, cx, 0, "/1/mainMono", 1.0f); CHECK(st.buses[0].mono);
    send(st, rt, cx, 0, "/1/mastervolume", v0); CHECK(std::fabs(st.buses[0].volumeDb) < 1e-3f);
    MasterMemory mem; st.channels[2].mute = true; send(st, rt, cx, 0, "/1/globalMute", 1.0f, &mem); CHECK(!st.channels[2].mute); send(st, rt, cx, 0, "/3/globalMute", 1.0f, &mem); CHECK(st.channels[2].mute);
    // submix and bank start (single-channel numbering)
    CHECK(send(st, rt, cx, 0, "/setSubmix", 2.0f).submixBus == 1);
    send(st, rt, cx, 0, "/setBankStart", 2.0f); CHECK(cx.bankStart == 1);   // input channel 3 is the right of the stereo strip 2
    // page 3
    CHECK(send(st, rt, cx, 0, "/3/undo", 1.0f).undo && send(st, rt, cx, 0, "/3/redo", 1.0f).redo);
    send(st, rt, cx, 0, "/3/reverbEnable", 1.0f); CHECK(st.buses[size_t(fxReturnIndex(st))].reverbOn);
    // unknown and unhandled
    CHECK(send(st, rt, cx, 0, "/1/select/1/1", 1.0f).ignored && !send(st, rt, cx, 0, "/9/x", 1.0f).changed);
    std::printf("remote osc: passed\n");
    return 0;
}
