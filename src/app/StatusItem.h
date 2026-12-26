// The cat head in the Linux system tray, through D-Bus (StatusNotifierItem and com.canonical.dbusmenu): what KDE Plasma and most desktops use
// today. JUCE's own tray icon uses the old X11 way, which Plasma shows as a dark square. Left click = onShow, menu = Open, Quit.
// Runs its own small thread; the callbacks come on JUCE's message thread. Without a tray on the desktop nothing happens.
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <gio/gio.h>
#include <functional>
#include <thread>
#include "BinaryData.h"

namespace wmui {
class StatusItem {
public:
    std::function<void()> onShow, onQuit;
    StatusItem() {
        if (auto xml = juce::parseXML(juce::String::fromUTF8(BinaryData::whiskermixtray_svg, BinaryData::whiskermixtray_svgSize))) if (auto d = juce::Drawable::createFromSVG(*xml))
            for (int s : {22, 24, 32, 48, 64}) { juce::Image im(juce::Image::ARGB, s, s, true); { juce::Graphics g(im); d->drawWithin(g, im.getBounds().toFloat(), juce::RectanglePlacement::centred, 1.0f); } icons.push_back(im); }
        ctx = g_main_context_new(); loop = g_main_loop_new(ctx, FALSE);
        thread = std::thread([this] { run(); });
    }
    ~StatusItem() {
        alive->store(false);
        auto* src = g_idle_source_new(); g_source_set_callback(src, [](gpointer l) -> gboolean { g_main_loop_quit(static_cast<GMainLoop*>(l)); return G_SOURCE_REMOVE; }, loop, nullptr);   // also when the loop has not started yet
        g_source_attach(src, ctx); g_source_unref(src);
        if (thread.joinable()) thread.join();
        g_main_loop_unref(loop); g_main_context_unref(ctx);
    }
    StatusItem(const StatusItem&) = delete; StatusItem& operator=(const StatusItem&) = delete;
private:
    static constexpr const char* kXml = R"X(<node><interface name='org.kde.StatusNotifierItem'>
<property name='Category' type='s' access='read'/><property name='Id' type='s' access='read'/><property name='Title' type='s' access='read'/><property name='Status' type='s' access='read'/>
<property name='WindowId' type='i' access='read'/><property name='IconName' type='s' access='read'/><property name='IconPixmap' type='a(iiay)' access='read'/><property name='OverlayIconName' type='s' access='read'/>
<property name='AttentionIconName' type='s' access='read'/><property name='ToolTip' type='(sa(iiay)ss)' access='read'/><property name='ItemIsMenu' type='b' access='read'/><property name='Menu' type='o' access='read'/>
<method name='ContextMenu'><arg type='i' direction='in'/><arg type='i' direction='in'/></method><method name='Activate'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>
<method name='SecondaryActivate'><arg type='i' direction='in'/><arg type='i' direction='in'/></method><method name='Scroll'><arg type='i' direction='in'/><arg type='s' direction='in'/></method>
</interface><interface name='com.canonical.dbusmenu'>
<property name='Version' type='u' access='read'/><property name='TextDirection' type='s' access='read'/><property name='Status' type='s' access='read'/><property name='IconThemePath' type='as' access='read'/>
<method name='GetLayout'><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='as' direction='in'/><arg type='u' direction='out'/><arg type='(ia{sv}av)' direction='out'/></method>
<method name='GetGroupProperties'><arg type='ai' direction='in'/><arg type='as' direction='in'/><arg type='a(ia{sv})' direction='out'/></method>
<method name='GetProperty'><arg type='i' direction='in'/><arg type='s' direction='in'/><arg type='v' direction='out'/></method>
<method name='Event'><arg type='i' direction='in'/><arg type='s' direction='in'/><arg type='v' direction='in'/><arg type='u' direction='in'/></method>
<method name='EventGroup'><arg type='a(isvu)' direction='in'/><arg type='ai' direction='out'/></method>
<method name='AboutToShow'><arg type='i' direction='in'/><arg type='b' direction='out'/></method>
<method name='AboutToShowGroup'><arg type='ai' direction='in'/><arg type='ai' direction='out'/><arg type='ai' direction='out'/></method>
</interface></node>)X";
    void run() {
        g_main_context_push_thread_default(ctx);
        if (auto* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)) {
            auto* info = g_dbus_node_info_new_for_xml(kXml, nullptr); GDBusInterfaceVTable vt{}; vt.method_call = call; vt.get_property = property; guint a = 0, b = 0;
            if (info) { a = g_dbus_connection_register_object(bus, "/StatusNotifierItem", info->interfaces[0], &vt, this, nullptr, nullptr); b = g_dbus_connection_register_object(bus, "/MenuBar", info->interfaces[1], &vt, this, nullptr, nullptr); }
            // every time a tray appears (also after the desktop's panel restarted) the item signs up again
            const guint w = g_bus_watch_name_on_connection(bus, "org.kde.StatusNotifierWatcher", G_BUS_NAME_WATCHER_FLAGS_NONE, [](GDBusConnection* c, const gchar*, const gchar*, gpointer) {
                g_dbus_connection_call(c, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem", g_variant_new("(s)", g_dbus_connection_get_unique_name(c)), nullptr, G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, nullptr, nullptr); }, nullptr, this, nullptr);
            g_main_loop_run(loop);
            g_bus_unwatch_name(w); if (a) g_dbus_connection_unregister_object(bus, a); if (b) g_dbus_connection_unregister_object(bus, b);
            g_dbus_connection_flush_sync(bus, nullptr, nullptr); if (info) g_dbus_node_info_unref(info);
            g_object_unref(bus);
        }
        g_main_context_pop_thread_default(ctx);
    }
    void post(bool show) { juce::MessageManager::callAsync([this, ok = alive, show] { if (!ok->load()) return; if (show) { if (onShow) onShow(); } else if (onQuit) onQuit(); }); }
    GVariant* pixmaps() const {
        GVariantBuilder b; g_variant_builder_init(&b, G_VARIANT_TYPE("a(iiay)"));
        for (const auto& im : icons) {
            const int s = im.getWidth(); std::vector<guint8> d; d.reserve(size_t(s * s * 4));
            for (int y = 0; y < s; ++y) for (int x = 0; x < s; ++x) { const auto c = im.getPixelAt(x, y); d.push_back(c.getAlpha()); d.push_back(c.getRed()); d.push_back(c.getGreen()); d.push_back(c.getBlue()); }   // ARGB, high byte first
            g_variant_builder_add(&b, "(ii@ay)", s, s, g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, d.data(), d.size(), 1));
        }
        return g_variant_builder_end(&b);
    }
    static GVariant* property(GDBusConnection*, const gchar*, const gchar*, const gchar* iface, const gchar* p, GError** e, gpointer u) {
        auto* o = static_cast<StatusItem*>(u); const juce::String n(p);
        if (juce::String(iface).endsWith("dbusmenu")) {
            if (n == "Version") return g_variant_new_uint32(3);
            if (n == "TextDirection") return g_variant_new_string("ltr");
            if (n == "Status") return g_variant_new_string("normal");
            if (n == "IconThemePath") return g_variant_new_strv(nullptr, 0);
        }
        if (n == "Category") return g_variant_new_string("Hardware");
        if (n == "Id" || n == "Title") return g_variant_new_string("WhiskerMix");
        if (n == "Status") return g_variant_new_string("Active");
        if (n == "WindowId") return g_variant_new_int32(0);
        if (n == "IconPixmap") return o->pixmaps();
        if (n == "ToolTip") return g_variant_new("(s@a(iiay)ss)", "", g_variant_new_array(G_VARIANT_TYPE("(iiay)"), nullptr, 0), "WhiskerMix", "Click to open the mixer");
        if (n == "ItemIsMenu") return g_variant_new_boolean(FALSE);
        if (n == "Menu") return g_variant_new_object_path("/MenuBar");
        if (n.endsWith("IconName")) return g_variant_new_string("");
        g_set_error(e, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "no such property"); return nullptr;
    }
    static GVariant* itemProps(int id) {   // 0 = the menu itself, 1 = Open, 2 = line, 3 = Quit
        GVariantBuilder b; g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
        if (id == 0) g_variant_builder_add(&b, "{sv}", "children-display", g_variant_new_string("submenu"));
        if (id == 2) g_variant_builder_add(&b, "{sv}", "type", g_variant_new_string("separator"));
        if (id == 1) g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string("Open WhiskerMix"));
        if (id == 3) g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string("Quit WhiskerMix"));
        return g_variant_builder_end(&b);
    }
    static GVariant* layout(int id, bool children) {
        GVariantBuilder c; g_variant_builder_init(&c, G_VARIANT_TYPE("av")); if (id == 0 && children) for (int k = 1; k <= 3; ++k) g_variant_builder_add(&c, "v", layout(k, false));
        return g_variant_new("(i@a{sv}av)", id, itemProps(id), &c);
    }
    void picked(int id, const char* what) { if (!g_strcmp0(what, "clicked") && (id == 1 || id == 3)) post(id == 1); }
    static void call(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method, GVariant* in, GDBusMethodInvocation* inv, gpointer u) {
        auto* o = static_cast<StatusItem*>(u); const juce::String m(method); GVariant* out = nullptr; const GVariantType* ints = G_VARIANT_TYPE("i");
        if (m == "Activate" || m == "SecondaryActivate") o->post(true);
        else if (m == "GetLayout") { gint32 id = 0, depth = -1; g_variant_get(in, "(iias)", &id, &depth, nullptr); if (id < 0 || id > 3) id = 0; out = g_variant_new("(u@(ia{sv}av))", 1u, layout(id, depth != 0)); }
        else if (m == "GetGroupProperties") {
            GVariantIter* it = nullptr; g_variant_get(in, "(aias)", &it, nullptr); GVariantBuilder b; g_variant_builder_init(&b, G_VARIANT_TYPE("a(ia{sv})")); gint32 id; bool any = false;
            while (g_variant_iter_next(it, "i", &id)) { any = true; if (id >= 0 && id <= 3) g_variant_builder_add(&b, "(i@a{sv})", id, itemProps(id)); }
            if (!any) for (int k = 0; k <= 3; ++k) g_variant_builder_add(&b, "(i@a{sv})", k, itemProps(k));   // an empty list asks for all
            g_variant_iter_free(it); out = g_variant_new("(a(ia{sv}))", &b);
        } else if (m == "GetProperty") {
            gint32 id = 0; const gchar* p = nullptr; g_variant_get(in, "(i&s)", &id, &p); auto* all = g_variant_ref_sink(itemProps(id)); auto* v = g_variant_lookup_value(all, p, nullptr);
            out = g_variant_new("(v)", v ? v : g_variant_new_string("")); if (v) g_variant_unref(v); g_variant_unref(all);
        } else if (m == "Event") { gint32 id = 0; const gchar* what = nullptr; g_variant_get(in, "(i&svu)", &id, &what, nullptr, nullptr); o->picked(id, what); }
        else if (m == "EventGroup") {
            GVariantIter* it = nullptr; g_variant_get(in, "(a(isvu))", &it); gint32 id; const gchar* what; while (g_variant_iter_next(it, "(i&svu)", &id, &what, nullptr, nullptr)) o->picked(id, what);
            g_variant_iter_free(it); out = g_variant_new("(@ai)", g_variant_new_array(ints, nullptr, 0));
        } else if (m == "AboutToShow") out = g_variant_new("(b)", FALSE);
        else if (m == "AboutToShowGroup") out = g_variant_new("(@ai@ai)", g_variant_new_array(ints, nullptr, 0), g_variant_new_array(ints, nullptr, 0));
        g_dbus_method_invocation_return_value(inv, out);
    }
    std::vector<juce::Image> icons; GMainContext* ctx = nullptr; GMainLoop* loop = nullptr; std::thread thread; std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
};
}  // namespace wmui
