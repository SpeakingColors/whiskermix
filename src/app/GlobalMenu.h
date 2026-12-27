// Shows a JUCE menu bar model in the desktop's top bar on Linux: com.canonical.dbusmenu over D-Bus, the way KDE Plasma's Global Menu reads it.
// The window says where its menu is (two X11 properties KWin reads, and the menu registrar). Without a global menu nothing happens and nothing shows.
// D-Bus is answered on its own thread from a finished copy of the menu; clicks run on JUCE's message thread.
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <gio/gio.h>
#include <map>
#include <mutex>
#include <thread>
#include "StayOnTop.h"

namespace wmui {
class GlobalMenu : private juce::Timer {
public:
    explicit GlobalMenu(juce::MenuBarModel& m) : model(m) {
        rebuild(); ctx = g_main_context_new(); loop = g_main_loop_new(ctx, FALSE); thread = std::thread([this] { run(); }); startTimer(400);
    }
    ~GlobalMenu() override {
        stopTimer(); alive->store(false);
        auto* src = g_idle_source_new(); g_source_set_callback(src, [](gpointer l) -> gboolean { g_main_loop_quit(static_cast<GMainLoop*>(l)); return G_SOURCE_REMOVE; }, loop, nullptr); g_source_attach(src, ctx); g_source_unref(src);
        if (thread.joinable()) thread.join();
        g_main_loop_unref(loop); g_main_context_unref(ctx);
    }
    GlobalMenu(const GlobalMenu&) = delete; GlobalMenu& operator=(const GlobalMenu&) = delete;
    juce::Component* window = nullptr;   // the window the menu belongs to; it may get a new native window at any time
private:
    static constexpr const char* kPath = "/WhiskerMix/menu"; static constexpr const char* kIface = "com.canonical.dbusmenu";
    static constexpr const char* kXml = R"X(<node><interface name='com.canonical.dbusmenu'>
<property name='Version' type='u' access='read'/><property name='TextDirection' type='s' access='read'/><property name='Status' type='s' access='read'/><property name='IconThemePath' type='as' access='read'/>
<method name='GetLayout'><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='as' direction='in'/><arg type='u' direction='out'/><arg type='(ia{sv}av)' direction='out'/></method>
<method name='GetGroupProperties'><arg type='ai' direction='in'/><arg type='as' direction='in'/><arg type='a(ia{sv})' direction='out'/></method>
<method name='GetProperty'><arg type='i' direction='in'/><arg type='s' direction='in'/><arg type='v' direction='out'/></method>
<method name='Event'><arg type='i' direction='in'/><arg type='s' direction='in'/><arg type='v' direction='in'/><arg type='u' direction='in'/></method>
<method name='EventGroup'><arg type='a(isvu)' direction='in'/><arg type='ai' direction='out'/></method>
<method name='AboutToShow'><arg type='i' direction='in'/><arg type='b' direction='out'/></method>
<method name='AboutToShowGroup'><arg type='ai' direction='in'/><arg type='ai' direction='out'/><arg type='ai' direction='out'/></method>
<signal name='LayoutUpdated'><arg type='u'/><arg type='i'/></signal><signal name='ItemsPropertiesUpdated'><arg type='a(ia{sv})'/><arg type='a(ias)'/></signal>
</interface></node>)X";
    struct Node {
        juce::String label, keys; bool line = false, enabled = true, ticked = false, tickable = false; std::vector<int> kids; bool sub = false;
        bool operator==(const Node& o) const { return label == o.label && keys == o.keys && line == o.line && enabled == o.enabled && ticked == o.ticked && tickable == o.tickable && kids == o.kids && sub == o.sub; }
    };
    using Tree = std::map<int, Node>;

