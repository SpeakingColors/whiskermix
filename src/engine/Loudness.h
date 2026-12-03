// Loudness, true peak and correlation for the playing monitor (stereo, before the monitor volume).
// Loudness follows ITU-R BS.1770-4 and EBU Tech 3341 (EBU R128 meter):
//  - K-weighting: a high shelf and a high pass. The filters are built from their analog parameters for any sample rate; at 48 kHz
//    they give the coefficients printed in BS.1770-4 (checked in tests/loudness_test.cpp);
//  - momentary = 400 ms window, short term = 3 s window, both updated every 100 ms;
//  - integrated = 400 ms blocks with 75 % overlap, absolute gate -70 LUFS, relative gate -10 LU. Blocks are kept in 0.05 LU bins,
//    so the relative gate is placed to within 0.05 LU;
//  - channel weights 1.0 for left and right; loudness = -0.691 + 10 log10(sum of the mean squares).
// True peak: 4x oversampling (the method of BS.1770-4 Annex 2) with a WhiskerMix windowed-sinc filter (48 taps), not the example
// filter printed in the standard, so readings can differ from other meters by a few tenths of a dB.
// Correlation: sum(L R) / sqrt(sum L^2 sum R^2) over the last 400 ms; +1 = mono, 0 = unrelated, -1 = out of phase.
#pragma once
#include <atomic>
#include <cmath>
#include <vector>

namespace wm::engine {

struct KBiquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void clear() { z1 = z2 = 0; }
};

// K-weighting stage 1 (high shelf, +4 dB) and stage 2 (high pass, RLB curve), from the analog parameters of the BS.1770 filters.
inline void kWeighting(double sr, KBiquad& shelf, KBiquad& hp) {
    const double pi = 3.14159265358979323846;
    {   const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan(pi * f0 / sr), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416), a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0; shelf.b1 = 2.0 * (K * K - Vh) / a0; shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0; shelf.a2 = (1.0 - K / Q + K * K) / a0; }
    {   const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan(pi * f0 / sr), a0 = 1.0 + K / Q + K * K;
        hp.b0 = 1.0; hp.b1 = -2.0; hp.b2 = 1.0; hp.a1 = 2.0 * (K * K - 1.0) / a0; hp.a2 = (1.0 - K / Q + K * K) / a0; }
}

// 4x oversampling true-peak detector for one channel.
class TruePeak {
public:
    static constexpr int kTaps = 48, kPhases = 4, kPer = kTaps / kPhases;
    TruePeak() {
        const double pi = 3.14159265358979323846;
        for (int i = 0; i < kTaps; ++i) {
            const double t = (double(i) - (kTaps - 1) / 2.0) / kPhases;
            const double sinc = t == 0.0 ? 1.0 : std::sin(pi * t) / (pi * t);
            const double w = 0.5 - 0.5 * std::cos(2.0 * pi * (double(i) + 0.5) / kTaps);   // Hann
            h_[i] = sinc * w;
        }
        for (int p = 0; p < kPhases; ++p) { double s = 0; for (int k = 0; k < kPer; ++k) s += h_[k * kPhases + p]; for (int k = 0; k < kPer; ++k) h_[k * kPhases + p] /= s; }
    }
    float run(float x) {   // returns the largest absolute value of the 4 interpolated samples
        hist_[pos_] = x; pos_ = (pos_ + 1) % kPer;
        double best = 0;
        for (int p = 0; p < kPhases; ++p) {
            double s = 0; for (int k = 0; k < kPer; ++k) s += h_[k * kPhases + p] * hist_[(pos_ + kPer - 1 - k) % kPer];
            best = std::fabs(s) > best ? std::fabs(s) : best;
        }
        return float(best);
    }
    void clear() { for (auto& v : hist_) v = 0; pos_ = 0; }
private:
    double h_[kTaps]{}; float hist_[kPer]{}; int pos_ = 0;
};

class LoudnessMeter {
public:
    static constexpr double kGateAbs = -70.0, kGateRel = -10.0, kBin = 0.05, kLow = -70.0, kHigh = 10.0;
    static constexpr int kBins = int((kHigh - kLow) / kBin);
    // Results for the UI thread (LUFS, dBTP, correlation). -120 = nothing measured yet.
    std::atomic<float> momentary{-120.0f}, shortTerm{-120.0f}, integrated{-120.0f}, truePeakDb{-120.0f}, truePeakMaxDb{-120.0f}, correlation{0.0f};
    std::atomic<bool> resetRequest{false};

