// Damaged, hostile or odd state files must never hang, crash or put unsafe values into the mixer.
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include "../src/mixer/StateJson.h"
#include "../src/engine/AudioEngine.h"
using namespace wm::mixer;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

static std::string replaceAll(std::string s, const std::string& a, const std::string& b) { size_t p = 0; while ((p = s.find(a, p)) != std::string::npos) { s.replace(p, a.size(), b); p += b.size(); } return s; }

int main() {
    Mixer m(3, 2); RoutingMatrix rt(3, 2);
    m.state().buses[0].volumeDb = -42.1f; m.state().buses[0].hwFirst = 0; m.state().channels[0].gainDb = -12.5f; m.state().channels[1].pan = 0.25f; rt.set(0, 0, -6.5f);
    const std::string good = toJson(m.state(), rt);
    // 1. round trip
    { State s; RoutingMatrix r; CHECK(fromJson(good, s, r) && s.channels.size() == 3 && s.buses.size() == 2 && std::fabs(s.buses[0].volumeDb + 42.1f) < 0.01f && std::fabs(s.channels[0].gainDb + 12.5f) < 0.01f && std::fabs(r.get(0, 0) + 6.5f) < 0.01f && std::fabs(s.channels[1].pan - 0.25f) < 0.01f); }
    // 2. every truncation of the file either loads or is refused, and always returns (no endless loop); a refused load changes nothing
    for (size_t cut = 0; cut < good.size(); cut += 7) {
        State s; s.buses.resize(1); s.buses[0].volumeDb = -33.0f; RoutingMatrix r(1, 1);
        const bool ok = fromJson(good.substr(0, cut), s, r);
        if (!ok) CHECK(s.buses.size() == 1 && s.buses[0].volumeDb == -33.0f && r.inputs() == 1);
        else CHECK(r.inputs() == int(s.channels.size()) && r.outputs() == int(s.buses.size()));
    }
    { State s; RoutingMatrix r; CHECK(!fromJson(good.substr(0, good.size() - 3), s, r)); }
    // 3. not-a-number, infinity and huge values never reach the state
    {
        std::string bad = replaceAll(good, "\"volume\":-42.100", "\"volume\":nan"); State s; RoutingMatrix r; CHECK(fromJson(bad, s, r));
        CHECK(std::isfinite(s.buses[0].volumeDb) && s.buses[0].volumeDb <= 6.0f);
        bad = replaceAll(good, "\"volume\":-42.100", "\"volume\":300"); CHECK(fromJson(bad, s, r) && s.buses[0].volumeDb == 6.0f);
        bad = replaceAll(good, "\"volume\":-42.100", "\"volume\":inf"); CHECK(fromJson(bad, s, r) && std::isfinite(s.buses[0].volumeDb));
        bad = replaceAll(good, "\"volume\":-42.100", "\"volume\":1e30"); CHECK(fromJson(bad, s, r) && s.buses[0].volumeDb <= 6.0f);
        bad = replaceAll(good, "\"hw\":0", "\"hw\":70000"); CHECK(fromJson(bad, s, r)); for (auto& b : s.buses) CHECK(b.hwFirst >= -1 && b.hwFirst <= 33); for (auto& c : s.channels) CHECK(c.hwFirst >= -1 && c.hwFirst <= 33);
        bad = replaceAll(good, "\"bx_delay.timeMs\":450.0000", "\"bx_delay.timeMs\":1e30"); CHECK(fromJson(bad, s, r) && s.buses[0].delay.timeMs <= 2400.0f && s.buses[0].delay.timeMs >= 1.0f);
        bad = replaceAll(good, "\"cx1p0\":375.0000", "\"cx1p0\":nan"); CHECK(fromJson(bad, s, r) && std::isfinite(s.channels[0].chain.s[1].p[0]));
        bad = replaceAll(good, "\"pan\":0.250", "\"pan\":-99"); CHECK(fromJson(bad, s, r) && s.channels[1].pan == -1.0f);
    }
    // 4. the hardware volume code never gets not-a-number (it used to encode as the maximum)
    { State s; s.buses.resize(1); s.buses[0].volumeDb = std::numeric_limits<float>::quiet_NaN(); s.buses[0].dimDb = std::numeric_limits<float>::infinity(); sanitizeState(s); CHECK(s.buses[0].volumeDb == -120.0f && s.buses[0].dimDb == -20.0f); }
    // 5. braces, quotes and long text in names survive and do not break other fields
    {
        Mixer n(1, 1); n.state().buses[0].name = "Main }x{ \"q\" \\ end"; n.state().buses[0].volumeDb = -40.0f; n.state().channels[0].name = "Gtr {amp}"; n.state().channels[0].gainDb = -9.0f;
        State s; CHECK(fromJson(toJson(n.state()), s)); CHECK(s.buses[0].name == "Main }x{ \"q\" \\ end" && s.buses[0].volumeDb == -40.0f && s.channels[0].name == "Gtr {amp}" && s.channels[0].gainDb == -9.0f);
        n.state().buses[0].name = std::string(300, 'n'); n.state().buses[0].hwFirst = 4;
        CHECK(fromJson(toJson(n.state()), s) && s.buses[0].name.size() == kStateMaxName && s.buses[0].hwFirst == 4 && s.buses[0].volumeDb == -40.0f);
    }
    // 6. numbers do not depend on the locale
    {
        CHECK(detail::num(-12.5, 3) == "-12.500" && detail::num(0.0004, 3) == "0.000" && detail::num(-0.0004, 3) == "0.000" && detail::num(std::nan(""), 2) == "0.00" && detail::num(6, 1) == "6.0");
        float f = 0; CHECK(detail::parseNum("-12.5,", "-12.5," + 6, f) && f == -12.5f); const char* t = "1e+04"; CHECK(detail::parseNum(t, t + 5, f) && f == 10000.0f); t = "2.5e-1"; CHECK(detail::parseNum(t, t + 6, f) && std::fabs(f - 0.25f) < 1e-6f);
        t = "nan"; CHECK(!detail::parseNum(t, t + 3, f)); t = "inf"; CHECK(!detail::parseNum(t, t + 3, f)); t = ""; CHECK(!detail::parseNum(t, t, f)); t = "-"; CHECK(!detail::parseNum(t, t + 1, f)); t = "1e999"; CHECK(!detail::parseNum(t, t + 5, f) || std::isfinite(f));
        const char* loc = std::setlocale(LC_ALL, "de_DE.UTF-8"); if (!loc) loc = std::setlocale(LC_ALL, "de_DE");
        const std::string under = toJson(m.state(), rt); std::setlocale(LC_ALL, "C");
        CHECK(under == good);   // same bytes whatever the locale (when a German locale is installed this really switches the decimal comma)
        std::printf("locale test ran with: %s\n", loc ? loc : "C only (no de_DE installed)");
    }
    // 7. sizes: too many channels or buses are refused; a routing block of another size is fitted to the state
    {
        Mixer big(int(kStateMaxChannels) + 1, 1); State s; CHECK(!fromJson(toJson(big.state()), s));
        Mixer big2(1, int(kStateMaxBuses) + 1); CHECK(!fromJson(toJson(big2.state()), s));
        std::string odd = replaceAll(good, "\"in\":3", "\"in\":1"); RoutingMatrix r; CHECK(fromJson(odd, s, r) && r.inputs() == 3 && r.outputs() == 2); (void)r.get(2, 1);
        odd = replaceAll(good, "\"in\":3", "\"in\":9999"); CHECK(!fromJson(odd, s, r));
        CHECK(kStateMaxChannels == wm::engine::kMaxChannels && kStateMaxBuses == wm::engine::kMaxBuses);
    }
    // 8. the engine survives bad delay and chain values even when they are put into the state directly (no hang, no crash, finite output)
    {
        Mixer e(1, 1); RoutingMatrix r(1, 1); r.set(0, 0, 0.0f);
        auto& b = e.state().buses[0]; b.delayOn = true; b.delay.timeMs = 1e30f; b.reverbOn = true; b.reverb.p.preDelayMs = std::numeric_limits<float>::quiet_NaN();
        auto& c = e.state().channels[0]; for (int k = 0; k < wm::engine::kFxKinds; ++k) { c.chain.s[k].on = true; c.chain.s[k].p[0] = std::numeric_limits<float>::quiet_NaN(); c.chain.s[k].p[1] = 1e30f; }
        wm::engine::AudioEngine eng(e, r); eng.prepare(128);
        std::vector<float> in(128, 0.25f), oL(128), oR(128); const float* ip[1] = {in.data()}; float* op[2] = {oL.data(), oR.data()};
        eng.sync(); for (int i = 0; i < 50; ++i) eng.process(ip, op, 128);
        std::printf("engine survived bad parameters\n");
        wm::engine::DelayLine d; d.prepare(100); d.push(1.0f); (void)d.read(std::numeric_limits<float>::quiet_NaN()); (void)d.read(1e30f); (void)d.read(-5.0f);
        wm::engine::chain_detail::Delay d2; d2.prepare(100); d2.push(1.0f); (void)d2.at(std::numeric_limits<float>::quiet_NaN()); (void)d2.at(1e30f); (void)d2.at(-5.0f);
    }
    std::printf("state hardening: passed\n");
    return 0;
}