    // ---- message thread
    // A number belongs to a place in the menu (File/Quit), not to a position: a late click can never land on another item.
    int number(const juce::String& path) { auto it = numbers.find(path); if (it != numbers.end()) return it->second; const int n = int(numbers.size()) + 1; numbers[path] = n; return n; }
    void read(const juce::PopupMenu& m, const juce::String& path, Node& into, Tree& t) {
        int lines = 0; std::map<juce::String, int> twins;
        for (juce::PopupMenu::MenuItemIterator it(m); it.next();) {
            const auto& i = it.getItem(); Node n; n.line = i.isSeparator; n.label = i.text; n.enabled = i.isEnabled; n.ticked = i.isTicked; n.keys = i.shortcutKeyDescription; n.sub = i.subMenu != nullptr;
            juce::String p = path + "/" + (n.line ? "-" + juce::String(++lines) : n.label); if (!n.line) if (const int k = twins[n.label]++) p << "#" << k;
            const int id = number(p); if (n.ticked) wasTicked.insert(id); n.tickable = wasTicked.count(id) > 0;
            if (i.subMenu) read(*i.subMenu, p, n, t);
            if (i.action) fresh[id] = i.action;
            t[id] = std::move(n); into.kids.push_back(id);
        }
    }
    void rebuild() {
        Tree t; Node root; root.sub = true; fresh.clear(); const auto names = model.getMenuBarNames();
        for (int i = 0; i < names.size(); ++i) { Node n; n.label = names[i]; n.sub = true; const int id = number(names[i]); read(model.getMenuForIndex(i, names[i]), names[i], n, t); t[id] = std::move(n); root.kids.push_back(id); }
        t[0] = std::move(root); actions.swap(fresh);
        unsigned rev; { const std::lock_guard<std::mutex> l(mutex); if (t == tree) return; tree.swap(t); rev = ++revision; }
        if (auto* b = bus.load()) g_dbus_connection_emit_signal(b, nullptr, kPath, kIface, "LayoutUpdated", g_variant_new("(ui)", rev, 0), nullptr);
    }
    void timerCallback() override {
        rebuild(); auto* p = window ? window->getPeer() : nullptr; void* h = p ? p->getNativeHandle() : nullptr; auto* b = bus.load(); if (!h || !b || h == told) return;
        if (!menuProperties(h, g_dbus_connection_get_unique_name(b), kPath)) return;
        told = h; tell(b);
    }
    // Plasma's registrar, for desktops that ask there instead of looking at the window. The call goes nowhere when there is none.
    void tell(GDBusConnection* b) const { g_dbus_connection_call(b, "com.canonical.AppMenu.Registrar", "/com/canonical/AppMenu/Registrar", "com.canonical.AppMenu.Registrar", "RegisterWindow", g_variant_new("(uo)", guint32(reinterpret_cast<uintptr_t>(told)), kPath), nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, 3000, nullptr, nullptr, nullptr); }
    void clicked(int id) { juce::MessageManager::callAsync([this, ok = alive, id] { if (!ok->load() || juce::Component::getNumCurrentlyModalComponents() > 0) return; const auto a = actions.find(id); if (a == actions.end()) return; { const std::lock_guard<std::mutex> l(mutex); const auto n = tree.find(id); if (n == tree.end() || !n->second.enabled) return; } const auto f = a->second; f(); if (ok->load()) rebuild(); }); }

