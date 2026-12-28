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
#include <spa/param/audio/format.h>
#include <spa/param/param.h>
#include <spa/param/profile.h>
#include <spa/pod/builder.h>
#include <spa/pod/parser.h>
#include <spa/utils/result.h>

namespace wm::pw {
namespace {
struct Node { std::string name, desc, cls, nick, serial; uint32_t device = 0; int priority = 0; int64_t since = 0; int retakes = 0; };
struct Port { uint32_t node = 0; int index = 0; bool out = false; std::string name, channel; };
struct Virtual { const char *name, *desc, *cls; };
const Virtual kVirtual[] = {{"whiskermix-computer", "WhiskerMix Computer", "Audio/Sink"}, {"whiskermix-computer-2", "WhiskerMix 3/4", "Audio/Sink"}, {"whiskermix-chat", "WhiskerMix Chat", "Audio/Sink"},
                            {"whiskermix-stream", "WhiskerMix Stream", "Audio/Source/Virtual"}, {"whiskermix-mic", "WhiskerMix Mic", "Audio/Source/Virtual"}};
const char* kComputer = "whiskermix-computer"; const char* kSurround = "whiskermix-surround"; const char* kDaw = "whiskermix-daw"; const char* kDawIn = "whiskermix-daw-in";
bool ours(const std::string& n) { return n.compare(0, 10, "whiskermix") == 0; }
std::string get(const spa_dict* d, const char* k) { const char* v = d ? spa_dict_lookup(d, k) : nullptr; return v ? v : ""; }
}  // namespace

struct PipeGraph::Impl {
    pw_thread_loop* loop = nullptr; pw_context* ctx = nullptr; pw_core* core = nullptr; pw_registry* reg = nullptr;
    spa_hook coreHook{}, regHook{}; spa_source* event = nullptr; bool synced = false, closing = false; int seq = 0;
    std::map<uint32_t, Node> nodes; std::map<uint32_t, Port> ports; std::map<uint32_t, Link> links;
    struct Obj { Impl* o = nullptr; pw_proxy* proxy = nullptr; spa_hook hook{}; bool dead = false; Link link{}; };
    std::map<Link, std::unique_ptr<Obj>> mine; std::map<Link, int> failed; std::map<std::string, std::unique_ptr<Obj>> made;
    struct Dev { Impl* o = nullptr; uint32_t id = 0; pw_device* proxy = nullptr; spa_hook hook{}; int pro = -1; std::string current; bool asked = false, digi = false; std::map<std::string, int> profiles; std::string back, tried; };   // back = the profile to put back after 5.1
    std::map<uint32_t, std::unique_ptr<Dev>> devs;
    // A program that plays: how many channels its own sound has. Its ports do not say, they follow the output it plays to.
    struct Stream { Impl* o = nullptr; pw_node* proxy = nullptr; spa_hook hook{}; int channels = 0, moves = 0; bool asked = false; };
    std::map<uint32_t, std::unique_ptr<Stream>> streams;
    struct Meta { Impl* o = nullptr; uint32_t id = 0; pw_metadata* proxy = nullptr; spa_hook hook{}; bool isDefault = false; };
    std::unique_ptr<Meta> defaults, settings;
    std::string configured, current, before; bool wasTake = false, haveBefore = false; std::string taken; int setQ = 0, setR = 0;
    struct Caught { int channel = 0, tries = 0; bool letGo = false, moved = false; int64_t last = 0; int rounds = 0; };   // program port -> the interface channel it was made for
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
        if (id == SPA_PARAM_EnumProfile && index >= 0) x->profiles[n] = index;
        if (id == SPA_PARAM_EnumProfile && n == "pro-audio") x->pro = index;
        if (id == SPA_PARAM_Profile) x->current = n;
        if (!x->digi) { x->o->poke(); return; }
        if (x->pro >= 0 && !x->current.empty() && x->current != "pro-audio" && !x->asked) {   // once per connection: a profile you choose afterwards stays
            x->asked = true; setProfile(x, x->pro, true);
        }
    }
    static void setProfile(Dev* x, int index, bool keep) {
        uint8_t buf[256]; spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof buf);
        auto* pod = static_cast<spa_pod*>(spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamProfile, SPA_PARAM_Profile, SPA_PARAM_PROFILE_index, SPA_POD_Int(index), SPA_PARAM_PROFILE_save, SPA_POD_Bool(keep)));
        pw_device_set_param(x->proxy, SPA_PARAM_Profile, 0, pod);
    }
    static void onStreamInfo(void* u, const pw_node_info* i) {
        auto* x = static_cast<Stream*>(u); if (x->asked || !(i->change_mask & PW_NODE_CHANGE_MASK_PARAMS)) return;
        for (uint32_t k = 0; k < i->n_params; ++k) if (i->params[k].id == SPA_PARAM_EnumFormat && (i->params[k].flags & SPA_PARAM_INFO_READ)) { x->asked = true; uint32_t id = SPA_PARAM_EnumFormat; pw_node_subscribe_params(x->proxy, &id, 1); }
    }
    static void onStreamParam(void* u, int, uint32_t id, uint32_t index, uint32_t, const spa_pod* p) {
        auto* x = static_cast<Stream*>(u); int ch = 0;
        if (id != SPA_PARAM_EnumFormat || index != 0 || !p || spa_pod_parse_object(p, SPA_TYPE_OBJECT_Format, nullptr, SPA_FORMAT_AUDIO_channels, SPA_POD_OPT_Int(&ch)) < 0 || ch <= 0) return;
        if (ch != x->channels) { x->channels = ch; x->moves = 0; x->o->poke(); }
    }
    static void onGlobal(void* u, uint32_t id, uint32_t, const char* type, uint32_t, const spa_dict* pr) {
        auto* o = static_cast<Impl*>(u);
        if (!std::strcmp(type, PW_TYPE_INTERFACE_Node)) {
            Node n; n.name = get(pr, PW_KEY_NODE_NAME); n.desc = get(pr, PW_KEY_NODE_DESCRIPTION); if (n.desc.empty()) n.desc = get(pr, PW_KEY_NODE_NICK); if (n.desc.empty()) n.desc = n.name;
            n.nick = get(pr, PW_KEY_NODE_NICK); n.serial = get(pr, PW_KEY_OBJECT_SERIAL); n.priority = std::atoi(get(pr, PW_KEY_PRIORITY_SESSION).c_str()); n.cls = get(pr, PW_KEY_MEDIA_CLASS); n.device = uint32_t(std::atoi(get(pr, PW_KEY_DEVICE_ID).c_str())); n.since = nowMs(); o->nodes[id] = n;
            if (n.cls == "Stream/Output/Audio" && !ours(n.name)) {
                static const pw_node_events ev = []{ pw_node_events e{}; e.version = PW_VERSION_NODE_EVENTS; e.info = onStreamInfo; e.param = onStreamParam; return e; }();
                auto x = std::make_unique<Stream>(); x->o = o; x->proxy = static_cast<pw_node*>(pw_registry_bind(o->reg, id, type, PW_VERSION_NODE, 0));
                if (x->proxy) { pw_node_add_listener(x->proxy, &x->hook, &ev, x.get()); o->streams[id] = std::move(x); }
            }
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Port)) {
            Port p; p.node = uint32_t(std::atoi(get(pr, PW_KEY_NODE_ID).c_str())); p.index = std::atoi(get(pr, PW_KEY_PORT_ID).c_str()); p.out = get(pr, PW_KEY_PORT_DIRECTION) == "out";
            p.name = get(pr, PW_KEY_PORT_NAME); p.channel = get(pr, PW_KEY_AUDIO_CHANNEL);
            if (get(pr, PW_KEY_FORMAT_DSP).find("audio") == std::string::npos) return;   // MIDI and video ports
            o->ports[id] = p;
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Link)) {
            o->links[id] = {uint32_t(std::atoi(get(pr, PW_KEY_LINK_OUTPUT_PORT).c_str())), uint32_t(std::atoi(get(pr, PW_KEY_LINK_INPUT_PORT).c_str()))};
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Device)) {
            if (get(pr, PW_KEY_MEDIA_CLASS) != "Audio/Device") return;
            const bool digi = hasText(get(pr, PW_KEY_DEVICE_NAME) + get(pr, PW_KEY_DEVICE_DESCRIPTION) + get(pr, PW_KEY_DEVICE_NICK), "digiface");
            static const pw_device_events ev = []{ pw_device_events e{}; e.version = PW_VERSION_DEVICE_EVENTS; e.info = onDevInfo; e.param = onDevParam; return e; }();
            auto x = std::make_unique<Dev>(); x->o = o; x->id = id; x->digi = digi; x->proxy = static_cast<pw_device*>(pw_registry_bind(o->reg, id, type, PW_VERSION_DEVICE, 0));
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
        for (auto it = o->failed.begin(); it != o->failed.end();) if (it->first.first == id || it->first.second == id) it = o->failed.erase(it); else ++it;   // numbers are used again: a new port starts clean
        auto sm = o->streams.find(id); if (sm != o->streams.end()) { spa_hook_remove(&sm->second->hook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>(sm->second->proxy)); o->streams.erase(sm); }
        auto d = o->devs.find(id); if (d != o->devs.end()) { spa_hook_remove(&d->second->hook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>(d->second->proxy)); o->devs.erase(d); }
        for (auto* x : {&o->defaults, &o->settings}) if (*x && (*x)->id == id) { spa_hook_remove(&(*x)->hook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>((*x)->proxy)); if ((*x)->isDefault) o->taken.clear(); x->reset(); }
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

    static int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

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
            Caught x; x.channel = k; caught.insert({l.second.first, x});
        }
        for (auto& x : caught) if (!x.second.letGo && !x.second.moved && to[x.second.channel]) r.insert({x.first, to[x.second.channel]});
        return r;
    }
    // Once the way through the mixer is there, the direct one goes. If the system keeps putting the direct one back, it wins: never both at once.
    int finishCatch(const std::set<Link>& detour, const Ports& p) {
        std::set<Link> there; for (auto& l : links) there.insert(l.second);
        int n = 0;
        for (auto& x : caught) {
            if (x.second.letGo) {   // tried again later, each time after a longer wait: a program that settled down comes back under Main
                static const int64_t wait[4] = {10000, 60000, 300000, 1800000};
                if (nowMs() - x.second.last > wait[std::min(3, x.second.rounds)]) { ++x.second.rounds; x.second.letGo = x.second.moved = false; x.second.tries = 0; x.second.last = nowMs(); }
                continue;
            }
            if (x.second.moved) {   // the session manager was asked to connect it to "WhiskerMix DAW" instead
                bool direct = false; for (auto& l : links) direct = direct || (l.second.first == x.first && x.second.channel < int(p.devIn.size()) && l.second.second == p.devIn[size_t(x.second.channel)]);
                if (direct && nowMs() - x.second.last > 3000) { x.second.letGo = true; x.second.last = nowMs(); const auto o = ports.find(x.first); if (defaults && o != ports.end()) pw_metadata_set_property(defaults->proxy, o->second.node, "target.object", nullptr, nullptr); std::fprintf(stderr, "whiskermix: a program insists on its direct connection, left as it is\n"); poke(); } else ++n;
                continue;
            }
            bool through = false; for (auto& l : detour) through = through || (l.first == x.first && there.count(l));
            if (!through) continue;
            ++n;
            for (auto& l : links) if (l.second.first == x.first && x.second.channel < int(p.devIn.size()) && l.second.second == p.devIn[size_t(x.second.channel)]) {
                const auto now = nowMs();
                const auto was = dropped.find(l.first); if (was != dropped.end() && now - was->second < 1500) continue;
                if (now - x.second.last > 20000) x.second.tries = 0;   // now and then is a program that opens its device again, not a tug of war
                x.second.last = now;
                if (was != dropped.end() || ++x.second.tries > 3) {
                    const auto o = ports.find(x.first); const uint32_t node = o == ports.end() ? 0 : o->second.node, daw = nodeId(kDaw);
                    if (node && daw && defaults && nodes[node].cls == "Stream/Output/Audio" && !nodes[daw].serial.empty()) {
                        pw_metadata_set_property(defaults->proxy, node, "target.object", "Spa:Id", nodes[daw].serial.c_str());
                        for (auto& y : caught) { const auto q = ports.find(y.first); if (q != ports.end() && q->second.node == node) { y.second.moved = true; y.second.last = now; } }
                        dropped.clear();
                    } else { x.second.letGo = true; std::fprintf(stderr, "whiskermix: a program insists on its direct connection, left as it is\n"); }
                    poke(); break;
                }
                dropped[l.first] = now; pw_registry_destroy(reg, l.first);
            }
        }
        bool waiting = !dropped.empty(); for (auto& x : caught) waiting = waiting || x.second.letGo || (x.second.moved && nowMs() - x.second.last < 4000);
        dropping = waiting; return n;
    }

    void reconcile() {
        if (!synced || !core || closing) return;
        Config c; { std::lock_guard<std::mutex> g(m); c = cfg; }
        for (auto it = mine.begin(); it != mine.end();) if (it->second->dead) { drop(it->second); it = mine.erase(it); } else ++it;
        for (auto it = made.begin(); it != made.end();) if (it->second->dead) { drop(it->second); it = made.erase(it); } else ++it;
        // 1. the devices other programs see (kept if a config file already made them)
        auto make = [&](const char* name, const char* desc, const char* cls, const std::string& pos) {
            if (made.count(name) || nodeId(name)) return;
            auto b = create("adapter", PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, pw_properties_new("factory.name", "support.null-audio-sink", PW_KEY_NODE_NAME, name, PW_KEY_NODE_DESCRIPTION, desc, PW_KEY_NODE_NICK, desc, PW_KEY_MEDIA_CLASS, cls,
                "audio.position", pos.c_str(), "monitor.channel-volumes", "true", PW_KEY_OBJECT_LINGER, "false", nullptr));
            if (b) made[name] = std::move(b);
        };
        for (const auto& v : kVirtual) make(v.name, v.desc, v.cls, "FL,FR");
        if (c.surround) make(kSurround, "WhiskerMix Computer 5.1", "Audio/Sink", "FL,FR,RL,RR,FC,LFE"); else if (made.count(kSurround)) { drop(made[kSurround]); made.erase(kSurround); }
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
            for (auto& n : nodes) if (d.device && n.second.device == d.device && n.second.cls.compare(0, 12, "Audio/Source") == 0) { p.devOut = list(n.first, true); break; }
            s.channelsOut = int(p.devIn.size()); s.channelsIn = int(p.devOut.size());
        }
        auto mon = [&](const char* n) { const auto id = nodeId(n); return std::vector<unsigned>{channel(id, true, "FL"), channel(id, true, "FR")}; };
        auto rec = [&](const char* n) { const auto id = nodeId(n); return std::vector<unsigned>{channel(id, false, "FL"), channel(id, false, "FR")}; };
        p.computer = mon(kVirtual[0].name); p.computer2 = mon(kVirtual[1].name); p.chat = mon(kVirtual[2].name); if (c.surround) { const auto id = nodeId(kSurround); for (const char* ch : {"FL", "FR", "FC", "LFE", "RL", "RR"}) p.surround.push_back(channel(id, true, ch)); } p.stream = rec(kVirtual[3].name); p.mic = rec(kVirtual[4].name);
        // "WhiskerMix DAW": as many channels as the interface has, connected only while a program uses it
        const std::string dawPos = [&] { std::string t; for (size_t k = 0; digi && k < p.devIn.size(); ++k) t += (k ? ",AUX" : "AUX") + std::to_string(k); return t; }();
        if (dawPos != dawMade && !dawPos.empty()) { for (const char* n : {kDaw, kDawIn}) if (made.count(n)) { drop(made[n]); made.erase(n); } dawMade = dawPos; poke(); }
        else if (!dawPos.empty()) { make(kDaw, "WhiskerMix DAW", "Audio/Sink", dawPos); make(kDawIn, "WhiskerMix DAW", "Audio/Source/Virtual", dawPos); }
        else if (!dawMade.empty() && !dev) { for (const char* n : {kDaw, kDawIn}) if (made.count(n)) { drop(made[n]); made.erase(n); } dawMade.clear(); }
        { const uint32_t a = nodeId(kDaw), b = nodeId(kDawIn); const auto in = list(a, false), out = list(b, true); const std::set<unsigned> x(in.begin(), in.end()), y(out.begin(), out.end());
          for (auto& l : links) s.dawDevice = s.dawDevice || (a && x.count(l.second.second)) || (b && y.count(l.second.first));
          if (s.dawDevice) { p.dawOut = list(a, true); p.dawIn = list(b, false); } }
        // the HDMI output, and which one when there are more
        std::vector<Screen> scr; std::vector<uint32_t> scrId;
        for (auto& n : nodes) if (n.second.cls == "Audio/Sink" && n.first != dev && !ours(n.second.name)) { scr.push_back({n.second.name, n.second.desc + " " + n.second.nick, n.second.priority}); scrId.push_back(n.first); s.screens.push_back({n.second.name, n.second.nick.empty() || hasText(n.second.desc, n.second.nick.c_str()) ? n.second.desc : n.second.nick + ", " + n.second.desc}); }
        const int hd = pickScreen(scr, c.screen, {ours(before) ? "" : before, ours(configured) ? "" : configured});
        if (hd >= 0) {
            const uint32_t id = scrId[size_t(hd)]; s.hdmi = true; s.screen = nodes[id].name; s.screenName = s.screens[size_t(hd)].second; s.encoder = isEncoder(scr[size_t(hd)]);
            for (const char* ch : {"FL", "FR", "FC", "LFE"}) p.hdmi.push_back(channel(id, false, ch));
            const unsigned sl = channel(id, false, "SL"); p.hdmi.push_back(sl ? sl : channel(id, false, "RL")); const unsigned sr = channel(id, false, "SR"); p.hdmi.push_back(sr ? sr : channel(id, false, "RR"));
            if (!p.hdmi[0]) { const auto raw = list(id, false); static const int at[6] = {0, 1, 4, 5, 2, 3}; for (int k = 0; k < 6; ++k) p.hdmi[size_t(k)] = at[k] < int(raw.size()) ? raw[size_t(at[k])] : 0; }   // Pro Audio profile: no names, HDMI's own order (FL FR RL RR FC LFE)
            for (auto x : p.hdmi) s.screenChannels += x != 0;
        }
        bool encoder = false; for (auto& x : scr) encoder = encoder || isEncoder(x);
        for (auto& x : devs) if (encoder) { x.second->back.clear(); x.second->tried.clear(); }   // the encoder holds the socket: the card's profile is not ours to touch, not even to put it back
        else if (!x.second->digi) {   // the card behind it: 5.1 while that is on, its own profile afterwards
            auto& d = *x.second; const bool here = hd >= 0 && nodes[scrId[size_t(hd)]].device == x.first; const auto want51 = surroundProfile(d.current);
            if (c.cardSurround && here && !want51.empty() && d.profiles.count(want51) && d.tried != want51) { d.tried = want51; d.back = d.current; setProfile(&d, d.profiles[want51], false); }
            else if (!c.cardSurround) restoreProfile(d);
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
        s.caught = finishCatch(detour, p); for (auto& x : caught) s.insists += x.second.letGo;
        const std::set<unsigned> di(p.devIn.begin(), p.devIn.end());
        for (auto& l : links) if (di.count(l.second.second)) { auto o = ports.find(l.second.first); if (o != ports.end() && o->second.node != mix && !ours(nodes[o->second.node].name)) ++s.foreign; }
        s.hardwareMix = c.hardwareMix && digi;
        // stereo programs on the 5.1 output go to the stereo one and the other way round. Otherwise a system that copies stereo to the rear speakers
        // hands the mixer six channels that look like a film, and A and B would play the copies on top
        if (c.surround && defaults) {
            const uint32_t two = nodeId(kComputer), six = nodeId(kSurround);
            for (auto& x : streams) if (x.second->channels > 0 && two && six) {
                const uint32_t from = x.second->channels <= 2 ? six : two, to = x.second->channels <= 2 ? two : six; bool wrong = false;
                for (auto& l : links) { const auto a = ports.find(l.second.first), b = ports.find(l.second.second); wrong = wrong || (a != ports.end() && b != ports.end() && a->second.node == x.first && b->second.node == from); }
                if (wrong && x.second->moves < 20 && nowMs() - lastMove[x.first] > 500) { lastMove[x.first] = nowMs(); ++x.second->moves; pw_metadata_set_property(defaults->proxy, x.first, "target.object", "Spa:Id", nodes[to].serial.c_str()); }
                s.stereoApart += x.second->channels <= 2;
            }
        }
        // 4. the system's output
        const bool take = c.takeDefault && dev && (digi || chosen) && nodeId(kComputer) && mix;
        if (take != wasTake) { wasTake = take; if (!take && !taken.empty()) giveBack(); }
        const std::string mineIs = c.surround && nodeId(kSurround) ? kSurround : kComputer;
        if (take && taken != mineIs && defaults) {
            if (!haveBefore) { before = ours(configured) ? "" : configured; haveBefore = true; }
            if (taken.empty() || configured.empty() || ours(configured)) setMeta(defaults.get(), "default.configured.audio.sink", "Spa:String:JSON", "{\"name\":\"" + mineIs + "\"}");   // an output you chose yourself meanwhile stays
            taken = mineIs;
        } else if (take && defaults && !configured.empty() && !ours(configured)) {   // an encoder that comes back makes itself the system's output: that was not you. A choice you make later stays
            const auto n = nodes.find(nodeId(configured));
            if (n != nodes.end() && isEncoder({n->second.name, n->second.desc, 0}) && nowMs() - n->second.since < 15000 && n->second.retakes < 5) { ++n->second.retakes; before = configured; setMeta(defaults.get(), "default.configured.audio.sink", "Spa:String:JSON", "{\"name\":\"" + mineIs + "\"}"); }
        }
        s.defaultTaken = current == kComputer || current == kSurround;
        // 5. block size and rate, only when you chose them
        if (settings && c.quantum != setQ) { setQ = c.quantum; setMeta(settings.get(), "clock.force-quantum", "", std::to_string(setQ)); }
        if (settings && c.rate != setR) { setR = c.rate; setMeta(settings.get(), "clock.force-rate", "", std::to_string(setR)); }
        std::lock_guard<std::mutex> g(m); st = s;
    }
    void giveBack() {
        if (defaults && !taken.empty()) setMeta(defaults.get(), "default.configured.audio.sink", "Spa:String:JSON", before.empty() ? "" : "{\"name\":\"" + before + "\"}");
        taken.clear(); haveBefore = false;
    }
    static void restoreProfile(Dev& d) { if (d.back.empty()) { d.tried.clear(); return; } const auto it = d.profiles.find(d.back); if (it != d.profiles.end() && d.current == d.tried) setProfile(&d, it->second, false); d.back.clear(); d.tried.clear(); }
    std::string dawMade; std::map<uint32_t, int64_t> lastMove;
    // ---- the report
    struct Look { std::string* text = nullptr; pw_proxy* proxy = nullptr; spa_hook hook{}; };
    static void onNodeInfo(void* u, const pw_node_info* i) {
        auto* x = static_cast<Look*>(u); if (!i->props || !x->text->empty()) return;
        for (const char* k : {"application.name", "application.process.binary", "client.api", "target.object", "node.autoconnect", "audio.channels"}) { const auto v = get(i->props, k); if (!v.empty()) *x->text += std::string(x->text->empty() ? "" : ", ") + k + "=" + v; }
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
    d.closing = true; d.giveBack(); for (auto& x : d.devs) if (!x.second->digi) Impl::restoreProfile(*x.second); if (d.setQ) d.setMeta(d.settings.get(), "clock.force-quantum", "", "0"); if (d.setR) d.setMeta(d.settings.get(), "clock.force-rate", "", "0");
    d.setQ = d.setR = 0; d.synced = false; d.seq = pw_core_sync(d.core, PW_ID_CORE, 0);
    for (int k = 0; k < 5 && !d.synced; ++k) if (pw_thread_loop_timed_wait(d.loop, 1) != 0) break;   // let the changes reach PipeWire
    d.synced = false;
    pw_thread_loop_unlock(d.loop); pw_thread_loop_stop(d.loop);
    for (auto& x : d.mine) Impl::drop(x.second);
    for (auto& x : d.made) Impl::drop(x.second);
    for (auto& x : d.streams) { spa_hook_remove(&x.second->hook); pw_proxy_destroy(reinterpret_cast<pw_proxy*>(x.second->proxy)); }
    d.streams.clear(); d.lastMove.clear(); d.caught.clear(); d.dropped.clear();
    d.mine.clear(); d.made.clear(); d.dawMade.clear();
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
std::string PipeGraph::report() {
    auto& d = *d_; if (!d.loop) return "PipeWire: not connected\n";
    const auto s = status(); std::string o;
    pw_thread_loop_lock(d.loop);
    // what programs say about themselves: asked for only now
    static const pw_node_events ev = []{ pw_node_events e{}; e.version = PW_VERSION_NODE_EVENTS; e.info = Impl::onNodeInfo; return e; }();
    std::map<uint32_t, std::string> said; std::vector<std::unique_ptr<Impl::Look>> looks;
    for (auto& n : d.nodes) if (!n.second.device && !ours(n.second.name)) {
        auto x = std::make_unique<Impl::Look>(); x->text = &said[n.first]; x->proxy = static_cast<pw_proxy*>(pw_registry_bind(d.reg, n.first, PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, 0));
        if (x->proxy) { pw_node_add_listener(reinterpret_cast<pw_node*>(x->proxy), &x->hook, &ev, x.get()); looks.push_back(std::move(x)); }
    }
    const int until = pw_core_sync(d.core, PW_ID_CORE, 0); d.seq = until; bool was = d.synced; d.synced = false;
    if (pw_thread_loop_timed_wait(d.loop, 1) != 0) d.synced = was;
    if (!d.synced) d.synced = was;
    for (auto& x : looks) { spa_hook_remove(&x->hook); pw_proxy_destroy(x->proxy); }
    o += "PipeWire library " + std::string(pw_get_library_version()) + "\nInterface: " + s.nodeName + ", " + std::to_string(s.channelsOut) + " out, " + std::to_string(s.channelsIn) + " in\n";
    o += "Speaker C plays on: " + (s.screen.empty() ? std::string("nothing") : s.screen + " (" + s.screenName + "), " + std::to_string(s.screenChannels) + " channels") + "\nOutputs:\n";
    for (auto& n : d.nodes) if (n.second.cls == "Audio/Sink") o += "  " + n.second.name + " | " + n.second.desc + " | " + n.second.nick + " | rank " + std::to_string(n.second.priority) + " | " + std::to_string(d.list(n.first, false).size()) + " channels\n";
    for (auto& x : d.devs) o += "Card profile: " + x.second->current + "\n";
    o += "System output: " + d.current + " (set: " + d.configured + ")\nCaught channels: " + std::to_string(s.caught) + ", insisting: " + std::to_string(s.insists) + ", DAW device in use: " + (s.dawDevice ? "yes" : "no") + "\nPrograms:\n";
    for (auto& t : said) { const auto& n = d.nodes[t.first]; if (n.cls.compare(0, 5, "Video") && n.cls.compare(0, 4, "Midi")) o += "  " + n.name + " | " + (n.cls.empty() ? "no class (JACK or filter)" : n.cls) + " | " + t.second + (d.streams.count(t.first) ? ", own channels " + std::to_string(d.streams[t.first]->channels) : "") + "\n"; }
    o += "Connections:\n";
    std::map<std::string, int> ways; auto who = [&](unsigned id) { const auto q = d.ports.find(id); if (q == d.ports.end()) return std::string("?"); const auto& n = d.nodes[q->second.node]; return n.name + (n.name == "whiskermix" ? ":" + q->second.name : ""); };
    for (auto& l : d.links) ++ways[who(l.second.first) + " -> " + who(l.second.second)];
    for (auto& w : ways) o += "  " + w.first + (w.second > 1 ? "  x" + std::to_string(w.second) : "") + "\n";
    pw_thread_loop_unlock(d.loop);
    return withoutSerials(o);
}
PipeGraph::Status PipeGraph::status() const { std::lock_guard<std::mutex> g(d_->m); return d_->st; }

}  // namespace wm::pw
