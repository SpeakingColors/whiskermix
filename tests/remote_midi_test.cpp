// MIDI remote control (Digiface USB User's Guide 22.5): notes and CCs on the documented channels.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../src/mixer/RemoteMidi.h"
using namespace wm::mixer;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

static RemoteResult send(State& st, RoutingMatrix& rt, int sub, uint8_t a, uint8_t b, uint8_t c) { uint8_t m[3] = {a, b, c}; return handleRemoteMidi(st, rt, sub, m, 3); }

int main() {
    // documented points of the curve
    CHECK(remoteCcToDb(0) == -120.0f && remoteCcToDb(0x68) == 0.0f && remoteCcToDb(0x7F) == 6.0f && remoteCcToDb(1) == -60.0f);
    // layout: inputs: mono, stereo, mono; playback: stereo; outputs: Main (stereo, monitor), Phones (stereo)
    Mixer mx(5, 2); RoutingMatrix rt(5, 2); auto& st = mx.state();
    st.channels[1].stereoLinked = true; st.channels[3].playback = true; st.channels[3].stereoLinked = true; st.channels[4].playback = true;
    st.buses[0].controlRoom = true; st.buses[0].crRole = 1; st.buses[1].controlRoom = true; st.buses[1].crRole = 3;
    // fader numbers: input 1 = ch 0, inputs 2/3 = ch 1, input 4 = ch 2; playback 1/2 = ch 3, 3 = ch 4; output 1/2 = bus 0, 3/4 = bus 1
    CHECK(remoteStrip(st, 0, 0) == 0 && remoteStrip(st, 0, 1) == 1 && remoteStrip(st, 0, 2) == 1 && remoteStrip(st, 0, 3) == 2 && remoteStrip(st, 0, 4) == -1);
    CHECK(remoteStrip(st, 1, 1) == 3 && remoteStrip(st, 1, 2) == 4 && remoteStrip(st, 2, 2) == 1);
    // manual examples: "Set input 1 to 0 dB: B0 66 68" -> send to the current submix (Main) at 0 dB
    CHECK(send(st, rt, 0, 0xB0, 0x66, 0x68).changed && rt.routed(0, 0) && rt.get(0, 0) == 0.0f);
    // "Set playback 1 to maximum: B4 66 7F"
    send(st, rt, 0, 0xB4, 0x66, 0x7F); CHECK(rt.get(3, 0) == 6.0f);
    // "Set Output 3 to 0 dB: B8 68 68" (output 3 = Phones 3/4)
    st.buses[1].volumeDb = -30.0f; send(st, rt, 0, 0xB8, 0x68, 0x68); CHECK(st.buses[1].volumeDb == 0.0f);
    // value 0 removes the route, value 1 keeps it at the bottom
    send(st, rt, 0, 0xB0, 0x66, 1); CHECK(rt.routed(0, 0)); send(st, rt, 0, 0xB0, 0x66, 0); CHECK(!rt.routed(0, 0));
    // Trim on a channel: its channel fader moves
    st.channels[2].trim = true; send(st, rt, 0, 0xB0, 0x69, 0x68); CHECK(st.channels[2].gainDb == 0.0f && !rt.routed(2, 0)); st.channels[2].trim = false;
    // CC 7 channel 1: Main volume
    send(st, rt, 0, 0xB0, 7, 0x68); CHECK(st.buses[0].volumeDb == 0.0f); send(st, rt, 0, 0xB1, 7, 0); CHECK(st.buses[0].volumeDb == 0.0f);   // other channels: no
    // notes, channel 1: Dim 93, Mono 42, Talkback 94, Recall 95, Trim Gains 45, Master Mute 44, Master Solo 43, Snapshots 54-61
    send(st, rt, 0, 0x90, 93, 127); CHECK(st.buses[0].dim); send(st, rt, 0, 0x90, 93, 0); CHECK(st.buses[0].dim);   // release does nothing
    send(st, rt, 0, 0x80, 93, 64); CHECK(st.buses[0].dim);                                                          // note off does nothing
    send(st, rt, 0, 0x90, 42, 127); CHECK(st.buses[0].mono);
    send(st, rt, 0, 0x90, 94, 127); CHECK(st.fn.talkback);
    st.fn.recallDb = -12.0f; send(st, rt, 0, 0x90, 95, 127); CHECK(st.buses[0].volumeDb == -12.0f && !st.buses[0].dim);
    send(st, rt, 0, 0x90, 45, 127); CHECK(st.channels[0].trim && st.channels[4].trim); send(st, rt, 0, 0x90, 45, 127); CHECK(!st.channels[0].trim);
    st.channels[1].mute = true; st.channels[2].solo = true; send(st, rt, 0, 0x90, 44, 127); send(st, rt, 0, 0x90, 43, 127); CHECK(!st.channels[1].mute && !st.channels[2].solo);
    CHECK(send(st, rt, 0, 0x90, 54, 127).snapshot == 0 && send(st, rt, 0, 0x90, 61, 127).snapshot == 7);
{ State q; q.buses.resize(2); q.buses[0].controlRoom = q.buses[1].controlRoom = true; q.buses[0].crRole = 1; q.buses[1].crRole = 3; RoutingMatrix qr(0, 2); CHECK(send(q, qr, 0, 0x90, 63, 127).changed && q.fn.cueBus == 1 && send(q, qr, 0, 0x90, 63, 127).changed && q.fn.cueBus == -1 && !send(q, qr, 0, 0x90, 66, 127).changed); }   // cue: on, off, an output that is not there
    CHECK(!send(st, rt, 0, 0x91, 93, 127).changed);                         // notes on channel 2: nothing
    // channel 13: BC 66 = Trim Gains, BC 68/69 = select submix output 1/2, BC 6A = output 3/4 (and Trim Gains goes off)
    send(st, rt, 0, 0xBC, 0x66, 0); CHECK(st.channels[0].trim);
    auto r = send(st, rt, 0, 0xBC, 0x6A, 0); CHECK(r.submixBus == 1 && r.trimOff && !st.channels[0].trim);
    CHECK(send(st, rt, 0, 0xBC, 0x69, 0).submixBus == 0 && send(st, rt, 0, 0xBC, 0x75, 0).submixBus == -1);
    // short or odd messages are ignored safely
    { uint8_t two[2] = {0xB0, 0x66}; CHECK(!handleRemoteMidi(st, rt, 0, two, 2).changed); }
    st.channels[0].gainDb = -10.0f; CHECK(send(st, rt, 7, 0xB0, 0x66, 0x68).changed && st.channels[0].gainDb == 0.0f);   // a stale submix index: the channel fader moves
    std::printf("remote midi: passed\n");
    return 0;
}
