#include "PipeGraph.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <pipewire/extensions/metadata.h>
#include <pipewire/pipewire.h>
#include <spa/param/param.h>
#include <spa/param/profile.h>
#include <spa/pod/builder.h>
#include <spa/pod/parser.h>
#include <spa/utils/result.h>

namespace wm::pw {
namespace {
struct Node { std::string name, desc, cls; uint32_t device = 0; };
struct Port { uint32_t node = 0; int index = 0; bool out = false; std::string name, channel; };
struct Virtual { const char *name, *desc, *cls; };
const Virtual kVirtual[] = {{"whiskermix-computer", "WhiskerMix Computer", "Audio/Sink"}, {"whiskermix-computer-2", "WhiskerMix 3/4", "Audio/Sink"}, {"whiskermix-chat", "WhiskerMix Chat", "Audio/Sink"},
                            {"whiskermix-stream", "WhiskerMix Stream", "Audio/Source/Virtual"}, {"whiskermix-mic", "WhiskerMix Mic", "Audio/Source/Virtual"}};
const char* kComputer = "whiskermix-computer";
bool ours(const std::string& n) { return n.compare(0, 10, "whiskermix") == 0; }
std::string get(const spa_dict* d, const char* k) { const char* v = d ? spa_dict_lookup(d, k) : nullptr; return v ? v : ""; }
}  // namespace

struct PipeGraph::Impl {
    pw_thread_loop* loop = nullptr; pw_context* ctx = nullptr; pw_core* core = nullptr; pw_registry* reg = nullptr;
    spa_hook coreHook{}, regHook{}; spa_source* event = nullptr; bool synced = false, closing = false; int seq = 0;
    std::map<uint32_t, Node> nodes; std::map<uint32_t, Port> ports; std::map<uint32_t, Link> links;
    struct Obj { Impl* o = nullptr; pw_proxy* proxy = nullptr; spa_hook hook{}; bool dead = false; Link link{}; };
    std::map<Link, std::unique_ptr<Obj>> mine; std::map<Link, int> failed; std::map<std::string, std::unique_ptr<Obj>> made;
    struct Dev { Impl* o = nullptr; uint32_t id = 0; pw_device* proxy = nullptr; spa_hook hook{}; int pro = -1; std::string current; bool asked = false; };
    std::map<uint32_t, std::unique_ptr<Dev>> devs;
    struct Meta { Impl* o = nullptr; uint32_t id = 0; pw_metadata* proxy = nullptr; spa_hook hook{}; bool isDefault = false; };
    std::unique_ptr<Meta> defaults, settings;
    std::string configured, current, before; bool taken = false, wasTake = false, haveBefore = false; int setQ = 0, setR = 0;
    struct Caught { int channel = 0, tries = 0; bool letGo = false; };   // program port -> the interface channel it was made for
    std::map<uint32_t, Caught> caught; std::map<uint32_t, int64_t> dropped; std::atomic<bool> dropping{false};   // direct connections being taken away, since when
    Config cfg; mutable std::mutex m; Status st;

