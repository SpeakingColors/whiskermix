// Any output can be a speaker (A, B, C, D ...), change its letter, stop being one, or be a single mono speaker.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../src/engine/AudioEngine.h"
#include "../src/mixer/Speakers.h"
#include "../src/mixer/StateJson.h"
#include "../src/pipewire/LinkPlan.h"
using namespace wm; using namespace wm::mixer;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

// 0 Main (1/2), 1 Main B (3/4), 2 ADAT 5/6, 3 ADAT 7, 4 ADAT 8, 5 STREAM, 6 CHAT MIC, 7 HDMI with 8 and 9 = centre / sub and surround
struct Rig {
    Mixer m{2, 10}; RoutingMatrix r{2, 10}; State& st = m.state();
    Rig() {
        const char* n[10] = {"Main", "Main B", "ADAT 5/6", "ADAT 7", "ADAT 8", "STREAM", "CHAT MIC", "HDMI", "C centre / sub", "C surround"}; const int hw[10] = {0, 2, 4, 6, 7, -1, -1, -1, -1, -1};
        for (int i = 0; i < 10; ++i) { auto& b = st.buses[size_t(i)]; b.name = n[i]; b.hwFirst = hw[i]; b.stereo = i != 3 && i != 4; b.volumeDb = 0; }
        st.buses[8].followOf = st.buses[9].followOf = 7;
        for (auto p : {std::pair<int, int>{0, 1}, {1, 2}, {7, 8}}) { st.buses[size_t(p.first)].controlRoom = true; st.buses[size_t(p.first)].crRole = p.second; st.buses[size_t(p.first)].volumeDb = -20; }
        r.set(0, 0, 0.0f); r.set(1, 0, -6.0f); r.set(1, 2, -3.0f);
    }
    std::vector<int> v() { return monitorBuses(st); }
    float lvl(int bus, int side = 0) {
        static std::vector<std::vector<float>> in, out; in.assign(2, std::vector<float>(256, 0.0f)); in[0].assign(256, 0.5f); out.assign(20, std::vector<float>(256));
        engine::AudioEngine e(m, r); e.prepare(256); e.sync(); std::vector<const float*> ip; for (auto& x : in) ip.push_back(x.data()); std::vector<float*> op; for (auto& x : out) op.push_back(x.data());
        for (int i = 0; i < 80; ++i) e.process(ip.data(), op.data(), 256);
        return std::fabs(out[size_t(bus * 2 + side)][255]);
    }
};
using V = std::vector<int>;