    // ---- D-Bus thread
    void run() {
        g_main_context_push_thread_default(ctx);
        if (auto* c = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)) {
            auto* info = g_dbus_node_info_new_for_xml(kXml, nullptr); GDBusInterfaceVTable vt{}; vt.method_call = call; vt.get_property = property; const guint a = info ? g_dbus_connection_register_object(c, kPath, info->interfaces[0], &vt, this, nullptr, nullptr) : 0;
            const guint w = g_bus_watch_name_on_connection(c, "com.canonical.AppMenu.Registrar", G_BUS_NAME_WATCHER_FLAGS_NONE, [](GDBusConnection*, const gchar*, const gchar*, gpointer u) { auto* o = static_cast<GlobalMenu*>(u); juce::MessageManager::callAsync([o, ok = o->alive] { if (ok->load()) o->told = nullptr; }); }, nullptr, this, nullptr);   // the panel started again: tell it again
            bus = c; g_main_loop_run(loop); bus = nullptr;
            g_bus_unwatch_name(w); if (a) g_dbus_connection_unregister_object(c, a);
            g_dbus_connection_flush_sync(c, nullptr, nullptr); if (info) g_dbus_node_info_unref(info);
            g_object_unref(c);
        }
        g_main_context_pop_thread_default(ctx);
    }
    static GVariant* shortcut(const juce::String& keys) {   // "Ctrl+Shift+Z" -> [["Control","Shift","Z"]]
        GVariantBuilder k; g_variant_builder_init(&k, G_VARIANT_TYPE("as")); auto s = keys;
        for (const auto& m : {std::pair<const char*, const char*>{"Ctrl+", "Control"}, {"Shift+", "Shift"}}) if (s.startsWith(m.first)) { g_variant_builder_add(&k, "s", m.second); s = s.substring(int(std::strlen(m.first))); }
        g_variant_builder_add(&k, "s", s.toRawUTF8()); GVariant* one = g_variant_builder_end(&k); return g_variant_new_array(G_VARIANT_TYPE("as"), &one, 1);
    }
    GVariant* props(int id) const {
        GVariantBuilder b; g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}")); const auto it = tree.find(id);
        if (it != tree.end()) { const auto& n = it->second;
            if (n.sub) g_variant_builder_add(&b, "{sv}", "children-display", g_variant_new_string("submenu"));
            if (n.line) g_variant_builder_add(&b, "{sv}", "type", g_variant_new_string("separator"));
            else if (id != 0) { g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string(n.label.replace("_", "__").toRawUTF8())); g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(n.enabled)); }
            if (n.tickable) { g_variant_builder_add(&b, "{sv}", "toggle-type", g_variant_new_string("checkmark")); g_variant_builder_add(&b, "{sv}", "toggle-state", g_variant_new_int32(n.ticked ? 1 : 0)); }
            if (n.keys.isNotEmpty()) g_variant_builder_add(&b, "{sv}", "shortcut", shortcut(n.keys)); }
        return g_variant_builder_end(&b);
    }
    GVariant* layout(int id, int depth) const {
        GVariantBuilder c; g_variant_builder_init(&c, G_VARIANT_TYPE("av")); const auto it = tree.find(id);
        if (it != tree.end() && depth != 0) for (int k : it->second.kids) g_variant_builder_add(&c, "v", layout(k, depth - 1));
        return g_variant_new("(i@a{sv}av)", id, props(id), &c);
    }
    static GVariant* property(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* p, GError** e, gpointer) {
        const juce::String n(p); if (n == "Version") return g_variant_new_uint32(3); if (n == "TextDirection") return g_variant_new_string("ltr"); if (n == "Status") return g_variant_new_string("normal"); if (n == "IconThemePath") return g_variant_new_strv(nullptr, 0);
        g_set_error(e, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "no such property"); return nullptr;
    }
    static void call(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method, GVariant* in, GDBusMethodInvocation* inv, gpointer u) {
        auto* o = static_cast<GlobalMenu*>(u); const juce::String m(method); GVariant* out = nullptr; const GVariantType* ints = G_VARIANT_TYPE("i"); const std::lock_guard<std::mutex> l(o->mutex);
        if (m == "GetLayout") { gint32 id = 0, depth = -1; g_variant_get(in, "(iias)", &id, &depth, nullptr); if (!o->tree.count(id)) { g_dbus_method_invocation_return_dbus_error(inv, "org.freedesktop.DBus.Error.InvalidArgs", "no such item"); return; } out = g_variant_new("(u@(ia{sv}av))", o->revision, o->layout(id, depth)); }
        else if (m == "GetGroupProperties") {
            GVariantIter* it = nullptr; g_variant_get(in, "(aias)", &it, nullptr); GVariantBuilder b; g_variant_builder_init(&b, G_VARIANT_TYPE("a(ia{sv})")); gint32 id; bool any = false;
            while (g_variant_iter_next(it, "i", &id)) { any = true; if (o->tree.count(id)) g_variant_builder_add(&b, "(i@a{sv})", id, o->props(id)); }
            if (!any) for (auto& x : o->tree) g_variant_builder_add(&b, "(i@a{sv})", x.first, o->props(x.first));
            g_variant_iter_free(it); out = g_variant_new("(a(ia{sv}))", &b);
        } else if (m == "GetProperty") {
            gint32 id = 0; const gchar* p = nullptr; g_variant_get(in, "(i&s)", &id, &p); auto* all = g_variant_ref_sink(o->props(id)); auto* v = g_variant_lookup_value(all, p, nullptr);
            out = g_variant_new("(v)", v ? v : g_variant_new_string("")); if (v) g_variant_unref(v); g_variant_unref(all);
        } else if (m == "Event") { gint32 id = 0; const gchar* what = nullptr; g_variant_get(in, "(i&svu)", &id, &what, nullptr, nullptr); if (!g_strcmp0(what, "clicked")) o->clicked(id); }
        else if (m == "EventGroup") {
            GVariantIter* it = nullptr; g_variant_get(in, "(a(isvu))", &it); gint32 id; const gchar* what; while (g_variant_iter_next(it, "(i&svu)", &id, &what, nullptr, nullptr)) if (!g_strcmp0(what, "clicked")) o->clicked(id);
            g_variant_iter_free(it); out = g_variant_new("(@ai)", g_variant_new_array(ints, nullptr, 0));
        } else if (m == "AboutToShow") out = g_variant_new("(b)", FALSE);
        else if (m == "AboutToShowGroup") out = g_variant_new("(@ai@ai)", g_variant_new_array(ints, nullptr, 0), g_variant_new_array(ints, nullptr, 0));
        g_dbus_method_invocation_return_value(inv, out);
    }
    juce::MenuBarModel& model; std::map<juce::String, int> numbers; std::set<int> wasTicked; std::map<int, std::function<void()>> actions, fresh; void* told = nullptr;
    mutable std::mutex mutex; Tree tree; unsigned revision = 1;
    std::atomic<GDBusConnection*> bus{nullptr}; GMainContext* ctx = nullptr; GMainLoop* loop = nullptr; std::thread thread; std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
};
}  // namespace wmui