    void prepare(double sr) {
        sr_ = sr; step_ = int(sr / 10.0 + 0.5); if (step_ < 1) step_ = 1;
        for (int c = 0; c < 2; ++c) kWeighting(sr, shelf_[c], hp_[c]);
        hist_.assign(kBins, 0); histE_.assign(kBins, 0.0); reset();
    }
    void reset() {
        for (int c = 0; c < 2; ++c) { shelf_[c].clear(); hp_[c].clear(); tp_[c].clear(); }
        for (int j = 0; j < kSubs; ++j) { sub_[j] = 0; subLR_[j] = 0; subLL_[j] = 0; subRR_[j] = 0; }
        nSub_ = 0; acc_ = accLR_ = accLL_ = accRR_ = 0; accN_ = 0; tpBlock_ = 0; tpMax_ = 0;
        std::fill(hist_.begin(), hist_.end(), 0); std::fill(histE_.begin(), histE_.end(), 0.0);
        momentary.store(-120.0f); shortTerm.store(-120.0f); integrated.store(-120.0f); truePeakDb.store(-120.0f); truePeakMaxDb.store(-120.0f); correlation.store(0.0f);
    }
    // Audio thread.
    void process(const float* L, const float* R, int n) {
        if (resetRequest.exchange(false, std::memory_order_relaxed)) reset();
        if (hist_.empty()) return;
        for (int i = 0; i < n; ++i) {
            const double l = hp_[0].run(shelf_[0].run(L[i])), r = hp_[1].run(shelf_[1].run(R[i]));
            acc_ += l * l + r * r;
            accLR_ += double(L[i]) * R[i]; accLL_ += double(L[i]) * L[i]; accRR_ += double(R[i]) * R[i];
            const float t = std::fmax(tp_[0].run(L[i]), tp_[1].run(R[i])); tpBlock_ = t > tpBlock_ ? t : tpBlock_;
            if (++accN_ == step_) endSub();
        }
    }
    static float toLufs(double meanSquare) { return meanSquare <= 0.0 ? -120.0f : float(-0.691 + 10.0 * std::log10(meanSquare)); }

private:
    static constexpr int kSubs = 30;   // 100 ms sub-blocks: 4 = momentary, 30 = short term
    void endSub() {
        sub_[nSub_ % kSubs] = acc_ / step_; subLR_[nSub_ % kSubs] = accLR_; subLL_[nSub_ % kSubs] = accLL_; subRR_[nSub_ % kSubs] = accRR_; ++nSub_;
        acc_ = accLR_ = accLL_ = accRR_ = 0; accN_ = 0;
        const long long have = nSub_ < kSubs ? nSub_ : kSubs;
        if (nSub_ >= 4) {
            double m = 0, lr = 0, ll = 0, rr = 0;
            for (int k = 1; k <= 4; ++k) { const int j = int((nSub_ - k) % kSubs); m += sub_[j]; lr += subLR_[j]; ll += subLL_[j]; rr += subRR_[j]; }
            m /= 4.0; const float lm = toLufs(m); momentary.store(lm, std::memory_order_relaxed);
            correlation.store(ll > 1e-12 && rr > 1e-12 ? float(lr / std::sqrt(ll * rr)) : 0.0f, std::memory_order_relaxed);
            if (lm > kGateAbs) {   // a gating block: kept for the integrated loudness
                int bin = int((double(lm) - kLow) / kBin); bin = bin < 0 ? 0 : bin >= kBins ? kBins - 1 : bin;
                ++hist_[size_t(bin)]; histE_[size_t(bin)] += m;
            }
            integrated.store(integratedNow(), std::memory_order_relaxed);
        }
        if (have >= kSubs) { double s = 0; for (int j = 0; j < kSubs; ++j) s += sub_[j]; shortTerm.store(toLufs(s / kSubs), std::memory_order_relaxed); }
        tpMax_ = tpBlock_ > tpMax_ ? tpBlock_ : tpMax_;
        truePeakDb.store(tpBlock_ < 1e-6f ? -120.0f : 20.0f * std::log10(tpBlock_), std::memory_order_relaxed);
        truePeakMaxDb.store(tpMax_ < 1e-6f ? -120.0f : 20.0f * std::log10(tpMax_), std::memory_order_relaxed);
        tpBlock_ = 0;
    }
    float integratedNow() const {
        double e = 0; long long c = 0;
        for (int b = 0; b < kBins; ++b) { e += histE_[size_t(b)]; c += hist_[size_t(b)]; }
        if (c == 0) return -120.0f;
        const double gate = double(toLufs(e / double(c))) + kGateRel;
        e = 0; c = 0;
        for (int b = 0; b < kBins; ++b) if (kLow + (b + 0.5) * kBin > gate) { e += histE_[size_t(b)]; c += hist_[size_t(b)]; }
        return c == 0 ? -120.0f : toLufs(e / double(c));
    }
    double sr_ = 48000.0; int step_ = 4800;
    KBiquad shelf_[2], hp_[2]; TruePeak tp_[2];
    double sub_[kSubs]{}, subLR_[kSubs]{}, subLL_[kSubs]{}, subRR_[kSubs]{};
    long long nSub_ = 0; double acc_ = 0, accLR_ = 0, accLL_ = 0, accRR_ = 0; int accN_ = 0; float tpBlock_ = 0, tpMax_ = 0;
    std::vector<long long> hist_; std::vector<double> histE_;
};

}  // namespace wm::engine
