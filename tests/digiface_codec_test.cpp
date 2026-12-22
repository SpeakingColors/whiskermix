#include <cassert>
#include <cmath>
#include <cstdio>
#include "../src/backends/digiface/DigifaceTransport.h"
using namespace wm::digiface;

static void near(float a, float b, float tol, const char* what) {
    if (std::abs(a - b) > tol) { std::printf("FAIL %s: %f vs %f\n", what, a, b); std::exit(1); }
}

#undef NDEBUG
#include <cassert>
int main() {
    // Reference points: value written by the vendor mixer for a given fader position.
    near(decodeGain(0x9000), 0.0f, 0.01f, "unity");
    near(decodeGain(0xA000), 6.02f, 0.02f, "top");
    near(decodeGain(0x8B53), -3.0f, 0.02f, "-3 dB");
    near(decodeGain(0x27FB), -10.1f, 0.05f, "-10.1 dB");
    near(decodeGain(0x8800), -6.02f, 0.02f, "mono sum");
    assert(encodeGain(0.0f) == 0x9000);
    assert(encodeGain(-3.0f) == 0x8B53);        // exact vendor value from the "fader -3 (typed)" capture
    assert(encodeGain(6.03f) == 0xA000);
    assert(encodeGain(6.0f) <= 0xA000);
    assert(encodeGain(-200.0f) == 0);
    near(decodeGain(encodeGain(-3.0f)), -3.0f, 0.02f, "roundtrip -3");
    near(decodeGain(encodeGain(-10.1f)), -10.1f, 0.02f, "roundtrip -10.1");
    near(decodeGain(encodeGain(-40.0f)), -40.0f, 0.02f, "roundtrip -40");
    // Dim is the current level minus 20 dB (0x03B0 -> about 0x005E).
    near(decodeGain(0x005E), decodeGain(0x03B0) + kDimDb, 0.1f, "dim");

    RecordingTransport t;
    t.bulkOut(pack({{0x9000, 0x4A, 0}, {0x0402, 0x48, 0x40}}));
    assert(t.bulk[0].size() == 8 && t.bulk[0][1] == 0x90 && t.bulk[0][2] == 0x4A && t.bulk[0][7] == 0x40);
    // signed gains: the two values the captures show for inverted signals, and the same positive values as encodeGain
    assert(encodeAmp(-1.0) == 0xF000 && encodeAmp(-0.5) == 0x4000 && encodeAmp(0.5) == 0x8800 && encodeAmp(0) == 0 && encodeAmp(2.0) == 0xA000 && encodeAmp(9.0) == 0xA000);
    for (float db : {0.0f, -3.0f, -10.1f, 6.0f, -40.0f}) assert(encodeAmp(std::pow(10.0, double(db) / 20)) == encodeGain(db));
    for (double x : {-1.7, -0.3, -0.001, 0.2, 1.3}) near(float(decodeAmp(encodeAmp(x))), float(x), 0.0003f, "signed roundtrip");
    auto sp = speakerSelect(1, -30.0f, -23.0f);
    assert(sp[0].value == 0 && sp[1].index == 0x0101 && sp[2].index == 0x0102 && sp[2].value != 0);
    std::puts("digiface codec: all tests passed");
    return 0;
}