int main() {
    {   // D: any free output, quiet, silent until you switch to it, plays the Main mix
        Rig g; CHECK((g.v() == V{0, 1, 7})); CHECK(setSpeaker(g.st, g.r, 2, 3)); CHECK((g.v() == V{0, 1, 7, 2})); CHECK(g.st.buses[2].volumeDb == -20.0f); CHECK(g.lvl(0) > 0 && g.lvl(2) == 0);
        CHECK(selectMonitor(g.st, 3)); CHECK(g.lvl(2) > 0.01f && g.lvl(0) == 0); CHECK(mixSource(g.st, 2) == 0);
        CHECK(!setSpeaker(g.st, g.r, 2, 3)); CHECK(setSpeaker(g.st, g.r, 2, -1)); CHECK((g.v() == V{0, 1, 7})); CHECK(g.lvl(2) == 0); CHECK(!g.r.routed(0, 2));   // gone: silent, not at full level
    }
    {   // down to one speaker; the last one stays
        Rig g; CHECK(setSpeaker(g.st, g.r, 1, -1)); CHECK((g.v() == V{0, 7})); CHECK(speakerRank(g.st, 7) == 1); CHECK(g.st.buses[7].crRole == 2);   // C became B
        CHECK(setSpeaker(g.st, g.r, 7, -1)); CHECK((g.v() == V{0})); CHECK(!setSpeaker(g.st, g.r, 0, -1)); CHECK(g.lvl(0) > 0);
        CHECK(setSpeaker(g.st, g.r, 7, 1)); CHECK((g.v() == V{0, 7})); CHECK(screenBus(g.st) == 7);   // and back
    }
    {   // removing A: B becomes A and takes the Main mix
        Rig g; const float was = g.lvl(0); CHECK(setSpeaker(g.st, g.r, 0, -1)); CHECK((g.v() == V{1, 7})); CHECK(g.r.routed(0, 1) && g.r.get(1, 1) == -6.0f); CHECK(!g.r.routed(0, 0)); CHECK(std::fabs(g.lvl(1) - was) < 1e-4f && g.lvl(0) == 0); CHECK(monitorSelected(g.st) == 0);
    }
    {   // A letter that is taken: swap between speakers, replace from outside; the speaker that plays keeps playing
        Rig g; selectMonitor(g.st, 2); CHECK(setSpeaker(g.st, g.r, 7, 0)); CHECK((g.v() == V{7, 1, 0})); CHECK(monitorSelected(g.st) == 0); CHECK(g.r.routed(0, 7) && !g.r.routed(0, 0)); CHECK(g.lvl(7) > 0 && g.lvl(0) == 0);
        CHECK(selectMonitor(g.st, 2)); CHECK(g.lvl(0) > 0);   // the old A still plays the Main mix, as C
        Rig h; CHECK(setSpeaker(h.st, h.r, 2, 0)); CHECK((h.v() == V{2, 1, 7})); CHECK(h.r.get(0, 2) == 0.0f && h.r.get(1, 2) == -6.0f); CHECK(h.lvl(2) > 0 && h.lvl(0) == 0); CHECK(!h.st.buses[0].controlRoom);
    }
    {   // own mixes are kept when A and another speaker swap
        Rig g; g.st.buses[1].ownMix = true; g.r.set(1, 1, -9.0f); CHECK(setSpeaker(g.st, g.r, 1, 0)); CHECK(!g.st.buses[1].ownMix && g.st.buses[0].ownMix); CHECK(g.r.get(1, 0) == -9.0f && !g.r.routed(0, 0) && g.r.get(1, 1) == -6.0f);
    }
    {   // what cannot be a speaker, and eight at most
        Rig g; CHECK(!setSpeaker(g.st, g.r, 5, 3) && !setSpeaker(g.st, g.r, 6, 1) && !setSpeaker(g.st, g.r, 8, 3)); CHECK(!canBeSpeaker(g.st, 5) && canBeSpeaker(g.st, 7) && canBeSpeaker(g.st, 3)); CHECK(screenBus(g.st) == 7);
        Mixer m(1, 10); RoutingMatrix r(1, 10); for (int i = 0; i < 10; ++i) { m.state().buses[size_t(i)].hwFirst = i * 2; m.state().buses[size_t(i)].name = "x"; } for (int i = 0; i < 10; ++i) CHECK(setSpeaker(m.state(), r, i, i) == (i < 8)); CHECK(monitorBuses(m.state()).size() == 8);
    }
    {   // a mono speaker: both sides of the mix from one socket
        Rig g; CHECK(setSockets(g.st, 0, Sockets::MonoRight)); CHECK(g.st.buses[0].hwFirst == 1 && !g.st.buses[0].stereo && g.st.buses[0].name == "Main"); CHECK(g.lvl(0) > 0 && g.lvl(0) == g.lvl(0, 1));
        CHECK(setSockets(g.st, 0, Sockets::MonoLeft) && g.st.buses[0].hwFirst == 0); CHECK(setSockets(g.st, 0, Sockets::Stereo) && g.st.buses[0].stereo); CHECK(!setSockets(g.st, 0, Sockets::Stereo));
        CHECK(!canUseSockets(g.st, 3, Sockets::Stereo) && !canUseSockets(g.st, 3, Sockets::MonoRight) && !canUseSockets(g.st, 7, Sockets::MonoLeft)); CHECK(setSockets(g.st, 2, Sockets::MonoLeft) && g.st.buses[2].name == "ADAT 5");
        CHECK(setSpeaker(g.st, g.r, 3, 3) && selectMonitor(g.st, 3) && g.lvl(3) > 0);
    }
    {   // saved and loaded: the letters, the sockets, the meter choice; old files get the stereo meter
        Rig g; setSpeaker(g.st, g.r, 2, 1); setSockets(g.st, 2, Sockets::MonoRight); g.st.buses[7].meterView = 2; const auto j = toJson(g.st, g.r); CHECK(j.find("\"mtv\":2") != std::string::npos);
        Rig h; CHECK(fromJson(j, h.st, h.r)); CHECK((h.v() == V{0, 2, 7})); CHECK(h.st.buses[2].hwFirst == 5 && !h.st.buses[2].stereo && h.st.buses[7].meterView == 2 && h.st.buses[0].meterView == 0);
    }
    std::printf("speakers: all tests passed\n"); return 0;
}
