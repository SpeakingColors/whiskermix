// Digiface USB mixer codec: gain values and packet layout. Pure C++, no hardware calls.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace wm::digiface {

constexpr uint16_t kGainTop = 0xA000;    // +6.02 dB
constexpr uint16_t kGainUnity = 0x9000;  // 0 dB
constexpr uint16_t kPhaseInvert = 0xF000;

// One 32-bit little-endian word on the bulk OUT endpoint.
struct Word {
    uint16_t value;
    uint8_t channel;
    uint8_t flag;
    void pack(std::vector<uint8_t>& out) const {
        out.push_back(value & 0xFF);
        out.push_back(value >> 8);
        out.push_back(channel);
        out.push_back(flag);
    }
};

// One vendor control write (bmRequestType 0x40, bRequest 0x15).
struct ControlWrite {
    uint16_t value;
    uint16_t index;
};

// Gain value: linear amplitude in two ranges.
//   value <  0x8000: amplitude = value / 32768
//   value >= 0x8000: amplitude = (value - 0x8000) / 4096
// Truncated, not rounded: the vendor mixer writes 0x8B53 for a typed -3 dB (rounding would give 0x8B54).
inline uint16_t encodeGain(float db) {
    if (db <= -120.0f) return 0;
    const double amp = std::min(2.0, std::pow(10.0, double(db) / 20.0));
    if (amp < 0.5) return uint16_t(amp * 32768.0);
    const long v = 0x8000 + long(amp * 4096.0);
    return uint16_t(std::min<long>(v, kGainTop));
}

// Signed gain. Both ranges are 15-bit two's complement numbers: bit 15 picks the scale (1/4096 or 1/32768). This explains every value in the
// captures, including the two that looked like markers: phase inverted 0xF000 = -1.0, M/S side 0x4000 = -0.5.
inline uint16_t encodeAmp(double amp) {
    const double a = std::min(2.0, std::fabs(amp));
    if (a < 0.5 || (a == 0.5 && amp < 0)) { const int v = int(a * 32768.0); return uint16_t((amp < 0 ? 0x8000 - v : v) & 0x7FFF); }
    const int v = int(a * 4096.0);
    return uint16_t(0x8000 | ((amp < 0 ? 0x8000 - v : v) & 0x7FFF));
}
inline double decodeAmp(uint16_t v) { int x = v & 0x7FFF; if (x >= 0x4000) x -= 0x8000; return x / ((v & 0x8000) ? 4096.0 : 32768.0); }

inline float decodeGain(uint16_t v) {
    if (v == 0) return -120.0f;
    const double amp = v < 0x8000 ? v / 32768.0 : (v - 0x8000) / 4096.0;
    return amp <= 0.0 ? -120.0f : float(20.0 * std::log10(amp));
}

// Route table (CONFIRMED by replaying the "all faders" capture, 2026-12-22). One handle (0x40, 0x41, ...) is one live route: one hardware
// input or playback channel to one hardware output channel, with its own gain. A word with flag 0x40 binds a handle to a route, a word with
// flag 0 sets its gain; gain 0 ends the route and frees the handle, and a new route takes the lowest free handle. (In the capture COMPUTER
// gets 40 41 44 45 because BROWSER still holds 42 43 46 47; once BROWSER is down, the next strips get 40 to 43.)
// The bind value is (output << 9) | (playback << 8) | channel, all 0-based. Outputs 0 to 3 are in the captures (Main and its linked Main B);
// higher outputs follow the same rule but no capture shows them yet. Handles 0x40 to 0x4F were seen in use; the size of the table is unknown.
constexpr uint8_t kFirstHandle = 0x40;
constexpr int kSeenHandles = 16, kMaxHandles = 192;
inline uint16_t bindValue(int output, bool playback, int hwChannel) { return uint16_t(((output & 0x7F) << 9) | ((playback ? 1 : 0) << 8) | (hwChannel & 0xFF)); }

// Hardware output volume (CONFIRMED by the "all faders" capture): vendor control OUT, wIndex = 0x0100 + output channel
// (0-based hardware output). A stereo strip writes both channels with the same value. Main = outputs 0/1 (ADAT 1/2),
// Speaker B = outputs 2/3 in the captured setup.
inline std::vector<ControlWrite> outputVolume(int hwFirst, bool stereo, float db) {
    const uint16_t v = encodeGain(db);
    std::vector<ControlWrite> w{{v, uint16_t(0x0100 + hwFirst)}};
    if (stereo) w.push_back({v, uint16_t(0x0100 + hwFirst + 1)});
    return w;
}
// Older name: bank 0 = Main A (outputs 0/1), 1 = Main B (outputs 2/3).
inline std::vector<ControlWrite> mainVolume(int bank, float db) { return outputVolume(2 * bank, true, db); }

constexpr float kDimDb = -20.0f;

// Speaker switch: the inactive bank is set to zero, the active bank to its level.
inline std::vector<ControlWrite> speakerSelect(int activeBank, float levelA, float levelB) {
    auto a = mainVolume(0, activeBank == 0 ? levelA : -120.0f);
    auto b = mainVolume(1, activeBank == 1 ? levelB : -120.0f);
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

inline std::vector<uint8_t> pack(const std::vector<Word>& words) {
    std::vector<uint8_t> out;
    for (const auto& w : words) w.pack(out);
    return out;
}

}  // namespace wm::digiface
