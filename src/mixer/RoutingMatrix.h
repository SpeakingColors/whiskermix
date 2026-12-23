// Routing matrix: gain in dB from every input to every output, with "no route" as -inf. Each route can also be muted or phase inverted on its
// own (TotalMix FX matrix, RME guide chapter 20): the level is kept and comes back when the mute goes off.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace wm::mixer {

constexpr float kNoRoute = -120.0f;

class RoutingMatrix {
public:
    RoutingMatrix(int inputs = 0, int outputs = 0)
        : in_(inputs), out_(outputs), g_(size_t(inputs) * size_t(outputs), kNoRoute), f_(size_t(inputs) * size_t(outputs), 0) {}
    int inputs() const { return in_; }
    int outputs() const { return out_; }
    float get(int i, int o) const { return g_.at(idx(i, o)); }
    void set(int i, int o, float db) { g_.at(idx(i, o)) = db; }
    bool routed(int i, int o) const { return get(i, o) > kNoRoute; }
    void toggle(int i, int o, float db = 0.0f) { set(i, o, routed(i, o) ? kNoRoute : db); }
    void clear() { std::fill(g_.begin(), g_.end(), kNoRoute); std::fill(f_.begin(), f_.end(), uint8_t(0)); }
    // Per route: mute and phase inversion.
    bool muted(int i, int o) const { return (f_.at(idx(i, o)) & 1) != 0; }
    bool inverted(int i, int o) const { return (f_.at(idx(i, o)) & 2) != 0; }
    void setMuted(int i, int o, bool v) { auto& f = f_.at(idx(i, o)); f = uint8_t(v ? f | 1 : f & ~1); }
    void setInverted(int i, int o, bool v) { auto& f = f_.at(idx(i, o)); f = uint8_t(v ? f | 2 : f & ~2); }
    int flags(int i, int o) const { return f_.at(idx(i, o)); }
    void setFlags(int i, int o, int v) { f_.at(idx(i, o)) = uint8_t(v & 63); }
    // Matrix mono mode: the four crosspoints of one route (left and right of the channel to left and right of the output). Normal is left to left
    // and right to right. A mono channel has only the first and the last: does it reach the left side, does it reach the right side.
    enum Cross { LL = 0, RR = 1, LR = 2, RL = 3 };   // LR = channel left to output right
    bool cross(int i, int o, Cross k) const { const bool bit = (f_.at(idx(i, o)) >> (2 + int(k))) & 1; return k <= RR ? !bit : bit; }
    void setCross(int i, int o, Cross k, bool on) { auto& f = f_.at(idx(i, o)); const int m = 1 << (2 + int(k)); const bool bit = k <= RR ? !on : on; f = uint8_t(bit ? f | m : f & ~m); }
    bool plain(int i, int o) const { return f_.at(idx(i, o)) < 4; }   // no crosspoint was changed
    // Add a row or column (the window grows as channels are added).
    void addInput() { g_.insert(g_.end(), size_t(out_), kNoRoute); f_.insert(f_.end(), size_t(out_), uint8_t(0)); ++in_; }
    void addOutput() { resize(in_, out_ + 1); }
    // Stereo split / join keep the routing in step with the channel list: a new row right after `at` that copies row `at`,
    // and removal of row `at` (the right-hand channel of a joined pair).
    void duplicateInput(int at) {
        std::vector<float> n(g_.begin(), g_.begin() + ptrdiff_t(size_t(at + 1) * size_t(out_)));
        n.insert(n.end(), g_.begin() + ptrdiff_t(size_t(at) * size_t(out_)), g_.begin() + ptrdiff_t(size_t(at + 1) * size_t(out_)));
        n.insert(n.end(), g_.begin() + ptrdiff_t(size_t(at + 1) * size_t(out_)), g_.end());
        std::vector<uint8_t> fl(f_.begin() + ptrdiff_t(size_t(at) * size_t(out_)), f_.begin() + ptrdiff_t(size_t(at + 1) * size_t(out_)));
        f_.insert(f_.begin() + ptrdiff_t(size_t(at + 1) * size_t(out_)), fl.begin(), fl.end());
        g_ = n; ++in_;
    }
    void eraseInput(int at) { f_.erase(f_.begin() + ptrdiff_t(size_t(at) * size_t(out_)), f_.begin() + ptrdiff_t(size_t(at + 1) * size_t(out_))); g_.erase(g_.begin() + ptrdiff_t(size_t(at) * size_t(out_)), g_.begin() + ptrdiff_t(size_t(at + 1) * size_t(out_))); --in_; }
    // Grow or shrink, keeping existing routes (used after recalling a snapshot with a different channel count).
    void resize(int inputs, int outputs) {
        RoutingMatrix n(inputs, outputs);
        for (int i = 0; i < std::min(in_, inputs); ++i) for (int o = 0; o < std::min(out_, outputs); ++o) { n.set(i, o, get(i, o)); n.setFlags(i, o, flags(i, o)); }
        *this = n;
    }
    const std::vector<float>& data() const { return g_; }

private:
    size_t idx(int i, int o) const { return size_t(i) * size_t(out_) + size_t(o); }
    int in_, out_;
    std::vector<float> g_;
    std::vector<uint8_t> f_;   // bit 0 = muted, 1 = phase inverted, 2 and 3 = left to left and right to right switched off, 4 and 5 = left to right and right to left switched on
};

}  // namespace wm::mixer
