// Channel EQ (RBJ biquads) and compressor. Pure C++. Response math is shared with the UI graphs.
#pragma once
#include <cstdint>
#include <cmath>
#include <vector>
#include <algorithm>
#include <algorithm>
#include <complex>
#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace wm::engine {
// Flush denormals to zero for the scope of one audio block (avoids CPU spikes in filter tails).
struct NoDenormals {
#if defined(__SSE__) || defined(_M_X64)
    unsigned old = _mm_getcsr();
    NoDenormals() { _mm_setcsr(old | 0x8040); }
    ~NoDenormals() { _mm_setcsr(old); }
#elif defined(__aarch64__)
    unsigned long old;
    NoDenormals() { asm volatile("mrs %0, fpcr" : "=r"(old)); unsigned long n = old | (1ul << 24); asm volatile("msr fpcr, %0" ::"r"(n)); }
    ~NoDenormals() { asm volatile("msr fpcr, %0" ::"r"(old)); }
#endif
};
}

namespace wm::engine {

constexpr float kPi = 3.14159265358979f;

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad peak(float sr, float f, float gDb, float q) {
        float A = std::pow(10.0f, gDb / 40.0f), w = 2 * kPi * f / sr, al = std::sin(w) / (2 * q), c = std::cos(w);
        return norm(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    static Biquad lowShelf(float sr, float f, float gDb) {
        float A = std::pow(10.0f, gDb / 40.0f), w = 2 * kPi * f / sr, c = std::cos(w), s = std::sin(w);
        float al = s / 2 * std::sqrt(2.0f), t = 2 * std::sqrt(A) * al;
        return norm(A * ((A + 1) - (A - 1) * c + t), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - t),
                    (A + 1) + (A - 1) * c + t, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - t);
    }
    static Biquad highShelf(float sr, float f, float gDb) {
        float A = std::pow(10.0f, gDb / 40.0f), w = 2 * kPi * f / sr, c = std::cos(w), s = std::sin(w);
        float al = s / 2 * std::sqrt(2.0f), t = 2 * std::sqrt(A) * al;
        return norm(A * ((A + 1) + (A - 1) * c + t), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - t),
                    (A + 1) - (A - 1) * c + t, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - t);
    }
    static Biquad highPass(float sr, float f, float q = 0.7071f) {
        float w = 2 * kPi * f / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        return norm((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    float tick(float x) {  // transposed direct form II
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    float magDb(float sr, float f) const {  // |H| at f, for the UI graph
        float w = 2 * kPi * f / sr;
        std::complex<float> z1_(std::cos(w), -std::sin(w)), z2_ = z1_ * z1_;
        auto num = b0 + b1 * z1_ + b2 * z2_, den = 1.0f + a1 * z1_ + a2 * z2_;
        return 20 * std::log10(std::abs(num / den) + 1e-12f);
    }
private:
    static Biquad norm(float B0, float B1, float B2, float A0, float A1, float A2) {
        Biquad q; q.b0 = B0 / A0; q.b1 = B1 / A0; q.b2 = B2 / A0; q.a1 = A1 / A0; q.a2 = A2 / A0; return q;
    }
};

struct FxParams {
    bool eqOn = false, compOn = false;
    float lowCutHz = 0;                       // 0 = off
    float lowGain = 0, lowFreq = 100;         // shelf
    float midGain = 0, midFreq = 1000, midQ = 1;
    float mid2Gain = 0, mid2Freq = 3500, mid2Q = 1;   // second bell (high mid)
    float highGain = 0, highFreq = 8000;      // shelf
    float threshDb = -18, ratio = 3, attackMs = 10, releaseMs = 120, makeupDb = 0, kneeDb = 6;
};

inline bool operator==(const FxParams& a, const FxParams& b) {
    return a.eqOn == b.eqOn && a.compOn == b.compOn && a.lowCutHz == b.lowCutHz && a.lowGain == b.lowGain &&
           a.lowFreq == b.lowFreq && a.midGain == b.midGain && a.midFreq == b.midFreq && a.midQ == b.midQ &&
           a.mid2Gain == b.mid2Gain && a.mid2Freq == b.mid2Freq && a.mid2Q == b.mid2Q &&
           a.highGain == b.highGain && a.highFreq == b.highFreq && a.threshDb == b.threshDb && a.ratio == b.ratio &&
           a.attackMs == b.attackMs && a.releaseMs == b.releaseMs && a.makeupDb == b.makeupDb && a.kneeDb == b.kneeDb;
}


// Static compressor curve: output level for an input level (UI graph and the DSP use the same function).
inline float compOutDb(const FxParams& p, float inDb) {
    float over = inDb - p.threshDb, k = p.kneeDb;
    if (2 * over < -k) return inDb;
    if (2 * over > k) return p.threshDb + over / p.ratio;
    float t = over + k / 2;
    return inDb + (1 / p.ratio - 1) * t * t / (2 * k);
}

class ChannelFx {
public:
    // Off = bypass: a section that is off is not run at all (no filtering, no gain, no state kept). It restarts clean when
    // switched on again. When both sections are off the engine does not call process() and the signal passes untouched.
    void process(const FxParams& p, float sr, const float* in, float* out, int n) {
        if (!p.eqOn) { hp_.z1 = hp_.z2 = lo_.z1 = lo_.z2 = mid_.z1 = mid_.z2 = mid2_.z1 = mid2_.z2 = hi_.z1 = hi_.z2 = 0; }
        if (!p.compOn) { env_ = 0; grDb_ = 0; }
        if (sr != sr_ || !(p == last_)) { rebuild(p, sr); }
        float atk = std::exp(-1.0f / (0.001f * std::max(p.attackMs, 0.1f) * sr)), rel = std::exp(-1.0f / (0.001f * std::max(p.releaseMs, 1.0f) * sr));
        float mk = std::pow(10.0f, p.makeupDb / 20.0f);
        for (int i = 0; i < n; ++i) {
            float x = in[i];
            if (p.eqOn) { if (p.lowCutHz > 0) x = hp_.tick(x); x = lo_.tick(x); x = mid_.tick(x); if (p.mid2Gain != 0) x = mid2_.tick(x); x = hi_.tick(x); }
            if (p.compOn) {
                float lvl = std::fabs(x) + 1e-9f;
                env_ = lvl > env_ ? atk * env_ + (1 - atk) * lvl : rel * env_ + (1 - rel) * lvl;
                float inDb = 20 * std::log10(env_);
                grDb_ = compOutDb(p, inDb) - inDb;
                x *= std::pow(10.0f, grDb_ / 20.0f) * mk;
            }
            out[i] = x;
        }
    }
    float gainReductionDb() const { return grDb_; }
private:
    void rebuild(const FxParams& p, float sr) {
        auto keep = [](Biquad& dst, Biquad src) { src.z1 = dst.z1; src.z2 = dst.z2; dst = src; };
        keep(hp_, p.lowCutHz > 0 ? Biquad::highPass(sr, p.lowCutHz) : Biquad{});
        keep(lo_, Biquad::lowShelf(sr, p.lowFreq, p.lowGain));
        keep(mid_, Biquad::peak(sr, p.midFreq, p.midGain, p.midQ));
        keep(mid2_, Biquad::peak(sr, p.mid2Freq, p.mid2Gain, p.mid2Q));
        keep(hi_, Biquad::highShelf(sr, p.highFreq, p.highGain));
        sr_ = sr; last_ = p;
    }
    Biquad hp_, lo_, mid_, mid2_, hi_;
    float env_ = 0, grDb_ = 0, sr_ = 0;
    FxParams last_;
};


// Subwoofer crossover: Linkwitz-Riley 24 dB/octave (two Butterworth sections). Low and high add up flat (all-pass), so the level at the
// crossover stays right when the sub and the speakers are in phase.
class Crossover {
public:
    void set(float sr, float hz) {
        if (sr == sr_ && hz == hz_) return;
        sr_ = sr; hz_ = hz;
        const float w = 2 * kPi * std::min(hz, 0.45f * sr) / sr, c = std::cos(w), al = std::sin(w) / (2 * 0.70710678f), a0 = 1 + al;
        lp_.b0 = (1 - c) / 2 / a0; lp_.b1 = (1 - c) / a0; lp_.b2 = lp_.b0; lp_.a1 = -2 * c / a0; lp_.a2 = (1 - al) / a0;
        hp_.b0 = (1 + c) / 2 / a0; hp_.b1 = -(1 + c) / a0; hp_.b2 = hp_.b0; hp_.a1 = lp_.a1; hp_.a2 = lp_.a2;
        for (auto& q : l_) copy(q, lp_);
        for (auto& q : h_) copy(q, hp_);
    }
    void reset() { for (auto& q : l_) { q.z1 = q.z2 = 0; }
                   for (auto& q : h_) q.z1 = q.z2 = 0; }
    float low(float x) { return l_[1].tick(l_[0].tick(x)); }
    float high(float x) { return h_[1].tick(h_[0].tick(x)); }
private:
    static void copy(Biquad& d, const Biquad& s) { d.b0 = s.b0; d.b1 = s.b1; d.b2 = s.b2; d.a1 = s.a1; d.a2 = s.a2; }
    Biquad lp_, hp_, l_[2], h_[2]; float sr_ = 0, hz_ = 0;
};

// Ensemble chorus for the FX bus: three moving taps per side, the right side a third of a turn later (Width 0 = both sides alike).
struct StereoChorusParams { float rateHz = 0.6f, depth = 40.0f, width = 100.0f, mix = 50.0f; };   // depth, width, mix in percent
class StereoChorus {
public:
    void prepare(float sr) { sr_ = sr; for (auto& b : b_) b.assign(size_t(sr * 0.05f) + 8, 0.0f); w_ = 0; ph_ = 0; }
    void reset() { for (auto& b : b_) std::fill(b.begin(), b.end(), 0.0f); }
    void process(float& l, float& r, const StereoChorusParams& p) {
        const int n = int(b_[0].size()); if (n < 8) return;
        b_[0][size_t(w_)] = l; b_[1][size_t(w_)] = r;
        ph_ += p.rateHz / sr_; if (ph_ >= 1) ph_ -= 1;
        const float base = 0.014f * sr_, dep = 0.006f * sr_ * p.depth * 0.01f, off = p.width * 0.01f / 6.0f, m = p.mix * 0.01f;
        float o[2];
        for (int s = 0; s < 2; ++s) { float a = 0; for (int k = 0; k < 3; ++k) a += at(b_[s], base + dep * std::sin(2 * kPi * (ph_ + float(k) / 3.0f + float(s) * off))); o[s] = a * 0.57735f; }
        l = l * (1 - m) + o[0] * m; r = r * (1 - m) + o[1] * m;
        if (++w_ >= n) w_ = 0;
    }
private:
    float at(const std::vector<float>& b, float d) const { const int n = int(b.size()); float p = float(w_) - d; if (p < 0) p += float(n); const int i = int(p) % n; const float f = p - std::floor(p); return b[size_t(i)] * (1 - f) + b[size_t(i + 1 >= n ? 0 : i + 1)] * f; }
    std::vector<float> b_[2]; int w_ = 0; float ph_ = 0, sr_ = 48000;
};

// Pink noise (Paul Kellet's filter), scaled to an RMS of 1.0 (measured: the raw filter output has an RMS of 1.7661). Used as a test signal to
// match the loudness of the monitor outputs. Not for the audio chain.
struct PinkNoise {
    float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0; uint32_t seed = 22222;
    explicit PinkNoise(uint32_t s = 22222) : seed(s) {}
    float next() {
        seed = seed * 1664525u + 1013904223u;
        const float w = float(seed >> 8) / 8388608.0f - 1.0f;
        b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f; b2 = 0.96900f * b2 + w * 0.1538520f;
        b3 = 0.86650f * b3 + w * 0.3104856f; b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
        const float o = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f; b6 = w * 0.115926f;
        return o * (1.0f / 1.7661f);
    }
};

}  // namespace wm::engine