    void poke() { if (loop && event) pw_loop_signal_event(pw_thread_loop_get_loop(loop), event); }
    // ---- events
    static void onProxyRemoved(void* u) { auto* b = static_cast<Obj*>(u); b->dead = true; b->o->poke(); }
    static void onProxyError(void* u, int, int, const char*) { auto* b = static_cast<Obj*>(u); b->dead = true; if (b->link.first) ++b->o->failed[b->link]; b->o->poke(); }
    static int onMeta(void* u, uint32_t, const char* key, const char*, const char* value) {
        auto* x = static_cast<Meta*>(u); if (!x->isDefault) return 0;
        const std::string v = value ? nameInJson(value) : "";
        if (!key || !std::strcmp(key, "default.configured.audio.sink")) x->o->configured = v;
        if (!key || !std::strcmp(key, "default.audio.sink")) x->o->current = v;
        x->o->poke(); return 0;
    }
    static void onDevInfo(void* u, const pw_device_info* i) {
        auto* x = static_cast<Dev*>(u);
        if (i->change_mask & PW_DEVICE_CHANGE_MASK_PARAMS) for (uint32_t k = 0; k < i->n_params; ++k)
            if ((i->params[k].id == SPA_PARAM_EnumProfile || i->params[k].id == SPA_PARAM_Profile) && (i->params[k].flags & SPA_PARAM_INFO_READ)) pw_device_enum_params(x->proxy, 0, i->params[k].id, 0, UINT32_MAX, nullptr);
    }
    static void onDevParam(void* u, int, uint32_t id, uint32_t, uint32_t, const spa_pod* p) {
        auto* x = static_cast<Dev*>(u); int index = -1; const char* name = nullptr;
        if (!p || spa_pod_parse_object(p, SPA_TYPE_OBJECT_ParamProfile, nullptr, SPA_PARAM_PROFILE_index, SPA_POD_Int(&index), SPA_PARAM_PROFILE_name, SPA_POD_String(&name)) < 0) return;
        const std::string n = name ? name : "";
        if (id == SPA_PARAM_EnumProfile && n == "pro-audio") x->pro = index;
        if (id == SPA_PARAM_Profile) x->current = n;
        if (x->pro >= 0 && !x->current.empty() && x->current != "pro-audio" && !x->asked) {   // once per connection: a profile you choose afterwards stays
            x->asked = true; uint8_t buf[256]; spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof buf);
            auto* pod = static_cast<spa_pod*>(spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamProfile, SPA_PARAM_Profile, SPA_PARAM_PROFILE_index, SPA_POD_Int(x->pro), SPA_PARAM_PROFILE_save, SPA_POD_Bool(true)));
            pw_device_set_param(x->proxy, SPA_PARAM_Profile, 0, pod);
        }
    }
    static void onGlobal(void* u, uint32_t id, uint32_t, const char* type, uint32_t, const spa_dict* pr) {
        auto* o = static_cast<Impl*>(u);
        if (!std::strcmp(type, PW_TYPE_INTERFACE_Node)) {
            Node n; n.name = get(pr, PW_KEY_NODE_NAME); n.desc = get(pr, PW_KEY_NODE_DESCRIPTION); if (n.desc.empty()) n.desc = get(pr, PW_KEY_NODE_NICK); if (n.desc.empty()) n.desc = n.name;
            n.cls = get(pr, PW_KEY_MEDIA_CLASS); n.device = uint32_t(std::atoi(get(pr, PW_KEY_DEVICE_ID).c_str())); o->nodes[id] = n;
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Port)) {
            Port p; p.node = uint32_t(std::atoi(get(pr, PW_KEY_NODE_ID).c_str())); p.index = std::atoi(get(pr, PW_KEY_PORT_ID).c_str()); p.out = get(pr, PW_KEY_PORT_DIRECTION) == "out";
            p.name = get(pr, PW_KEY_PORT_NAME); p.channel = get(pr, PW_KEY_AUDIO_CHANNEL);
            if (get(pr, PW_KEY_FORMAT_DSP).find("audio") == std::string::npos) return;   // MIDI and video ports
            o->ports[id] = p;
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Link)) {
            o->links[id] = {uint32_t(std::atoi(get(pr, PW_KEY_LINK_OUTPUT_PORT).c_str())), uint32_t(std::atoi(get(pr, PW_KEY_LINK_INPUT_PORT).c_str()))};
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Device)) {
            if (!hasText(get(pr, PW_KEY_DEVICE_NAME) + get(pr, PW_KEY_DEVICE_DESCRIPTION) + get(pr, PW_KEY_DEVICE_NICK), "digiface")) return;
            static const pw_device_events ev = []{ pw_device_events e{}; e.version = PW_VERSION_DEVICE_EVENTS; e.info = onDevInfo; e.param = onDevParam; return e; }();
            auto x = std::make_unique<Dev>(); x->o = o; x->id = id; x->proxy = static_cast<pw_device*>(pw_registry_bind(o->reg, id, type, PW_VERSION_DEVICE, 0));
            if (!x->proxy) return;
            pw_device_add_listener(x->proxy, &x->hook, &ev, x.get()); o->devs[id] = std::move(x);
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Metadata)) {
            const auto n = get(pr, PW_KEY_METADATA_NAME); if (n != "default" && n != "settings") return;
            static const pw_metadata_events ev = []{ pw_metadata_events e{}; e.version = PW_VERSION_METADATA_EVENTS; e.property = onMeta; return e; }();
            auto x = std::make_unique<Meta>(); x->o = o; x->id = id; x->isDefault = n == "default"; x->proxy = static_cast<pw_metadata*>(pw_registry_bind(o->reg, id, type, PW_VERSION_METADATA, 0));
            if (!x->proxy) return;
            pw_metadata_add_listener(x->proxy, &x->hook, &ev, x.get()); (x->isDefault ? o->defaults : o->settings) = std::move(x);
        } else return;
        o->poke();
    }
    static void onGone(void* u, uint32_t id) {
        auto* o = static_cast<Impl*>(u); o->nodes.erase(id); o->ports.erase(id); o->links.erase(id); o->dropped.erase(id);
        auto d = o->devs.find(id); if (d != o->devs.end()) { spa_hook_remove(&d->second->hook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>(d->second->proxy)); o->devs.erase(d); }
        for (auto* x : {&o->defaults, &o->settings}) if (*x && (*x)->id == id) { spa_hook_remove(&(*x)->hook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>((*x)->proxy)); if ((*x)->isDefault) { o->taken = false; } x->reset(); }
        o->poke();
    }
    static void onDone(void* u, uint32_t id, int s) { auto* o = static_cast<Impl*>(u); if (id == PW_ID_CORE && s == o->seq) { o->synced = true; pw_thread_loop_signal(o->loop, false); o->poke(); } }
    static void onCoreError(void* u, uint32_t id, int, int res, const char* msg) { std::fprintf(stderr, "whiskermix: PipeWire: %s (%s)\n", msg, spa_strerror(res)); auto* o = static_cast<Impl*>(u); if (id == PW_ID_CORE && res == -EPIPE) { std::lock_guard<std::mutex> g(o->m); o->st = Status{}; } }
    static void onEvent(void* u, uint64_t) { static_cast<Impl*>(u)->reconcile(); }

    // ---- work
    std::unique_ptr<Obj> create(const char* factory, const char* type, uint32_t version, pw_properties* pr) {
        static const pw_proxy_events ev = []{ pw_proxy_events e{}; e.version = PW_VERSION_PROXY_EVENTS; e.removed = onProxyRemoved; e.error = onProxyError; return e; }();
        auto b = std::make_unique<Obj>(); b->o = this; b->proxy = static_cast<pw_proxy*>(pw_core_create_object(core, factory, type, version, &pr->dict, 0)); pw_properties_free(pr);
        if (!b->proxy) return nullptr;
        pw_proxy_add_listener(b->proxy, &b->hook, &ev, b.get()); return b;
    }
    static void drop(std::unique_ptr<Obj>& b) { if (b && b->proxy) { spa_hook_remove(&b->hook); pw_proxy_destroy(b->proxy); } b.reset(); }
    uint32_t nodeId(const std::string& name) const { for (auto& n : nodes) if (n.second.name == name) return n.first; return 0; }
    // Ports of a node in one direction, in channel order.
    std::vector<unsigned> list(uint32_t node, bool out, const char* prefix = nullptr, bool not_ = false) const {
        std::vector<std::pair<int, unsigned>> v; if (!node) return {};
        for (auto& p : ports) if (p.second.node == node && p.second.out == out && (!prefix || (p.second.name.compare(0, std::strlen(prefix), prefix) == 0) != not_)) v.push_back({p.second.index, p.first});
        std::sort(v.begin(), v.end()); std::vector<unsigned> r; for (auto& x : v) r.push_back(x.second); return r;
    }
    unsigned channel(uint32_t node, bool out, const char* ch) const { for (auto& p : ports) if (p.second.node == node && p.second.out == out && p.second.channel == ch) return p.first; return 0; }
    void setMeta(Meta* x, const char* key, const char* type, const std::string& v) { if (x) pw_metadata_set_property(x->proxy, 0, key, v.empty() ? nullptr : type, v.empty() ? nullptr : v.c_str()); }

    // ---- programs that play straight to the interface (a DAW with the Digiface as its device)
    // A caught program is never put back on the direct way by us, not even when WhiskerMix closes: the speakers would jump to full level.
    // It stays silent until it opens its sound device again. Only channels 1 and 2, the speakers: every other channel may be wired to a machine on purpose (an effect unit, a synth) and stays direct.
    std::set<Link> planCatch(uint32_t dev, uint32_t mix, const Ports& p, const Config& c) {
        std::set<Link> r; const bool on = c.catchDirect && !c.hardwareMix && dev && mix && p.devIn.size() >= 2;
        for (auto it = caught.begin(); it != caught.end();) if (!ports.count(it->first)) it = caught.erase(it); else ++it;
        if (!on) { caught.clear(); return r; }
        unsigned to[2] = {0, 0};
        for (int s = 0; s < int(c.strips.size()); ++s) { const auto& d = c.strips[size_t(s)]; if (!d.playback || d.hw < 0 || d.hw > 1 || s * 2 + 1 >= int(p.stripIn.size())) continue; to[d.hw] = p.stripIn[size_t(s * 2)]; if (d.stereo && d.hw == 0) to[1] = p.stripIn[size_t(s * 2 + 1)]; }
        for (auto& l : links) for (int k = 0; k < 2; ++k) if (to[k] && l.second.second == p.devIn[size_t(k)]) {
            const auto o = ports.find(l.second.first); if (o == ports.end() || o->second.node == mix) continue;
            const auto n = nodes.find(o->second.node); if (n == nodes.end() || ours(n->second.name) || n->second.device) continue;   // our own devices and other sound cards
            caught.insert({l.second.first, {k, 0, false}});
        }
        for (auto& x : caught) if (!x.second.letGo && to[x.second.channel]) r.insert({x.first, to[x.second.channel]});
        return r;
    }
    // Once the way through the mixer is there, the direct one goes. If the system keeps putting the direct one back, it wins: never both at once.
    int finishCatch(const std::set<Link>& detour, const Ports& p) {
        std::set<Link> there; for (auto& l : links) there.insert(l.second);
        int n = 0;
        for (auto& x : caught) {
            if (x.second.letGo) continue;
            bool through = false; for (auto& l : detour) through = through || (l.first == x.first && there.count(l));
            if (!through) continue;
            ++n;
            for (auto& l : links) if (l.second.first == x.first && x.second.channel < int(p.devIn.size()) && l.second.second == p.devIn[size_t(x.second.channel)]) {
                const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                const auto was = dropped.find(l.first); if (was != dropped.end() && now - was->second < 1500) continue;
                if (was != dropped.end() || ++x.second.tries > 3) { x.second.letGo = true; std::fprintf(stderr, "whiskermix: a program insists on its direct connection, left as it is\n"); poke(); break; }
                dropped[l.first] = now; pw_registry_destroy(reg, l.first);
            }
        }
        dropping = !dropped.empty(); return n;
    }

    void reconcile() {
        if (!synced || !core || closing) return;
        Config c; { std::lock_guard<std::mutex> g(m); c = cfg; }
        for (auto it = mine.begin(); it != mine.end();) if (it->second->dead) { drop(it->second); it = mine.erase(it); } else ++it;
        for (auto it = made.begin(); it != made.end();) if (it->second->dead) { drop(it->second); it = made.erase(it); } else ++it;
        // 1. the devices other programs see (kept if a config file already made them)
        for (const auto& v : kVirtual) if (!made.count(v.name) && !nodeId(v.name)) {
            auto b = create("adapter", PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, pw_properties_new("factory.name", "support.null-audio-sink", PW_KEY_NODE_NAME, v.name, PW_KEY_NODE_DESCRIPTION, v.desc, PW_KEY_MEDIA_CLASS, v.cls,
                "audio.position", "FL,FR", "monitor.channel-volumes", "true", PW_KEY_OBJECT_LINGER, "false", nullptr));
            if (b) made[v.name] = std::move(b);
        }
        // 2. the interface
        uint32_t dev = 0; bool chosen = false; Status s; s.running = true;
        for (auto& n : nodes) if (n.second.cls == "Audio/Sink" && !ours(n.second.name)) s.devices.push_back({n.second.name, n.second.desc});
        if (!c.device.empty()) { dev = nodeId(c.device); chosen = dev != 0; }
        if (!dev) for (auto& n : nodes) if (n.second.cls == "Audio/Sink" && !ours(n.second.name) && hasText(n.second.name + n.second.desc, "digiface")) { dev = n.first; break; }
        const bool digi = dev && hasText(nodes[dev].name + nodes[dev].desc, "digiface");
        if (!dev) for (const auto& w : {before, configured, current}) if (!w.empty() && !ours(w)) { dev = nodeId(w); if (dev) break; }
        if (!dev) for (auto& n : nodes) if (n.second.cls == "Audio/Sink" && !ours(n.second.name) && n.second.device) { dev = n.first; break; }
        Ports p; const uint32_t mix = nodeId("whiskermix");
        p.stripIn = list(mix, false); p.busOut = list(mix, true, "HW ", true); p.direct = list(mix, true, "HW ");
        if (dev) {
            const auto& d = nodes[dev]; s.deviceFound = true; s.digiface = digi; s.device = d.desc; s.nodeName = d.name; p.devIn = list(dev, false);
            for (auto& n : nodes) if (d.device && n.second.device == d.device && n.second.cls == "Audio/Source") { p.devOut = list(n.first, true); break; }
            s.channelsOut = int(p.devIn.size()); s.channelsIn = int(p.devOut.size());
        }
        auto mon = [&](const char* n) { const auto id = nodeId(n); return std::vector<unsigned>{channel(id, true, "FL"), channel(id, true, "FR")}; };
        auto rec = [&](const char* n) { const auto id = nodeId(n); return std::vector<unsigned>{channel(id, false, "FL"), channel(id, false, "FR")}; };
        p.computer = mon(kVirtual[0].name); p.computer2 = mon(kVirtual[1].name); p.chat = mon(kVirtual[2].name); p.stream = rec(kVirtual[3].name); p.mic = rec(kVirtual[4].name);
        for (auto& n : nodes) if (n.second.cls == "Audio/Sink" && n.first != dev && hasText(n.second.name, "hdmi")) {
            s.hdmi = true;
            for (const char* ch : {"FL", "FR", "FC", "LFE"}) p.hdmi.push_back(channel(n.first, false, ch));
            const unsigned sl = channel(n.first, false, "SL"); p.hdmi.push_back(sl ? sl : channel(n.first, false, "RL")); const unsigned sr = channel(n.first, false, "SR"); p.hdmi.push_back(sr ? sr : channel(n.first, false, "RR")); break;
        }
        // 3. connections: the microphone of an interface nobody chose stays closed
        auto want = planLinks(c.strips, c.buses, p, digi, digi || chosen, c.hardwareMix && digi);
        const auto detour = planCatch(dev, mix, p, c);   // a program on the interface's own channels 1 and 2: through the first playback strip
        for (const auto& l : detour) want.insert(l);
        std::set<Link> have; for (auto& l : links) have.insert(l.second);
        for (auto it = mine.begin(); it != mine.end();) if (!want.count(it->first)) { drop(it->second); it = mine.erase(it); } else ++it;
        for (const auto& l : want) {
            if (mine.count(l) || have.count(l)) { ++s.links; continue; }
            ++s.missing; if (failed[l] > 4) continue;
            char a[16], b[16]; std::snprintf(a, sizeof a, "%u", l.first); std::snprintf(b, sizeof b, "%u", l.second);
            auto x = create("link-factory", PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, pw_properties_new(PW_KEY_LINK_OUTPUT_PORT, a, PW_KEY_LINK_INPUT_PORT, b, PW_KEY_OBJECT_LINGER, "false", nullptr));
            if (x) { x->link = l; mine[l] = std::move(x); ++s.links; --s.missing; }
        }
        s.caught = finishCatch(detour, p);
        const std::set<unsigned> di(p.devIn.begin(), p.devIn.end());
        for (auto& l : links) if (di.count(l.second.second)) { auto o = ports.find(l.second.first); if (o != ports.end() && o->second.node != mix) ++s.foreign; }
        s.hardwareMix = c.hardwareMix && digi;
        // 4. the system's output
        const bool take = c.takeDefault && dev && (digi || chosen) && nodeId(kComputer) && mix;
        if (take != wasTake) { wasTake = take; if (!take && taken) giveBack(); }
        if (take && !taken && defaults) {
            if (!haveBefore) { before = configured == kComputer ? "" : configured; haveBefore = true; }
            setMeta(defaults.get(), "default.configured.audio.sink", "Spa:String:JSON", std::string("{\"name\":\"") + kComputer + "\"}"); taken = true;
        }
        s.defaultTaken = current == kComputer;
        // 5. block size and rate, only when you chose them
        if (settings && c.quantum != setQ) { setQ = c.quantum; setMeta(settings.get(), "clock.force-quantum", "", std::to_string(setQ)); }
        if (settings && c.rate != setR) { setR = c.rate; setMeta(settings.get(), "clock.force-rate", "", std::to_string(setR)); }
        std::lock_guard<std::mutex> g(m); st = s;
    }
    void giveBack() {
        if (defaults && taken) setMeta(defaults.get(), "default.configured.audio.sink", "Spa:String:JSON", before.empty() ? "" : "{\"name\":\"" + before + "\"}");
        taken = false; haveBefore = false;
    }
};

