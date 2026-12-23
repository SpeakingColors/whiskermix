// Reference track for A/B listening: a finished song that plays on the monitors instead of the mix, at the same loudness, so the ear compares
// the sound and not the level. The app loads and resamples the file; load() hands it over, the audio thread only reads. Pure C++.
//  - It runs in a loop from the moment it is loaded, also while the mix is heard, so switching never restarts the song.
//  - Level match: the reference is moved to the integrated loudness of the mix (BS.1770, the meter in the sidebar; press it to start a new
//    measurement). Until the mix has been measured, or with matching off, only the trim applies. Never raised by more than 12 dB.
//  - The switch fades over about 10 ms.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>
#include "Loudness.h"

namespace wm::engine {

class RefPlayer {
public:
    struct Song { std::vector<float> l, r; float lufs = -120.0f; };
    // UI thread. The song must already be at the engine's sample rate.
    void load(std::vector<float> l, std::vector<float> r, double sr) {
        auto s = std::make_shared<Song>(); if (r.size() != l.size()) r = l; s->l = std::move(l); s->r = std::move(r);
        if (!s->l.empty()) { LoudnessMeter m; m.prepare(sr); for (size_t i = 0; i < s->l.size(); i += 4096) m.process(&s->l[i], &s->r[i], int(std::min<size_t>(4096, s->l.size() - i))); s->lufs = m.integrated.load(); }
        put(std::move(s));
    }
    void unload() { on.store(false); put(nullptr); }
    bool loaded() const { return cur_ != nullptr && !cur_->l.empty(); }
    float lufs() const { return cur_ ? cur_->lufs : -120.0f; }
    float position() const { return cur_ && !cur_->l.empty() ? float(double(pos_.load(std::memory_order_relaxed)) / double(cur_->l.size())) : 0.0f; }   // 0..1
    void seek(float p) { if (loaded()) seek_.store((long long)(double(std::max(0.0f, std::min(0.999f, p))) * double(cur_->l.size()))); }
    std::atomic<bool> on{false}, match{true}; std::atomic<float> trimDb{0.0f};
    // The gain the reference plays at, given the measured loudness of the mix.
    float gainDb(float mixLufs) const {
        float g = trimDb.load(); const float own = lufsA_.load(std::memory_order_relaxed);
        if (match.load() && mixLufs > -69.0f && own > -69.0f) g += mixLufs - own;
        return std::min(12.0f, std::max(-60.0f, g));
    }
    // Audio thread: replaces L and R when the reference is heard. Call once per block for the playing monitor.
    void process(float* L, float* R, int n, float mixLufs, float sr) {
        busy_.store(true); const Song* s = use_.load();   // both sequentially consistent, so put() never frees a song that is being read
        if (s && !s->l.empty()) {
            const long long len = (long long)s->l.size(); const long long sk = seek_.exchange(-1); long long p = sk >= 0 ? sk % len : pos_.load(std::memory_order_relaxed) % len;
            const float want = on.load() ? 1.0f : 0.0f, k = 1.0f - std::exp(-1.0f / (0.003f * sr)), g = std::pow(10.0f, gainDb(mixLufs) / 20.0f);
            if (want == 0.0f && fade_ < 1e-4f) { fade_ = 0; g_ = g; p = (p + n) % len; }
            else for (int i = 0; i < n; ++i) { fade_ += (want - fade_) * k; g_ += (g - g_) * k; L[i] += (s->l[size_t(p)] * g_ - L[i]) * fade_; R[i] += (s->r[size_t(p)] * g_ - R[i]) * fade_; if (++p >= len) p = 0; }
            pos_.store(p, std::memory_order_relaxed);
        } else fade_ = 0;
        busy_.store(false);
    }
private:
    void put(std::shared_ptr<Song> s) {
        lufsA_.store(s ? s->lufs : -120.0f); use_.store(s.get()); while (busy_.load()) {}   // at most the rest of one audio block
        cur_ = std::move(s); pos_.store(0);
    }
    std::shared_ptr<Song> cur_; std::atomic<const Song*> use_{nullptr}; std::atomic<bool> busy_{false};
    std::atomic<long long> pos_{0}, seek_{-1}; std::atomic<float> lufsA_{-120.0f}; float fade_ = 0, g_ = 1;
};

}  // namespace wm::engine
