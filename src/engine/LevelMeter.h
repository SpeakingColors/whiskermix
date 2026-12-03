// Level meter core, after the RME Digiface USB User's Guide 19.3 and 19.6:
//  - peak: zero attack, one sample is enough for a full scale display;
//  - RMS: mathematically correct RMS with a slow time constant (the manual gives no number; WhiskerMix uses 300 ms);
//  - over (OVR): a number of consecutive full scale samples (1 to 10, Preferences "Full scale samples for OVR").
// "Full scale" here is |x| >= 1.0 (0 dBFS); the engine works in float, so a sample can go past it.
// Audio thread side is LevelMeter::block(); the UI reads MeterTap (atomics) and does peak hold and the +3 dB RMS option.
#pragma once
#include <atomic>
#include <cmath>

namespace wm::engine {

constexpr float kRmsTimeSec = 0.3f;
constexpr float kRms3Db = 3.0103f;   // 20 log10(sqrt 2): RMS +3 dB makes a full scale sine read 0 dBFS on both peak and RMS

struct MeterTap {   // one signal, shared with the UI thread
    std::atomic<float> peak{0.0f}, ms{0.0f};
    std::atomic<int> overs{0};   // overs counted since the UI last took them
    void reset() { peak.store(0.0f); ms.store(0.0f); overs.store(0); }
};

struct LevelMeter {   // audio thread state for one signal
    float ms = 0.0f; int run = 0;
    // Measure one block. a = per-sample smoothing factor (rmsCoef), ovrN = consecutive full scale samples for an over.
    void block(const float* x, int n, float a, int ovrN, MeterTap& tap) {
        float pk = 0.0f, m = ms; int overs = 0;
        for (int i = 0; i < n; ++i) {
            const float v = std::fabs(x[i]);
            pk = v > pk ? v : pk;
            m += a * (v * v - m);
            if (v >= 1.0f) { if (++run == ovrN) ++overs; } else run = 0;
        }
        ms = m < 1e-20f ? 0.0f : m;
        tap.peak.store(pk, std::memory_order_relaxed); tap.ms.store(ms, std::memory_order_relaxed);
        if (overs) tap.overs.fetch_add(overs, std::memory_order_relaxed);
    }
    void silent(MeterTap& tap) { ms = 0.0f; run = 0; tap.peak.store(0.0f, std::memory_order_relaxed); tap.ms.store(0.0f, std::memory_order_relaxed); }
};

inline float rmsCoef(float sampleRate) { return 1.0f - std::exp(-1.0f / (kRmsTimeSec * sampleRate)); }
inline float linToDb(float v) { return v < 1e-6f ? -120.0f : 20.0f * std::log10(v); }
inline float msToDb(float ms) { return ms < 1e-12f ? -120.0f : 10.0f * std::log10(ms); }

// UI side: peak hold (TotalMix "Peak Hold Time", 0.1 to 9.9 s; 0 = off) and the OVR light, held as long as the peak.
struct MeterHold {
    float holdDb = -120.0f; double holdAt = 0.0, ovrAt = -1e9; bool ovr = false;
    void update(float peakDb, bool newOver, double nowSec, float holdSec) {
        if (peakDb >= holdDb || holdSec <= 0.0f || nowSec - holdAt > double(holdSec)) { holdDb = peakDb; holdAt = nowSec; }
        if (newOver) ovrAt = nowSec;
        ovr = nowSec - ovrAt <= double(holdSec > 0.0f ? holdSec : 1.0f);
    }
    void clear() { holdDb = -120.0f; holdAt = 0.0; ovrAt = -1e9; ovr = false; }
};

}  // namespace wm::engine
