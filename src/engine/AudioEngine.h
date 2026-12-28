// Software mixer core. Pure C++, no PipeWire or JUCE calls, so it is fully testable.
// Channels are mono inputs. Each bus is a stereo pair. Routing matrix (channel x bus) holds send gain in dB.
// Threading: the UI edits Mixer/RoutingMatrix, then calls sync() to hand a copy to the audio thread through a
// lock-free triple buffer. process() only reads that copy and never allocates or locks.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>
#include "../mixer/MixerModel.h"
#include "../mixer/RoutingMatrix.h"
#include "../mixer/Submix.h"
#include "../mixer/MasterSolo.h"
#include "Dsp.h"
#include "LevelMeter.h"
#include "Loudness.h"
#include "Reverb.h"
#include "Chain.h"
#include "TripleBuffer.h"
#include "RefPlayer.h"
#include "VirtualFeed.h"

namespace wm::engine {

constexpr size_t kMaxChannels = 64, kMaxBuses = 24;   // everything is preallocated for these, so channels can be added live

inline float dbToLin(float db) { return db <= -119.0f ? 0.0f : std::pow(10.0f, db / 20.0f); }

class AudioEngine {
  private:
    struct Snap { mixer::State state; mixer::RoutingMatrix routing; };
  public:
public:
    AudioEngine(mixer::Mixer& m, mixer::RoutingMatrix& r, float sampleRate = 48000.0f) : mx_(m), rt_(r) {
        setSampleRate(sampleRate);
        prepare(4096);
    }
    float sampleRate() const { return sr_; }
    void setSampleRate(float sr) { sr_ = sr; coef_ = 1.0f - std::exp(-1.0f / (0.005f * sr)); }

    // UI thread. Call while audio is stopped (device start), and whenever channels or buses are added.
    void prepare(int maxFrames) {
        maxFrames_ = maxFrames;
        for (int i = 0; i < 3; ++i) { snaps_.all(i).state = mx_.state(); snaps_.all(i).routing = rt_; }
        cur_.assign(kMaxChannels * kMaxBuses * 2, 0.0f); curX_.assign(kMaxChannels * kMaxBuses * 2, 0.0f);
        curSend_.assign(kMaxChannels * 2, 0.0f); wl_.assign(size_t(maxFrames), 0.0f); wr_.assign(size_t(maxFrames), 0.0f); srcp_.assign(kMaxChannels, nullptr);
        fx_.assign(kMaxChannels, ChannelFx{}); chain_.assign(kMaxChannels, ChannelChain{}); for (auto& c : chain_) c.prepare(sr_);
        fxIn_.reset(new std::atomic<float>[kMaxChannels * kFxKinds]); fxOut_.reset(new std::atomic<float>[kMaxChannels * kFxKinds]);
        for (size_t i = 0; i < kMaxChannels * kFxKinds; ++i) { fxIn_[i] = 0; fxOut_[i] = 0; }
        buf_.assign(kMaxChannels, std::vector<float>(size_t(maxFrames)));
        gr_.reset(new std::atomic<float>[kMaxChannels]);
        for (size_t i = 0; i < kMaxChannels; ++i) gr_[i] = 0;
        tapIn_.reset(new MeterTap[kMaxChannels * 2]); tapOut_.reset(new MeterTap[kMaxBuses * 2]);
        mIn_.assign(kMaxChannels * 2, LevelMeter{}); mOut_.assign(kMaxBuses * 2, LevelMeter{});
        loud_.prepare(double(sr_));
        for (auto& g : limGain_) g = 1.0f;
        pflL_.assign(size_t(maxFrames), 0.0f); pflR_.assign(size_t(maxFrames), 0.0f); cueL_.assign(size_t(maxFrames), 0.0f); cueR_.assign(size_t(maxFrames), 0.0f);
        roomL_.assign(kMaxBuses, ChannelFx{}); roomR_.assign(kMaxBuses, ChannelFx{}); xL_.assign(kMaxBuses, Crossover{}); xR_.assign(kMaxBuses, Crossover{}); subSum_.assign(size_t(maxFrames), 0.0f);
        rev_.assign(kMaxBuses, ReverbUnit{}); dly_.assign(kMaxBuses, ShimmerDelay{});
        cho_.assign(kMaxBuses, StereoChorus{}); for (auto& c : cho_) c.prepare(sr_);
        for (auto& r : rev_) r.prepare(sr_);
        for (auto& d : dly_) d.prepare(sr_);
        zero_.assign(size_t(maxFrames), 0.0f); feedBuf_.assign(kMaxChannels, std::vector<float>(size_t(maxFrames))); mapPtrs_.assign(kMaxChannels, nullptr);
        fxR_.assign(kMaxChannels, ChannelFx{}); chainR_.assign(kMaxChannels, ChannelChain{}); for (auto& c : chainR_) c.prepare(sr_);
        bufR_.assign(kMaxChannels, std::vector<float>(size_t(maxFrames))); feedBufR_.assign(kMaxChannels, std::vector<float>(size_t(maxFrames))); srcpR_.assign(kMaxChannels, nullptr); mapR_.assign(kMaxChannels, nullptr);
        nc_ = 0; nb_ = 0;
    }
    // UI thread: publish the current mixer state to the audio thread (cheap; call after edits, e.g. every 16 ms).
    // Pink noise on the playing monitor, to match the loudness of the monitors with a meter. The noise goes through the monitor's own volume, so
    // each monitor is measured the way it is played. dbfs is the RMS level before the monitor volume (clamped to -60..-10 dBFS). It switches off by
    // itself after five minutes and is never saved.
    void setTestNoise(bool on, float dbfs = -20.0f) {
        noiseDb_.store(std::min(-10.0f, std::max(-60.0f, dbfs)));
        noiseLeft_.store(on ? static_cast<long long>(300.0 * sr_) : 0LL);
    }
    bool testNoiseOn() const { return noiseLeft_.load() > 0; }
    void sync() {
        auto& s = snaps_.writeSlot();
        s.state = mx_.state(); s.routing = rt_;
        snaps_.publish();
    }

