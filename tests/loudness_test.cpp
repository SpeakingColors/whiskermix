// Loudness (ITU-R BS.1770-4, EBU Tech 3341), true peak and correlation.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../src/engine/Loudness.h"
using namespace wm::engine;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)
static const double kPi = 3.14159265358979323846;

static void feed(LoudnessMeter& m, double sr, double seconds, double ampL, double ampR, double hz, double phaseR = 0.0) {
    const int n = int(sr * seconds); std::vector<float> L(512), R(512); int done = 0;
    static long long t = 0;
    while (done < n) {
        const int k = n - done < 512 ? n - done : 512;
        for (int i = 0; i < k; ++i, ++t) { const double ph = 2.0 * kPi * hz * double(t) / sr; L[size_t(i)] = float(ampL * std::sin(ph)); R[size_t(i)] = float(ampR * std::sin(ph + phaseR)); }
        m.process(L.data(), R.data(), k); done += k;
    }
}

int main() {
    // 1. At 48 kHz the filters built from the analog parameters equal the coefficients printed in BS.1770-4 (Table 1 and Table 2).
    {   KBiquad s, h; kWeighting(48000.0, s, h);
        CHECK(std::fabs(s.b0 - 1.53512485958697) < 1e-9 && std::fabs(s.b1 - -2.69169618940638) < 1e-9 && std::fabs(s.b2 - 1.19839281085285) < 1e-9);
        CHECK(std::fabs(s.a1 - -1.69065929318241) < 1e-9 && std::fabs(s.a2 - 0.73248077421585) < 1e-9);
        CHECK(std::fabs(h.a1 - -1.99004745483398) < 1e-9 && std::fabs(h.a2 - 0.99007225036621) < 1e-9); }
    // 2. EBU Tech 3341 test 1: stereo 1 kHz sine at -23 dBFS reads -23.0 LUFS (+-0.1) momentary, short term and integrated.
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        LoudnessMeter m; m.prepare(sr); const double a = std::pow(10.0, -23.0 / 20.0);
        feed(m, sr, 20.0, a, a, 1000.0);
        CHECK(std::fabs(m.momentary.load() - -23.0f) < 0.1f && std::fabs(m.shortTerm.load() - -23.0f) < 0.1f && std::fabs(m.integrated.load() - -23.0f) < 0.1f);
        CHECK(std::fabs(m.correlation.load() - 1.0f) < 1e-3f);
        CHECK(std::fabs(m.truePeakMaxDb.load() - -23.0f) < 0.1f);
    }
    // 3. EBU Tech 3341 test 3: -36 dBFS 10 s, -23 dBFS 60 s, -36 dBFS 10 s: integrated -23.0 (the relative gate drops the quiet parts).
    {   LoudnessMeter m; m.prepare(48000.0);
        feed(m, 48000.0, 10.0, std::pow(10.0, -36 / 20.0), std::pow(10.0, -36 / 20.0), 1000.0);
        feed(m, 48000.0, 60.0, std::pow(10.0, -23 / 20.0), std::pow(10.0, -23 / 20.0), 1000.0);
        feed(m, 48000.0, 10.0, std::pow(10.0, -36 / 20.0), std::pow(10.0, -36 / 20.0), 1000.0);
        CHECK(std::fabs(m.integrated.load() - -23.0f) < 0.1f); }
    // 4. Absolute gate: silence after a tone does not lower the integrated loudness.
    {   LoudnessMeter m; m.prepare(48000.0); const double a = std::pow(10.0, -20.0 / 20.0);
        feed(m, 48000.0, 5.0, a, a, 1000.0); const float i1 = m.integrated.load(); feed(m, 48000.0, 20.0, 0.0, 0.0, 1000.0);
        CHECK(std::fabs(m.integrated.load() - i1) < 0.2f && m.momentary.load() < -100.0f); }   // the windows that straddle the end of the tone count, as in the standard
    // 5. Correlation: out of phase -1, quadrature about 0.
    {   LoudnessMeter m; m.prepare(48000.0); feed(m, 48000.0, 1.0, 0.5, 0.5, 440.0, kPi); CHECK(std::fabs(m.correlation.load() + 1.0f) < 1e-3f);
        feed(m, 48000.0, 1.0, 0.5, 0.5, 440.0, kPi / 2); CHECK(std::fabs(m.correlation.load()) < 0.02f); }
    // 6. True peak sees the inter-sample peak: a sine at fs/4 sampled at +-45 degrees has samples at 0.707 of its true peak (-3 dB).
    {   LoudnessMeter m; m.prepare(48000.0); const int n = 48000; std::vector<float> x(static_cast<size_t>(n), 0.0f);
        for (int i = 0; i < n; ++i) x[size_t(i)] = float(0.5 * std::sin(kPi / 2 * i + kPi / 4));
        m.process(x.data(), x.data(), n);
        float sp = 0; for (float v : x) sp = std::fmax(sp, std::fabs(v));
        const float spDb = 20.0f * std::log10(sp), tp = m.truePeakMaxDb.load();
        CHECK(tp > spDb + 2.5f && std::fabs(tp - 20.0f * std::log10(0.5f)) < 0.3f); }
    // 7. Reset request clears everything.
    {   LoudnessMeter m; m.prepare(48000.0); feed(m, 48000.0, 1.0, 0.5, 0.5, 1000.0); m.resetRequest = true; float z = 0; m.process(&z, &z, 1);
        CHECK(m.integrated.load() == -120.0f && m.truePeakMaxDb.load() == -120.0f); }
    std::printf("loudness: passed\n");
    return 0;
}
