// PipeWire adapter: exposes the engine as ONE filter node with mono inputs and stereo bus outputs.
// PipeGraph connects its ports to the interface and to the WhiskerMix devices.
#include <algorithm>
#include <chrono>
#include <cstring>
#include <pipewire/pipewire.h>
#include <pipewire/filter.h>
#include <spa/param/audio/format-utils.h>
#include <atomic>
#include <string>
#include <vector>
#include "PipeWireMixer.h"

namespace wm::pw {

struct Port { void* data; };

struct PipeWireMixer::Impl {
    engine::AudioEngine* eng = nullptr;
    pw_main_loop* loop = nullptr;
    pw_filter* filter = nullptr;
    // Fixed capacity: the process callback reads these while the main loop may add ports.
    Port* in[engine::kMaxChannels] = {};
    Port* inR[engine::kMaxChannels] = {};      // right-side port of each strip (used when the strip is stereo)
    Port* out[engine::kMaxBuses * 2] = {};
    const float* inBuf[engine::kMaxChannels] = {};
    const float* inBufR[engine::kMaxChannels] = {};
    float* outBuf[engine::kMaxBuses * 2] = {};
    std::atomic<int> nIn{0}, nOut{0};
    std::atomic<bool> connected{false};   // true only after the filter is connected to PipeWire; ports can be added only then
    std::string pendingName;
    bool pendingIsBus = false;
    Port* hw[4] = {};                                       // direct outputs, see setDirect()
    std::atomic<int> direct[4] = {{-1}, {-1}, {-1}, {-1}};   // strip * 2 + side
    std::atomic<float> soft[engine::kMaxChannels] = {};
    std::atomic<bool> directOn{false}; float ramp = 0.0f, softNow[engine::kMaxChannels] = {};
    std::atomic<int> rate{0}, quantum{0}, gaps{0}; std::atomic<long long> lastGap{0};   // lastGap: seconds since 1970
    std::chrono::steady_clock::time_point prev{}; double prevLen = 0.0;
};

static constexpr int kMaxQuantum = 8192;
static float gSilence[kMaxQuantum] = {};
static float gSink[engine::kMaxBuses * 2][kMaxQuantum];   // one each: outputs that nothing is connected to must not share a buffer, or a mono output plays what its neighbour left there

static void onProcess(void* ud, spa_io_position* pos) {
    auto* s = static_cast<PipeWireMixer::Impl*>(ud);
    uint32_t n = pos->clock.duration;
    {   // was the sound late? The next block has to come within the length of the last one, plus some slack. Longer pauses are the system going idle.
        const auto now = std::chrono::steady_clock::now(); const double dt = std::chrono::duration<double>(now - s->prev).count();
        if (s->prevLen > 0.0 && dt > s->prevLen * 2.0 + 0.005 && dt < 4.0) { s->gaps.fetch_add(1, std::memory_order_relaxed); s->lastGap.store(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(), std::memory_order_relaxed); }
        s->prev = now; s->prevLen = pos->clock.rate.denom > 0 ? double(n) / double(pos->clock.rate.denom) : 0.0;
    }
    int ni = s->nIn.load(std::memory_order_acquire), no = s->nOut.load(std::memory_order_acquire);
    if (n > uint32_t(kMaxQuantum)) {   // a block larger than we prepared for: play silence instead of leaving old data in the buffers
        for (int o = 0; o < no; ++o) if (auto* b = static_cast<float*>(pw_filter_get_dsp_buffer(s->out[o], n))) std::memset(b, 0, size_t(n) * sizeof(float));
        return;
    }
    for (int i = 0; i < ni; ++i) {
        auto* b = static_cast<float*>(pw_filter_get_dsp_buffer(s->in[i], n));
        s->inBuf[i] = b ? b : gSilence;                       // unlinked input = silence
        auto* r = s->inR[i] ? static_cast<float*>(pw_filter_get_dsp_buffer(s->inR[i], n)) : nullptr;
        s->inBufR[i] = r ? r : gSilence;                      // a stereo strip with nothing on its right port: silence, never the next strip
    }
    for (int i = ni; i < int(engine::kMaxChannels); ++i) { s->inBuf[i] = gSilence; s->inBufR[i] = gSilence; }
    for (int o = 0; o < no; ++o) {
        auto* b = static_cast<float*>(pw_filter_get_dsp_buffer(s->out[o], n));
        s->outBuf[o] = b ? b : gSink[o];
    }
    for (int o = no; o < int(engine::kMaxBuses) * 2; ++o) s->outBuf[o] = gSink[o];
    if (const int r = int(pos->clock.rate.denom); r > 0 && r != s->rate.load(std::memory_order_relaxed)) { s->rate.store(r, std::memory_order_relaxed); s->eng->setSampleRate(float(r)); }
    s->quantum.store(int(n), std::memory_order_relaxed);
    s->eng->processStereo(s->inBuf, s->inBufR, s->outBuf, int(n));
    // Direct outputs: fade in over two seconds, so a first try on real speakers never starts with a bang; off is immediate.
    const bool on = s->directOn.load(std::memory_order_relaxed); const float step = 1.0f / (2.0f * float(std::max(1, s->rate.load(std::memory_order_relaxed)))), r0 = on ? s->ramp : 0.0f;
    for (int k = 0; k < 4; ++k) {
        auto* o = static_cast<float*>(pw_filter_get_dsp_buffer(s->hw[k], n)); if (!o) continue;
        std::memset(o, 0, size_t(n) * sizeof(float)); if (!on) continue;
        const int d = s->direct[k].load(std::memory_order_relaxed);
        if (const float* p = d >= 0 ? s->eng->stripPreFader(d / 2, d % 2 != 0) : nullptr) for (uint32_t i = 0; i < n; ++i) o[i] = p[i];
        if (k < 2) for (int c = 0; c < ni; ++c) {   // strips without a Digiface channel (DISCORD) ride along on the first pair, with their own fader
            const float g = s->soft[c].load(std::memory_order_relaxed); if (g == 0.0f && s->softNow[c] == 0.0f) continue;
            const float* p = s->eng->stripPreFader(c, k == 1); if (!p) p = s->eng->stripPreFader(c, false);
            const float a = s->softNow[c], inc = (g - a) / float(n); if (p) for (uint32_t i = 0; i < n; ++i) o[i] += p[i] * (a + inc * float(i));
        }
        for (uint32_t i = 0; i < n; ++i) o[i] *= std::min(1.0f, r0 + step * float(i));
    }
    for (int c = 0; c < ni; ++c) s->softNow[c] = s->soft[c].load(std::memory_order_relaxed);
    s->ramp = on ? std::min(1.0f, r0 + step * float(n)) : 0.0f;
}

static const pw_filter_events kEvents = []{
    pw_filter_events e{}; e.version = PW_VERSION_FILTER_EVENTS; e.process = onProcess; return e; }();

static Port* addPort(PipeWireMixer::Impl* d, enum spa_direction dir, const std::string& name, const char* chan) {
    return static_cast<Port*>(pw_filter_add_port(d->filter, dir, PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(Port),
        pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_PORT_NAME, name.c_str(),
                          PW_KEY_AUDIO_CHANNEL, chan, nullptr), nullptr, 0));
}
static void addInputNow(PipeWireMixer::Impl* d, const std::string& name) {
    int i = d->nIn.load();
    if (i >= int(engine::kMaxChannels)) return;
    d->in[i] = addPort(d, PW_DIRECTION_INPUT, name, "UNKNOWN");            // left side, or the whole signal of a mono strip (same name as before)
    d->inR[i] = addPort(d, PW_DIRECTION_INPUT, name + " R", "UNKNOWN");    // right side, used when the strip is stereo
    d->nIn.store(i + 1, std::memory_order_release);
}
static void addBusNow(PipeWireMixer::Impl* d, const std::string& name) {
    int o = d->nOut.load();
    if (o + 2 > int(engine::kMaxBuses) * 2) return;
    d->out[o] = addPort(d, PW_DIRECTION_OUTPUT, name + " L", "FL");
    d->out[o + 1] = addPort(d, PW_DIRECTION_OUTPUT, name + " R", "FR");
    d->nOut.store(o + 2, std::memory_order_release);
}

