#include <cassert>
#include <cstdio>
#include "../src/pipewire/LinkPlan.h"
#include "../src/mixer/Layout.h"
using namespace wm::pw;
int main() {
    auto seq = [](unsigned from, int n) { std::vector<unsigned> v; for (int i = 0; i < n; ++i) v.push_back(from + unsigned(i)); return v; };
    std::vector<StripIn> st; std::vector<BusOut> bu; const auto b = wm::mixer::buildFromLayout(wm::mixer::defaultLayout());
    for (auto& c : b.mixer.state().channels) st.push_back({c.hwFirst, c.stereoLinked, c.playback, c.playback && c.hwFirst < 0 ? 1 : 0});
    int soft = 0; for (auto& o : b.mixer.state().buses) bu.push_back({o.hwFirst, o.stereo, o.hwFirst < 0 ? ++soft : 0});
    Ports p; p.stripIn = seq(100, int(st.size()) * 2); p.busOut = seq(200, int(bu.size()) * 2); p.direct = seq(300, 4); p.devIn = seq(400, 34); p.devOut = seq(500, 32);
    p.computer = {600, 601}; p.computer2 = {602, 603}; p.chat = {604, 605}; p.stream = {606, 607}; p.mic = {608, 609};
    auto l = planLinks(st, bu, p, true, true, false);
    int pb0 = -1, ph = -1; for (int i = 0; i < int(st.size()); ++i) if (st[size_t(i)].playback && st[size_t(i)].hw == 0) pb0 = i;
    for (int i = 0; i < int(bu.size()); ++i) if (bu[size_t(i)].hw == 32) ph = i;
    assert(l.count({600, 100u + unsigned(pb0) * 2}) && l.count({601, 101u + unsigned(pb0) * 2}));       // computer sound into the first playback strip
    assert(l.count({200, 400}) && l.count({201, 401}));                                                 // Main on ADAT 1/2
    assert(l.count({200u + unsigned(ph) * 2, 432}) && l.count({201u + unsigned(ph) * 2, 433}));         // phones on the last pair
    assert(l.count({500, 100}) && l.count({501, 101}));                                                 // ADAT in 1/2
    for (auto& x : l) assert(x.first < 300 || x.first >= 400);                                          // nothing passes the faders
    int intoDev = 0; for (auto& x : l) intoDev += x.second >= 400 && x.second < 434; assert(intoDev == 18);
    auto h = planLinks(st, bu, p, true, true, true); int d = 0;                                         // the Digiface mixes: only the four direct ports reach it
    for (auto& x : h) if (x.second >= 400 && x.second < 434) { ++d; assert(x.first >= 300 && x.first < 304); } assert(d == 4);
    for (auto& x : planLinks(st, bu, p, true, false, false)) assert(x.first < 500 || x.first >= 532);   // inputs stay closed
    p.devIn = seq(400, 2); int n = 0; for (auto& x : planLinks(st, bu, p, false, false, false)) n += x.second >= 400 && x.second < 402; assert(n == 2);   // a plain stereo device gets Main only
    assert(deviceChannel(32, 18, true) == 16 && deviceChannel(33, 10, true) == 9 && deviceChannel(16, 18, true) == -1 && deviceChannel(32, 2, false) == -1);
    st[size_t(pb0)].stereo = false; st.insert(st.begin() + pb0 + 1, {1, false, true, 0}); p.stripIn = seq(100, int(st.size()) * 2);                     // split into two mono strips
    l = planLinks(st, bu, p, false, false, false); assert(l.count({600, 100u + unsigned(pb0) * 2}) && l.count({601, 102u + unsigned(pb0) * 2}));
    assert(nameInJson("{ \"name\": \"abc\" }") == "abc" && nameInJson("x").empty());
    std::puts("link plan: passed"); return 0;
}
