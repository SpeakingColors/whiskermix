// OSC feedback: values and scales after RME's OSC table (page 1), dB text, change cache, bundle encoding (read back with WhiskerMix's own parser).
#include <cassert>
#include <cmath>
#include <cstdio>
#include "../src/mixer/OscFeedback.h"
using namespace wm::mixer;
static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++fails; } } while (0)
static const OscOut* find(const std::vector<OscOut>& v, const std::string& a) { for (auto& m : v) if (m.address == a) return &m; return nullptr; }
int main() {
    CHECK(oscDbText(-12.1f) == "-12.1 dB" && oscDbText(-38.24f) == "-38.2 dB" && oscDbText(-120.0f) == "-oo" && oscDbText(0.0f) == "0.0 dB" && oscDbText(-0.04f) == "0.0 dB" && oscDbText(3.0f) == "+3.0 dB");
    Mixer mx(4, 3); RoutingMatrix rt(4, 3); auto& st = mx.state(); OscContext cx;
    st.channels[0].name = "Kick"; st.channels[1].stereoLinked = true; st.channels[3].playback = true; st.channels[2].mute = true; st.channels[2].pan = -1.0f;
    st.buses[0].name = "Main"; st.buses[0].controlRoom = true; st.buses[0].crRole = 1; st.buses[0].volumeDb = -12.1f; st.buses[0].dim = true;
    st.buses[1].name = "Phones";
    rt.set(0, 1, -6.0f);
    auto v = oscFeedback(st, rt, cx, 1);   // submix = Phones
    CHECK(v.size() == 8 * 6 + 1 + 5 + 6);   // 8 strips x 6, labelSubmix, 5 monitor values, 6 switches
    CHECK(find(v, "/1/trackname1")->s == "Kick" && find(v, "/1/volume1Val")->s == "-6.0 dB" && std::fabs(find(v, "/1/volume1")->f - dbToOscFader(-6.0f)) < 1e-6f);
    CHECK(find(v, "/1/volume2Val")->s == "-oo" && find(v, "/1/volume2")->f == 0.0f);   // channel 1 (stereo, counts once) is not routed to Phones
    CHECK(find(v, "/1/mute/1/3")->f == 1.0f && find(v, "/1/pan3")->f == 0.0f && find(v, "/1/pan1")->f == 0.5f);
    CHECK(find(v, "/1/trackname4")->s.empty() && find(v, "/1/volume4Val")->s.empty());   // only 3 input strips (2 mono + 1 stereo)
    CHECK(find(v, "/1/labelSubmix")->s == "Phones" && find(v, "/1/mastervolumeVal")->s == "-12.1 dB" && find(v, "/1/mainDim")->f == 1.0f && find(v, "/1/globalMute")->f == 1.0f && find(v, "/1/globalSolo")->f == 0.0f);
    // trim (no submix): the channel fader
    st.channels[0].gainDb = 3.0f; v = oscFeedback(st, rt, cx, -1); CHECK(find(v, "/1/volume1Val")->s == "+3.0 dB" && find(v, "/1/labelSubmix")->s.empty());
    // outputs row: volumes, cue as solo
    cx.row = 2; st.fn.cueBus = 1; v = oscFeedback(st, rt, cx, 1);
    CHECK(find(v, "/1/trackname1")->s == "Main" && find(v, "/1/volume1Val")->s == "-12.1 dB" && find(v, "/1/solo/1/2")->f == 1.0f && find(v, "/1/trackname4")->s.empty());
    // the cache sends only changes; clear() sends everything again
    OscFeedbackCache cache; CHECK(cache.changed(v).size() == v.size() && cache.changed(v).empty());
    st.buses[0].volumeDb = -10.0f; auto c = cache.changed(oscFeedback(st, rt, cx, 1));
    CHECK(c.size() == 4 && find(c, "/1/volume1") && find(c, "/1/volume1Val") && find(c, "/1/mastervolume") && find(c, "/1/mastervolumeVal"));
    cache.clear(); CHECK(cache.changed(oscFeedback(st, rt, cx, 1)).size() == v.size());
    // encoding: bundles under the size limit, read back to the same messages
    const auto bundles = encodeOscBundles(v, 600);
    CHECK(bundles.size() > 1);
    std::vector<OscMessage> back;
    for (auto& b : bundles) { CHECK(b.size() <= 600 && b.size() % 4 == 0 && std::memcmp(b.data(), "#bundle", 8) == 0); auto m = parseOscPacket(b.data(), b.size()); back.insert(back.end(), m.begin(), m.end()); }
    CHECK(back.size() == v.size());
    bool same = back.size() == v.size();
    for (size_t i = 0; same && i < v.size(); ++i) same = back[i].address == v[i].address && (v[i].isString ? back[i].strings.size() == 1 && back[i].strings[0] == v[i].s : back[i].args.size() == 1 && back[i].args[0] == v[i].f);
    CHECK(same);
    CHECK(encodeOscBundles({}).empty());
    { OscOut big; big.address = "/1/trackname1"; big.isString = true; big.s = std::string(2000, 'x'); CHECK(encodeOscBundles({big}).size() == 1); }   // one message bigger than the limit still goes out
    if (fails) return 1;
    std::printf("osc feedback: passed\n");
    return 0;
}