PipeWireMixer::PipeWireMixer() : d_(new Impl) {}
PipeWireMixer::~PipeWireMixer() { stop(); delete d_; }

bool PipeWireMixer::start(engine::AudioEngine& eng, const std::vector<std::string>& inNames,
                          const std::vector<std::string>& busNames, const std::string& nodeName) {
    d_->eng = &eng;
    eng.prepare(kMaxQuantum);   // allocate here, never in the process callback
    pw_init(nullptr, nullptr);
    d_->loop = pw_main_loop_new(nullptr);
    auto* props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Filter", PW_KEY_MEDIA_ROLE, "DSP",
        PW_KEY_NODE_NAME, "whiskermix", PW_KEY_NODE_DESCRIPTION, nodeName.c_str(), nullptr);
    d_->filter = pw_filter_new_simple(pw_main_loop_get_loop(d_->loop), "whiskermix", props, &kEvents, d_);
    if (!d_->filter) return false;
    for (int k = 0; k < 4; ++k) d_->hw[k] = addPort(d_, PW_DIRECTION_OUTPUT, "HW " + std::to_string(k + 1), "UNKNOWN");
    for (auto& n : inNames) addInputNow(d_, n);
    for (auto& n : busNames) addBusNow(d_, n);
    const bool ok = pw_filter_connect(d_->filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) >= 0;
    d_->connected.store(ok);
    return ok;
}