    // Audio thread, right after processing: one side of a strip after its own EQ, dynamics and effects, before fader, pan and mute. nullptr = none.
    // This is what the Digiface's playback channels get while the Digiface does the mixing.
    const float* stripPreFader(int c, bool right) const { return c < 0 || size_t(c) >= nc_ ? nullptr : right ? srcpR_[size_t(c)] : srcp_[size_t(c)]; }
    // Audio thread. in[c] = nframes of channel c. out[2*b], out[2*b+1] = bus b left and right.
    void process(const float* const* in, float* const* out, int n) { processSnap(snaps_.acquire(), in, out, n); }
    // Like process(), with an own right input per strip: inR[c] is the right side of strip c when that strip is stereo (ignored for mono strips).
    // Use this when every strip has its own left and right port, so a stereo strip never borrows the next strip as its right side.
    void processStereo(const float* const* in, const float* const* inR, float* const* out, int n) { processSnap(snaps_.acquire(), in, out, n, inR); }
    // Same, but builds the channel inputs itself: hardware strips read device input hwFirst, software playback strips read
    // virtual channel hwFirst from the feed, anything else is silence. dev[i] = nframes of device input i.
    void processMapped(const float* const* dev, int nDev, VirtualFeed& vf, float* const* out, int n) {
        const Snap& sn = snaps_.acquire();
        if (n > maxFrames_ || zero_.size() < size_t(n)) { processSnap(sn, mapPtrs_.data(), out, 0); return; }
        const size_t nc = std::min(sn.state.channels.size(), kMaxChannels);
        for (size_t c = 0; c < nc; ++c) {
            const auto& ch = sn.state.channels[c]; const float* p = zero_.data();
            if (ch.hwFirst >= 0) {
                if (ch.playback) { float* d = feedBuf_[c].data(); if (vf.read(size_t(ch.hwFirst), d, n)) p = d; }
                else if (ch.hwFirst < nDev && dev[ch.hwFirst]) p = dev[ch.hwFirst];
            }
            mapPtrs_[c] = p; mapR_[c] = nullptr;
            if (ch.stereoLinked) {   // a stereo strip owns two hardware channels: the right one is hwFirst + 1 (not the next strip)
                const float* q = zero_.data();
                if (ch.hwFirst >= 0) {
                    if (ch.playback) { float* d = feedBufR_[c].data(); if (vf.read(size_t(ch.hwFirst) + 1, d, n)) q = d; }
                    else if (ch.hwFirst + 1 < nDev && dev[ch.hwFirst + 1]) q = dev[ch.hwFirst + 1];
                }
                mapR_[c] = q;
            }
        }
        for (size_t c = nc; c < kMaxChannels; ++c) { mapPtrs_[c] = zero_.data(); mapR_[c] = nullptr; }
        processSnap(sn, mapPtrs_.data(), out, n, mapR_.data());
    }
    void processSnap(const Snap& sn, const float* const* in, float* const* out, int n, const float* const* inR = nullptr) {
        const auto t0 = std::chrono::steady_clock::now();
        render(sn, in, out, n, inR);
        if (n > 0) {   // share of the time one block lasts that the mixer needs, smoothed
            const float us = std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - t0).count(), load = us * 1e-6f * sr_ / float(n);
            load_.store(load_.load(std::memory_order_relaxed) * 0.95f + load * 0.05f, std::memory_order_relaxed);
        }
    }
    void render(const Snap& sn, const float* const* in, float* const* out, int n, const float* const* inR) {   // inR[c] = right input of stereo strip c (null: the right one is channel c+1)
        const auto& st = sn.state; const auto& rt = sn.routing;
        size_t nc = st.channels.size(), nb = st.buses.size();
        if (nc > kMaxChannels || nb > kMaxBuses || rt.inputs() != int(nc) || rt.outputs() != int(nb) || n > maxFrames_) {
            for (size_t o = 0; o < nb * 2 && o < kMaxBuses * 2; ++o) std::fill(out[o], out[o] + n, 0.0f);   // inconsistent: silence
            return;
        }
        const int fxBus = wm::mixer::fxReturnIndex(st);   // -1 = no FX return (fewer than two buses)
        if (nc != nc_ || nb != nb_) {   // channels or buses added or removed live: reset the DSP state of the ones that appeared
            for (size_t c = nc_; c < nc; ++c) { fx_[c] = ChannelFx{}; mIn_[c * 2] = LevelMeter{}; mIn_[c * 2 + 1] = LevelMeter{}; }
            for (size_t c = 0; c < kMaxChannels; ++c) for (size_t b = 0; b < kMaxBuses; ++b)
                if (c >= nc_ || b >= nb_) { cur_[(c * kMaxBuses + b) * 2] = 0; cur_[(c * kMaxBuses + b) * 2 + 1] = 0; curX_[(c * kMaxBuses + b) * 2] = 0; curX_[(c * kMaxBuses + b) * 2 + 1] = 0; }
            nc_ = nc; nb_ = nb;
        }
        NoDenormals nd;
        for (size_t o = 0; o < nb * 2; ++o) std::fill(out[o], out[o] + n, 0.0f);
        bool anySolo = false;
        for (const auto& c : st.channels) anySolo = anySolo || c.solo;
        const float ra = rmsCoef(sr_); const int ovrN = ovrSamples_.load(std::memory_order_relaxed);
        // PFL (live solo mode): soloed channels play pre-fader on the Cue/PFL destination and nothing is soloed in place
        const bool pflOn = st.fn.pfl && anySolo;
        if (st.fn.pfl) anySolo = false;
        if (pflOn) { std::fill(pflL_.begin(), pflL_.begin() + n, 0.0f); std::fill(pflR_.begin(), pflR_.begin() + n, 0.0f); }
        // Pass 1: peaks and channel EQ/compressor.
        for (size_t c = 0; c < nc; ++c) {
            const auto& ch = st.channels[c];
            const bool post = postFxMeters_.load(std::memory_order_relaxed);   // meters after the channel's EQ, dynamics and effects (TotalMix "Post FX")
            // meters: left (or mono) side, and the right side of a stereo strip (its own right input, or the next strip)
            if (!post) mIn_[c * 2].block(in[c], n, ra, ovrN, tapIn_[c * 2]);
            const float* rsrc = (inR && ch.stereoLinked && inR[c]) ? inR[c] : (ch.stereoLinked && c + 1 < nc) ? in[c + 1] : nullptr;
            if (post) {} else if (rsrc) mIn_[c * 2 + 1].block(rsrc, n, ra, ovrN, tapIn_[c * 2 + 1]); else mIn_[c * 2 + 1].silent(tapIn_[c * 2 + 1]);
            srcp_[c] = in[c];
            bool chainOn = false; for (int k = 0; k < kFxKinds; ++k) chainOn = chainOn || ch.chain.s[k].on;
            if (ch.fx.eqOn || ch.fx.compOn || chainOn) {
                float* b = buf_[c].data();
                if (ch.fx.eqOn || ch.fx.compOn) fx_[c].process(ch.fx, sr_, in[c], b, n); else std::memcpy(b, in[c], size_t(n) * sizeof(float));
                float ip[kFxKinds], op[kFxKinds];
                chain_[c].process(ch.chain, b, n, ip, op);
                for (int k = 0; k < kFxKinds; ++k) { fxIn_[c * kFxKinds + size_t(k)].store(ip[k], std::memory_order_relaxed); fxOut_[c * kFxKinds + size_t(k)].store(op[k], std::memory_order_relaxed); }
                srcp_[c] = b;
                gr_[c].store(fx_[c].gainReductionDb(), std::memory_order_relaxed);
            } else {   // everything off: bypass, the signal is not touched and all state is cleared
                fx_[c].process(ch.fx, sr_, in[c], buf_[c].data(), 0); chain_[c].process(ch.chain, buf_[c].data(), 0);
                for (int k = 0; k < kFxKinds; ++k) { fxIn_[c * kFxKinds + size_t(k)].store(0, std::memory_order_relaxed); fxOut_[c * kFxKinds + size_t(k)].store(0, std::memory_order_relaxed); }
                gr_[c].store(0.0f, std::memory_order_relaxed);
            }
            srcpR_[c] = nullptr;
            if (inR && ch.stereoLinked && inR[c]) {   // right side of a stereo strip: same settings, own DSP state
                srcpR_[c] = inR[c];
                if (ch.fx.eqOn || ch.fx.compOn || chainOn) {
                    float* b = bufR_[c].data(); float ip[kFxKinds], op[kFxKinds];
                    if (ch.fx.eqOn || ch.fx.compOn) fxR_[c].process(ch.fx, sr_, inR[c], b, n); else std::memcpy(b, inR[c], size_t(n) * sizeof(float));
                    chainR_[c].process(ch.chain, b, n, ip, op);
                    srcpR_[c] = b;
                } else { fxR_[c].process(ch.fx, sr_, inR[c], bufR_[c].data(), 0); chainR_[c].process(ch.chain, bufR_[c].data(), 0); }
            }
        }
        // M/S FX on linked pairs (left channel's chain holds the setting)
        for (size_t c = 0; c < nc; ++c) {
            const auto& ch = st.channels[c];
            if (!ch.stereoLinked) continue;
            const auto& ms = ch.chain.s[kMidSide];
            if (srcpR_[c]) {   // own right input: no pairing with the next strip
                if (ms.on) {
                    if (srcp_[c] == in[c]) { std::memcpy(buf_[c].data(), in[c], size_t(n) * sizeof(float)); srcp_[c] = buf_[c].data(); }
                    if (srcpR_[c] == inR[c]) { std::memcpy(bufR_[c].data(), inR[c], size_t(n) * sizeof(float)); srcpR_[c] = bufR_[c].data(); }
                    chain_[c].processMidSide(ms, buf_[c].data(), bufR_[c].data(), n);
                    fxIn_[c * kFxKinds + kMidSide].store(1.0f, std::memory_order_relaxed); fxOut_[c * kFxKinds + kMidSide].store(1.0f, std::memory_order_relaxed);
                } else chain_[c].processMidSide(ms, nullptr, nullptr, 0);
                continue;
            }
            if (c + 1 >= nc) continue;
            if (ms.on) {
                for (size_t q : {c, c + 1}) if (srcp_[q] == in[q]) { std::memcpy(buf_[q].data(), in[q], size_t(n) * sizeof(float)); srcp_[q] = buf_[q].data(); }
                chain_[c].processMidSide(ms, buf_[c].data(), buf_[c + 1].data(), n);
                fxIn_[c * kFxKinds + kMidSide].store(1.0f, std::memory_order_relaxed); fxOut_[c * kFxKinds + kMidSide].store(1.0f, std::memory_order_relaxed);
            } else chain_[c].processMidSide(ms, nullptr, nullptr, 0);
            ++c;
        }
        if (postFxMeters_.load(std::memory_order_relaxed)) for (size_t c = 0; c < nc; ++c) {
            const auto& ch = st.channels[c];
            mIn_[c * 2].block(srcp_[c], n, ra, ovrN, tapIn_[c * 2]);
            const float* q = srcpR_[c] ? srcpR_[c] : (ch.stereoLinked && c + 1 < nc) ? srcp_[c + 1] : nullptr;
            if (q) mIn_[c * 2 + 1].block(q, n, ra, ovrN, tapIn_[c * 2 + 1]); else mIn_[c * 2 + 1].silent(tapIn_[c * 2 + 1]);
        }
        // Pass 2: routing. A channel with "stereoLinked" is the left of a pair with the next channel (the right one
        // follows the left one's fader, mute, solo, pan (balance), width and M/S settings).
        int src[kMaxBuses]; for (size_t b = 0; b < nb; ++b) src[b] = wm::mixer::mixSource(st, int(b));   // monitors B, C, ... play the Main mix
        bool folded[kMaxBuses] = {};   // outputs that play a 5.1 sound folded to left and right: six loud channels in two can pass full scale, so the safety limiter stands by
        bool skip = false;
        for (size_t c = 0; c < nc; ++c) {
            if (skip) { skip = false; continue; }
            const auto& ch = st.channels[c];
            const bool ownR = srcpR_[c] != nullptr;
            const bool pair = ch.stereoLinked && (ownR || c + 1 < nc);
            skip = pair && !ownR;
            const bool daw = st.fn.dawMode;
            const bool soloedOut = anySolo && !ch.solo;   // silenced by someone else's solo (in the outputs soloAppliesTo allows)
            float gdb = ch.mute ? -120.0f : ch.gainDb;
            float lin = dbToLin(gdb);
            const float *sl = srcp_[c], *srr = nullptr;
            float pl, pr, sgnL = ch.phaseL ? -1.0f : 1.0f, sgnR = 1.0f;
            if (pair) {
                const float *l0 = srcp_[c], *r0 = ownR ? srcpR_[c] : srcp_[c + 1];
                const float w = std::max(0.0f, std::min(2.0f, ch.width));
                for (int i = 0; i < n; ++i) {
                    float l = l0[i], r = r0[i];
                    if (ch.midSide) { float m = l, sd = r; l = m + sd; r = m - sd; }   // input is Mid/Side: decode to L/R
                    float m = (l + r) * 0.5f, sd = (l - r) * 0.5f * w;
                    wl_[size_t(i)] = m + sd; wr_[size_t(i)] = m - sd;
                }
                sl = wl_.data(); srr = wr_.data();
                pl = ch.pan > 0 ? 1.0f - ch.pan : 1.0f; pr = ch.pan < 0 ? 1.0f + ch.pan : 1.0f;   // balance
                sgnR = ch.phaseR ? -1.0f : 1.0f;
            } else {
                pl = std::cos((ch.pan + 1.0f) * 0.78539816f); pr = std::sin((ch.pan + 1.0f) * 0.78539816f);   // constant power
                sgnR = sgnL;
            }
            if (pflOn && ch.solo) for (int i = 0; i < n; ++i) { pflL_[size_t(i)] += sl[i]; pflR_[size_t(i)] += srr ? srr[i] : sl[i]; }   // pre fader, mono on both sides
            for (size_t b = 0; b < nb; ++b) {
                // 5.1: the centre, sub and surround strips play on their own pair of a 5.1 monitor, with the send of the Main mix, and are folded into left and right everywhere else
                const int part = ch.surround > 1 ? wm::mixer::surroundPart(st, int(b)) : -1;
                const bool rear = ch.surround == 0 && rearCopy_.load(std::memory_order_relaxed) && surroundOut_.load(std::memory_order_relaxed) && !st.fn.dawMode && st.buses[b].followOf >= 0
                    && wm::mixer::surroundPart(st, int(b)) == 2 && wm::mixer::isMonitorBus(st, int(b)) && !rt.routed(int(c), int(b));   // ordinary stereo also plays from the surround speakers, 3 dB lower
                const bool real51 = part >= 0 && pair && surroundOut_.load(std::memory_order_relaxed) && !st.fn.dawMode && wm::mixer::isMonitorBus(st, int(b));
                const int q = real51 || rear ? src[wm::mixer::busReference(st, int(b))] : src[b];
                const bool rtd = rt.routed(int(c), q);
                float sdb = wm::mixer::monitorSendDb(st, int(c), int(b), rtd, rtd ? rt.get(int(c), q) : -120.0f);
                if (soloedOut && wm::mixer::soloAppliesTo(st, q)) sdb = -120.0f;   // talkback, listenback, external input, "Main fed by"
                float send = sdb <= -119.9f ? 0.0f : dbToLin(sdb);
                if (rtd && rt.muted(int(c), q)) send = 0.0f;                       // this route only
                const float inv = rtd && rt.inverted(int(c), q) ? -1.0f : 1.0f;
                const float fl = st.buses[size_t(q)].noTrim ? (ch.mute ? 0.0f : 1.0f) : lin;     // No Trim: the channel fader does not change this mix
                float tl = fl * send * pl * sgnL * inv, tr = fl * send * pr * sgnR * inv;
                float xlr = 0.0f, xrl = 0.0f;   // matrix mono mode: channel left to output right, channel right to output left
                if (rtd && !rt.plain(int(c), q)) {
                    using RM = wm::mixer::RoutingMatrix;
                    if (pair && rt.cross(int(c), q, RM::LR)) xlr = fl * send * pr * sgnL * inv;
                    if (pair && rt.cross(int(c), q, RM::RL)) xrl = fl * send * pl * sgnR * inv;
                    if (!rt.cross(int(c), q, RM::LL)) tl = 0.0f;
                    if (!rt.cross(int(c), q, RM::RR)) tr = 0.0f;
                }
                if (rear) { tl *= 0.70794578f; tr *= 0.70794578f; xlr *= 0.70794578f; xrl *= 0.70794578f; }
                if (real51) { const float on = part == ch.surround - 1 ? 1.0f : 0.0f; tl *= on; tr *= on; xlr = xrl = 0.0f; }
                else if (ch.surround == 2 && pair && !daw) { tl *= 0.70710678f; xlr = tl; tr = xrl = 0.0f; }   // centre to both sides at -3 dB, no sub
                else if (ch.surround == 3 && pair && !daw) { tl *= 0.70710678f; tr *= 0.70710678f; }
                if (ch.surround > 0 && !real51 && (tl != 0.0f || tr != 0.0f || xlr != 0.0f)) folded[b] = true;
                if (daw) { xlr = xrl = 0.0f; const int sd = wm::mixer::dawRoute(st, int(c), q); tl = (sd & 1) ? 1.0f : 0.0f; tr = (sd & 2) ? 1.0f : 0.0f; }   // straight through, 0 dB
                float& gl = cur_[(c * kMaxBuses + b) * 2];
                float& gr = cur_[(c * kMaxBuses + b) * 2 + 1];
                float *ol = out[b * 2], *orr = out[b * 2 + 1];
                for (int i = 0; i < n; ++i) {
                    gl += (tl - gl) * coef_;
                    gr += (tr - gr) * coef_;
                    ol[i] += sl[i] * gl;
                    orr[i] += (srr ? srr[i] : sl[i]) * gr;
                }
                float& glr = curX_[(c * kMaxBuses + b) * 2]; float& grl = curX_[(c * kMaxBuses + b) * 2 + 1];
                if (xlr != 0.0f || xrl != 0.0f || std::fabs(glr) > 1e-7f || std::fabs(grl) > 1e-7f)
                    for (int i = 0; i < n; ++i) { glr += (xlr - glr) * coef_; grl += (xrl - grl) * coef_; orr[i] += sl[i] * glr; ol[i] += (srr ? srr[i] : 0.0f) * grl; }
            }
            if (fxBus >= 0 && !st.fn.muteFx && !daw) {   // FX send (silent while Mute FX is on): goes to the FX return bus (flagged, else the last one), -60 dB = off
                float fs = (ch.fxSendDb > -59.0f && !(soloedOut && wm::mixer::soloAppliesTo(st, fxBus))) ? dbToLin(ch.fxSendDb) : 0.0f;
                float tl = lin * fs * pl * sgnL, tr = lin * fs * pr * sgnR;
                float& gl = curSend_[c * 2]; float& gr = curSend_[c * 2 + 1];
                float *ol = out[size_t(fxBus) * 2], *orr = out[size_t(fxBus) * 2 + 1];
                if (tl != 0.0f || tr != 0.0f || gl != 0.0f || gr != 0.0f)
                    for (int i = 0; i < n; ++i) {
                        gl += (tl - gl) * coef_; gr += (tr - gr) * coef_;
                        ol[i] += sl[i] * gl; orr[i] += (srr ? srr[i] : sl[i]) * gr;
                    }
            }
        }
        // Monitor outputs (speaker sets A, B, C, ...) play one at a time: the selected one, the others are silenced. Phones and Cue stay on.
        int mons[32]; const int crCount = wm::mixer::monitorBusList(st, mons, 32);   // no allocation on the audio thread
        int crActive = crCount > 0 ? mons[0] : -1;
        for (int k = 0; k < crCount; ++k) if (st.buses[size_t(mons[k])].solo) { crActive = mons[k]; break; }
        if (crActive < 0 && noiseLeft_.load(std::memory_order_relaxed) > 0) noiseLeft_.fetch_sub(n);   // no monitor to play it on: the timer still runs out
        // Cue: the cued output's mix (after its own volume) replaces what the Cue/PFL destination plays; PFL does the same with the solo sum
        const int cueDest = wm::mixer::cueDestination(st, crActive);
        const int cued = st.fn.cueBus;
        const bool cueOn = !pflOn && cueDest >= 0 && cued >= 0 && cued < int(nb) && cued != cueDest;
        if (cueOn) {
            const auto& cb = st.buses[size_t(wm::mixer::busReference(st, cued))];
            const float cv = cb.mute ? 0.0f : dbToLin(cb.volumeDb);
            for (int i = 0; i < n; ++i) { cueL_[size_t(i)] = out[size_t(cued) * 2][i] * cv; cueR_[size_t(i)] = out[size_t(cued) * 2 + 1][i] * cv; }
        }
        // Outputs that play a subwoofer are finished last: they get the lows of the monitors after the monitor's volume, mute and dim.
        bool isSub[kMaxBuses] = {}; bool anySub = false;
        for (size_t b = 0; b < nb; ++b) { const auto& bu = st.buses[b]; if (bu.subOn && bu.subBus >= 0 && bu.subBus < int(nb) && bu.subBus != int(b)) { isSub[bu.subBus] = true; anySub = true; } }
        if (anySub) std::fill(subSum_.begin(), subSum_.begin() + n, 0.0f);
        for (int pass = 0; pass < (anySub ? 2 : 1); ++pass) for (size_t b = 0; b < nb; ++b) {
            if (isSub[b] != (pass == 1)) continue;
            const auto& bus = st.buses[b];
            const int ref = wm::mixer::busReference(st, int(b));   // a 5.1 companion (FC/LFE, SL/SR) follows its front pair
            const auto& rbus = st.buses[size_t(ref)];
            bool isMon = false; for (int k = 0; k < crCount; ++k) isMon |= mons[k] == ref;
            const bool silenced = crCount > 1 && isMon && ref != crActive && !isSub[b];
            const float capped = isMon ? std::min(rbus.volumeDb, st.fn.monitorCapDb) : rbus.volumeDb;   // Settings: maximum monitor volume
            float v = (rbus.mute || silenced) ? 0.0f : dbToLin(capped + (rbus.dim ? rbus.dimDb : 0.0f));
            if (int(b) == cueDest && (cueOn || pflOn)) {
                const float* srcL = pflOn ? pflL_.data() : cueL_.data(); const float* srcR = pflOn ? pflR_.data() : cueR_.data();
                std::memcpy(out[b * 2], srcL, size_t(n) * sizeof(float)); std::memcpy(out[b * 2 + 1], srcR, size_t(n) * sizeof(float));
            }
            if (int(b) == crActive && noiseLeft_.load(std::memory_order_relaxed) > 0) {   // test noise on the playing monitor, before its volume
                const float amp = dbToLin(noiseDb_.load(std::memory_order_relaxed)); float *L = out[b * 2], *R = out[b * 2 + 1];
                for (int i = 0; i < n; ++i) { L[i] += pinkL_.next() * amp; R[i] += pinkR_.next() * amp; }
                noiseLeft_.fetch_sub(n);
            }
            if (int(b) == crActive) {   // vector scope: every 4th sample of what the monitors play
                for (int i = 0; i < n; i += 4) { const unsigned w = scopeW_.load(std::memory_order_relaxed); scopeL_[w % kScope].store(out[b * 2][i], std::memory_order_relaxed); scopeR_[w % kScope].store(out[b * 2 + 1][i], std::memory_order_relaxed); scopeW_.store(w + 1, std::memory_order_release); }
            }
            if (int(b) == crActive) loud_.process(out[b * 2], out[b * 2 + 1], n);   // loudness of what the monitors play, before mono and the monitor volume
            if (int(b) == crActive) refTrack.process(out[b * 2], out[b * 2 + 1], n, loud_.integrated.load(std::memory_order_relaxed), sr_);   // reference track instead of the mix (the meters keep measuring the mix)
            if (bus.mono || !bus.stereo) { float   // a mono output plays left and right together
                 *L = out[b * 2], *R = out[b * 2 + 1]; for (int i = 0; i < n; ++i) { float m = 0.5f * (L[i] + R[i]); L[i] = R[i] = m; } }
            if (bus.check > 0) {   // monitor checks: left only, right only, side only, swap
                float *L = out[b * 2], *R = out[b * 2 + 1];
                for (int i = 0; i < n; ++i) {
                    const float l = L[i], r = R[i];
                    switch (bus.check) { case 1: R[i] = l; break; case 2: L[i] = r; break; case 3: L[i] = R[i] = 0.5f * (l - r); break; default: L[i] = r; R[i] = l; break; }
                }
            }
            if (bus.pan != 0.0f) { float *L = out[b * 2], *R = out[b * 2 + 1]; const float gl = bus.pan > 0 ? 1.0f - bus.pan : 1.0f, gr = bus.pan < 0 ? 1.0f + bus.pan : 1.0f; for (int i = 0; i < n; ++i) { L[i] *= gl; R[i] *= gr; } }
            if ((bus.delayOn || bus.reverbOn || bus.chorusOn) && !st.fn.muteFx) {   // Mute FX: no reverb or echo anywhere
                float *L = out[b * 2], *R = out[b * 2 + 1];
                for (int i = 0; i < n; ++i) {
                    float l = L[i], r = R[i];
                    if (bus.chorusOn) cho_[b].process(l, r, bus.chorus);
                    if (bus.delayOn) dly_[b].process(l, r, l, r, bus.delay);
                    if (bus.reverbOn) rev_[b].process(l, r, l, r, bus.reverb);
                    L[i] = l; R[i] = r;
                }
            }
            if (bus.roomEqOn && !isSub[b]) { roomL_[b].process(bus.room, sr_, out[b * 2], out[b * 2], n); roomR_[b].process(bus.room, sr_, out[b * 2 + 1], out[b * 2 + 1], n); }
            {   // volume, speaker trim and polarity, then the safety limiter (stereo linked, instant attack, 50 ms release, -0.3 dBFS)
                const float tl = dbToLin(std::min(12.0f, std::max(-12.0f, rbus.trimDb)));
                const float vl = v * tl * (bus.polL ? -1.0f : 1.0f), vr = v * tl * (bus.polR ? -1.0f : 1.0f);
                float *L = out[b * 2], *R = out[b * 2 + 1];
                for (int i = 0; i < n; ++i) { L[i] *= vl; R[i] *= vr; }
                if (isSub[b]) {   // add the lows of the monitors, at the sub output's own volume
                    for (int i = 0; i < n; ++i) { L[i] += subSum_[size_t(i)] * vl; R[i] += subSum_[size_t(i)] * vr; }
                    if (bus.roomEqOn) { roomL_[b].process(bus.room, sr_, L, L, n); roomR_[b].process(bus.room, sr_, R, R, n); }
                } else if (bus.subOn && bus.subBus >= 0 && bus.subBus < int(nb) && bus.subBus != int(b)) {
                    auto &xl = xL_[b], &xr = xR_[b]; xl.set(sr_, bus.subHz); xr.set(sr_, bus.subHz); const float sg = 0.5f * dbToLin(bus.subDb);
                    for (int i = 0; i < n; ++i) { subSum_[size_t(i)] += (xl.low(L[i]) + xr.low(R[i])) * sg; L[i] = xl.high(L[i]); R[i] = xr.high(R[i]); }
                }
                float g = limGain_[b];
                if (rbus.limiter || folded[b]) {
                    const float rel = 1.0f - std::exp(-1.0f / (0.05f * sr_));
                    for (int i = 0; i < n; ++i) {
                        const float pk = std::max(std::fabs(L[i]), std::fabs(R[i])), t = pk > kLimCeil ? kLimCeil / pk : 1.0f;
                        g = std::min(t, g + (1.0f - g) * rel);
                        L[i] *= g; R[i] *= g;
                    }
                } else g = 1.0f;
                limGain_[b] = g;
            }
            for (size_t k = 0; k < 2; ++k) mOut_[b * 2 + k].block(out[b * 2 + k], n, ra, ovrN, tapOut_[b * 2 + k]);
        }
    }
    // UI thread readers (atomics).
    // Per-FX level before and after (linear peak of the last block); 0 = idle, which is what an Off FX reports.
    float fxInPeak(int c, int kind) const { return fxIn_[size_t(c) * kFxKinds + size_t(kind)].load(std::memory_order_relaxed); }
    float fxOutPeak(int c, int kind) const { return fxOut_[size_t(c) * kFxKinds + size_t(kind)].load(std::memory_order_relaxed); }
    // Mixer load: 0..1 of the time one audio block lasts. Includes every FX.
    float cpuLoad() const { return load_.load(std::memory_order_relaxed); }
    // Vector scope of the playing monitor: the newest `count` points (at most kScope), oldest first.
    static constexpr unsigned kScope = 1024;
    int scope(float* l, float* r, int count) const {
        const unsigned w = scopeW_.load(std::memory_order_acquire), m = std::min(std::min(unsigned(count), kScope), w);
        for (unsigned k = 0; k < m; ++k) { const unsigned q = (w - m + k) % kScope; l[k] = scopeL_[q].load(std::memory_order_relaxed); r[k] = scopeR_[q].load(std::memory_order_relaxed); }
        return int(m);
    }
    float gainReductionDb(int c) const { return gr_[size_t(c)].load(std::memory_order_relaxed); }
    // Meters. side 0 = left or mono, 1 = right of a stereo strip (-120 dB on a mono strip). Output o = bus * 2 + side.
    float inputPeakDb(int c, int side = 0) const { return toDb(tapIn_[size_t(c) * 2 + size_t(side)].peak.load(std::memory_order_relaxed)); }
    float inputRmsDb(int c, int side = 0) const { return msToDb(tapIn_[size_t(c) * 2 + size_t(side)].ms.load(std::memory_order_relaxed)); }
    float outputPeakDb(int o) const { return toDb(tapOut_[size_t(o)].peak.load(std::memory_order_relaxed)); }
    float outputRmsDb(int o) const { return msToDb(tapOut_[size_t(o)].ms.load(std::memory_order_relaxed)); }
    // Overs (OVR) counted since the last call; the UI takes them and holds the OVR light.
    int takeInputOvers(int c, int side = 0) { return tapIn_[size_t(c) * 2 + size_t(side)].overs.exchange(0, std::memory_order_relaxed); }
    int takeOutputOvers(int o) { return tapOut_[size_t(o)].overs.exchange(0, std::memory_order_relaxed); }
    // Loudness (LUFS), true peak and correlation of the playing monitor, before its volume. UI thread: read the atomics, set resetRequest.
    LoudnessMeter& loudness() { return loud_; }
    RefPlayer refTrack;   // reference track for A/B listening on the playing monitor
    // Preferences, "Full scale samples for OVR": consecutive samples at or above 0 dBFS that make an over (1 to 10).
    void setOverSamples(int k) { ovrSamples_.store(k < 1 ? 1 : k > 10 ? 10 : k, std::memory_order_relaxed); }