PipeGraph::PipeGraph() : d_(new Impl) {}
PipeGraph::~PipeGraph() { stop(); delete d_; }

bool PipeGraph::start() {
    auto& d = *d_; if (d.loop) return true;
    pw_init(nullptr, nullptr);
    d.loop = pw_thread_loop_new("whiskermix-graph", nullptr); if (!d.loop) return false;
    // "Manager": lets the desktop's session manager give a sandboxed (Flatpak) app the right to connect devices
    d.ctx = pw_context_new(pw_thread_loop_get_loop(d.loop), pw_properties_new(PW_KEY_MEDIA_CATEGORY, "Manager", PW_KEY_APP_NAME, "WhiskerMix", nullptr), 0);
    d.core = d.ctx ? pw_context_connect(d.ctx, pw_properties_new(PW_KEY_MEDIA_CATEGORY, "Manager", PW_KEY_APP_NAME, "WhiskerMix", nullptr), 0) : nullptr;
    if (!d.core) { if (d.ctx) pw_context_destroy(d.ctx); pw_thread_loop_destroy(d.loop); d.ctx = nullptr; d.loop = nullptr; return false; }
    static const pw_core_events ce = []{ pw_core_events e{}; e.version = PW_VERSION_CORE_EVENTS; e.done = Impl::onDone; e.error = Impl::onCoreError; return e; }();
    static const pw_registry_events re = []{ pw_registry_events e{}; e.version = PW_VERSION_REGISTRY_EVENTS; e.global = Impl::onGlobal; e.global_remove = Impl::onGone; return e; }();
    pw_core_add_listener(d.core, &d.coreHook, &ce, &d);
    d.event = pw_loop_add_event(pw_thread_loop_get_loop(d.loop), Impl::onEvent, &d);
    d.reg = pw_core_get_registry(d.core, PW_VERSION_REGISTRY, 0); pw_registry_add_listener(d.reg, &d.regHook, &re, &d);
    d.seq = pw_core_sync(d.core, PW_ID_CORE, 0);
    return pw_thread_loop_start(d.loop) == 0;
}
void PipeGraph::stop() {
    auto& d = *d_; if (!d.loop) return;
    pw_thread_loop_lock(d.loop);
    d.closing = true; d.giveBack(); if (d.setQ) d.setMeta(d.settings.get(), "clock.force-quantum", "", "0"); if (d.setR) d.setMeta(d.settings.get(), "clock.force-rate", "", "0");
    d.setQ = d.setR = 0; d.synced = false; d.seq = pw_core_sync(d.core, PW_ID_CORE, 0);
    for (int k = 0; k < 5 && !d.synced; ++k) if (pw_thread_loop_timed_wait(d.loop, 1) != 0) break;   // let the changes reach PipeWire
    d.synced = false;
    pw_thread_loop_unlock(d.loop); pw_thread_loop_stop(d.loop);
    for (auto& x : d.mine) Impl::drop(x.second);
    for (auto& x : d.made) Impl::drop(x.second);
    d.caught.clear(); d.dropped.clear();
    d.mine.clear(); d.made.clear();
    for (auto& x : d.devs) { spa_hook_remove(&x.second->hook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>(x.second->proxy)); }
    d.devs.clear();
    for (auto* x : {&d.defaults, &d.settings}) if (*x) { spa_hook_remove(&(*x)->hook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>((*x)->proxy)); x->reset(); }
    spa_hook_remove(&d.regHook); spa_hook_remove(&d.coreHook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>(d.reg));
    if (d.event) pw_loop_destroy_source(pw_thread_loop_get_loop(d.loop), d.event);
    pw_core_disconnect(d.core); pw_context_destroy(d.ctx); pw_thread_loop_destroy(d.loop);
    d.event = nullptr; d.reg = nullptr; d.core = nullptr; d.ctx = nullptr; d.loop = nullptr; d.nodes.clear(); d.ports.clear(); d.links.clear(); d.closing = false;
}
void PipeGraph::setConfig(const Config& c) {
    { std::lock_guard<std::mutex> g(d_->m); if (d_->cfg == c && !d_->dropping) return; d_->cfg = c; }
    d_->poke();
}
PipeGraph::Status PipeGraph::status() const { std::lock_guard<std::mutex> g(d_->m); return d_->st; }

}  // namespace wm::pw