// Add a port while running. Must run on the PipeWire main loop thread, so it is queued with pw_loop_invoke.
static int invokeAdd(spa_loop*, bool, uint32_t, const void*, size_t, void* ud) {
    auto* d = static_cast<PipeWireMixer::Impl*>(ud);
    d->pendingIsBus ? addBusNow(d, d->pendingName) : addInputNow(d, d->pendingName);
    return 0;
}
void PipeWireMixer::addInput(const std::string& name) {
    if (!d_->loop || !d_->filter || !d_->connected.load()) return;   // no PipeWire connection: nothing to add a port to (adding one would crash)
    d_->pendingName = name; d_->pendingIsBus = false;
    pw_loop_invoke(pw_main_loop_get_loop(d_->loop), invokeAdd, 0, nullptr, 0, true, d_);
}
void PipeWireMixer::addBus(const std::string& name) {
    if (!d_->loop || !d_->filter || !d_->connected.load()) return;   // no PipeWire connection: nothing to add a port to (adding one would crash)
    d_->pendingName = name; d_->pendingIsBus = true;
    pw_loop_invoke(pw_main_loop_get_loop(d_->loop), invokeAdd, 0, nullptr, 0, true, d_);
}

void PipeWireMixer::setDirect(bool on, const int (&strip)[4], const std::vector<float>& softGain) {
    for (int k = 0; k < 4; ++k) d_->direct[k].store(strip[k], std::memory_order_relaxed);
    for (size_t c = 0; c < engine::kMaxChannels; ++c) d_->soft[c].store(c < softGain.size() ? softGain[c] : 0.0f, std::memory_order_relaxed);
    d_->directOn.store(on, std::memory_order_relaxed);
}
int PipeWireMixer::gaps() const { return d_->gaps.load(std::memory_order_relaxed); }
long long PipeWireMixer::lastGap() const { return d_->lastGap.load(std::memory_order_relaxed); }
int PipeWireMixer::rate() const { return d_->rate.load(std::memory_order_relaxed); }
int PipeWireMixer::quantum() const { return d_->quantum.load(std::memory_order_relaxed); }
void PipeWireMixer::run() { pw_main_loop_run(d_->loop); }          // blocks; call from a worker thread
void PipeWireMixer::quit() { if (d_->loop) pw_main_loop_quit(d_->loop); }
void PipeWireMixer::stop() {
    d_->connected.store(false);
    if (d_->filter) { pw_filter_destroy(d_->filter); d_->filter = nullptr; }
    if (d_->loop) { pw_main_loop_destroy(d_->loop); d_->loop = nullptr; }
}

}  // namespace wm::pw