    // Channel meters before (false) or after (true) the channel's own EQ, dynamics and effects.
    void setPostFxMeters(bool on) { postFxMeters_.store(on, std::memory_order_relaxed); }
    bool postFxMeters() const { return postFxMeters_.load(std::memory_order_relaxed); }

    // True while the 5.1 monitor really has six channels behind it; otherwise it is played as stereo.
    void setSurroundOut(bool on) { surroundOut_.store(on, std::memory_order_relaxed); }
    bool surroundOut() const { return surroundOut_.load(std::memory_order_relaxed); }
    void setRearCopy(bool on) { rearCopy_.store(on, std::memory_order_relaxed); }   // stereo on a 5.1 monitor also from the surround speakers
private:
    std::atomic<bool> postFxMeters_{false}, surroundOut_{false}, rearCopy_{true};
    static float toDb(float v) { return v < 1e-6f ? -120.0f : 20.0f * std::log10(v); }
    mixer::Mixer& mx_;
    mixer::RoutingMatrix& rt_;
    TripleBuffer<Snap> snaps_;
    float coef_ = 0.01f, sr_ = 48000.0f;
    int maxFrames_ = 4096;
    size_t nc_ = 0, nb_ = 0;   // counts the DSP state is currently valid for (audio thread only)
    std::vector<float> cur_, curX_, curSend_, wl_, wr_;
    std::vector<const float*> srcp_, mapPtrs_;
    std::vector<float> zero_; std::vector<std::vector<float>> feedBuf_;
    std::vector<ChannelFx> fx_, fxR_;
    std::vector<const float*> srcpR_, mapR_;
    std::vector<std::vector<float>> bufR_, feedBufR_;
    std::vector<ChannelChain> chainR_;
    std::vector<ChannelChain> chain_;
    std::unique_ptr<std::atomic<float>[]> fxIn_, fxOut_;
    std::atomic<long long> noiseLeft_{0}; std::atomic<float> noiseDb_{-20.0f}; PinkNoise pinkL_{22222}, pinkR_{777};   // monitor test noise
    std::vector<StereoChorus> cho_;
    std::vector<ReverbUnit> rev_;
    std::vector<ShimmerDelay> dly_;
    std::vector<std::vector<float>> buf_;
    std::unique_ptr<std::atomic<float>[]> gr_;
    std::unique_ptr<MeterTap[]> tapIn_, tapOut_;   // [channel * 2 + side], [bus * 2 + side]
    std::vector<LevelMeter> mIn_, mOut_;
    std::atomic<int> ovrSamples_{3};
    LoudnessMeter loud_;
    std::vector<float> pflL_, pflR_, cueL_, cueR_;
    static constexpr float kLimCeil = 0.96605088f;   // -0.3 dBFS
    std::vector<ChannelFx> roomL_, roomR_; std::vector<Crossover> xL_, xR_; std::vector<float> subSum_;   // room EQ and subwoofer crossover per output
    std::atomic<float> load_{0.0f}, scopeL_[kScope] = {}, scopeR_[kScope] = {}; std::atomic<unsigned> scopeW_{0};
    float limGain_[kMaxBuses] = {};   // PFL sum and the cued output, for the Cue/PFL destination
};

}  // namespace wm::engine
