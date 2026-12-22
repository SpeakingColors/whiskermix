// Digiface USB hardware meters, decoded from the "all faders" capture on 2026-12-22. Pure C++, no USB calls.
// Every 20 ms the vendor mixer reads six blocks of 512 bytes from bulk endpoint 0x84: for the hardware inputs, the software playbacks and the
// hardware outputs in turn, one block of average levels (64-bit little endian words, one per channel) and one block of peaks (32-bit words).
//   - channel n is word n (phones outputs = 32 and 33, seen in the output block);
//   - peak: 24-bit sample value shifted left by 4, so 0 dBFS = 2^27; average: mean square in the same unit;
//   - the end of a peak block (words 72 to 127) reads FFFFFFF0, FFFFFFF1 or FFFFFFF2: inputs, playbacks, outputs. The reader uses that mark to
//     stay in step.
// Checked against the capture: with one input open, output level / input level / fader gain gives 0.0068 to 0.0069, and the Main volume written
// in that capture was 0.0068. The input levels agree with the vendor mixer's own readout on the same setup (screenshot of another moment:
// -82.2, -66.4, -64.1, -97.6 dB there, -80, -64, -63, -96 dB here).
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace wm::digiface {

class MeterReader {
public:
    static constexpr int kBlock = 512, kChannels = 64, kGroups = 3;   // group 0 = inputs, 1 = playbacks, 2 = outputs
    // Feed the blocks in the order they arrive. Returns the group (0..2) a peak block completed, or -1.
    int feed(const uint8_t* b, size_t n) {
        if (n != size_t(kBlock)) { have_ = false; return -1; }
        const uint32_t tail = u32(b, 127);
        if (tail < 0xFFFFFFF0u || tail > 0xFFFFFFF2u || u32(b, 72) != tail) { std::memcpy(avg_, b, sizeof avg_); have_ = true; return -1; }
        const int g = int(tail & 0xF);
        for (int c = 0; c < kChannels; ++c) {
            peak_[g][c] = db20(double(u32(b, c)) / 134217728.0);
            if (have_) { const double ms = double(u64(avg_, c)) / (134217728.0 * 134217728.0); rms_[g][c] = ms <= 1e-12 ? -120.0f : float(10.0 * std::log10(ms)); }
        }
        have_ = false; ++count_[g];
        return g;
    }
    float peakDb(int group, int ch) const { return ok(group, ch) ? peak_[group][ch] : -120.0f; }
    float rmsDb(int group, int ch) const { return ok(group, ch) ? rms_[group][ch] : -120.0f; }
    unsigned count(int group) const { return count_[group]; }   // how many times this group was read
private:
    bool ok(int g, int c) const { return g >= 0 && g < kGroups && c >= 0 && c < kChannels && count_[g] > 0; }
    static uint32_t u32(const uint8_t* b, int i) { b += i * 4; return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24; }
    static uint64_t u64(const uint8_t* b, int i) { return uint64_t(u32(b, i * 2)) | uint64_t(u32(b, i * 2 + 1)) << 32; }
    static float db20(double a) { return a <= 1e-6 ? -120.0f : float(20.0 * std::log10(a)); }
    uint8_t avg_[kBlock] = {}; bool have_ = false;
    float peak_[kGroups][kChannels] = {}, rms_[kGroups][kChannels] = {}; unsigned count_[kGroups] = {};
};

}  // namespace wm::digiface
