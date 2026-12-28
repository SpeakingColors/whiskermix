#include "StayOnTop.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
namespace wmui {
bool stayOnTop(void* nativeWindow, bool on) {
    static void* lib = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL); if (!lib || !nativeWindow) return false;
    const auto open = reinterpret_cast<decltype(&XOpenDisplay)>(dlsym(lib, "XOpenDisplay")); const auto atom = reinterpret_cast<decltype(&XInternAtom)>(dlsym(lib, "XInternAtom"));
    const auto send = reinterpret_cast<decltype(&XSendEvent)>(dlsym(lib, "XSendEvent")); const auto close = reinterpret_cast<decltype(&XCloseDisplay)>(dlsym(lib, "XCloseDisplay"));
    if (!open || !atom || !send || !close) return false;
    Display* d = open(nullptr); if (!d) return false;
    XEvent e{}; e.xclient.type = ClientMessage; e.xclient.window = Window(reinterpret_cast<uintptr_t>(nativeWindow)); e.xclient.message_type = atom(d, "_NET_WM_STATE", False); e.xclient.format = 32;
    e.xclient.data.l[0] = on ? 1 : 0; e.xclient.data.l[1] = long(atom(d, "_NET_WM_STATE_ABOVE", False)); e.xclient.data.l[3] = 1;   // add or remove; from a normal program
    const bool ok = send(d, DefaultRootWindow(d), False, SubstructureRedirectMask | SubstructureNotifyMask, &e) != 0; close(d); return ok;   // closing sends it off
}
bool keepShape(void* nativeWindow, int w, int h) {
    static void* lib = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL); if (!lib || !nativeWindow) return false;
    const auto open = reinterpret_cast<decltype(&XOpenDisplay)>(dlsym(lib, "XOpenDisplay")); const auto get = reinterpret_cast<decltype(&XGetWMNormalHints)>(dlsym(lib, "XGetWMNormalHints"));
    const auto set = reinterpret_cast<decltype(&XSetWMNormalHints)>(dlsym(lib, "XSetWMNormalHints")); const auto close = reinterpret_cast<decltype(&XCloseDisplay)>(dlsym(lib, "XCloseDisplay"));
    if (!open || !get || !set || !close) return false;
    Display* d = open(nullptr); if (!d) return false;
    const auto win = Window(reinterpret_cast<uintptr_t>(nativeWindow)); XSizeHints n{}; long given = 0; if (!get(d, win, &n, &given)) n = XSizeHints{};
    if (!(n.flags & PAspect) || n.min_aspect.x != w || n.min_aspect.y != h) { n.flags |= PAspect; n.min_aspect.x = n.max_aspect.x = w; n.min_aspect.y = n.max_aspect.y = h; set(d, win, &n); }
    close(d); return true;
}
bool filledByDesktop(void* nativeWindow) {
    static void* lib = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL); if (!lib || !nativeWindow) return false;
    const auto open = reinterpret_cast<decltype(&XOpenDisplay)>(dlsym(lib, "XOpenDisplay")); const auto atom = reinterpret_cast<decltype(&XInternAtom)>(dlsym(lib, "XInternAtom"));
    const auto get = reinterpret_cast<decltype(&XGetWindowProperty)>(dlsym(lib, "XGetWindowProperty")); const auto fr = reinterpret_cast<decltype(&XFree)>(dlsym(lib, "XFree"));
    const auto close = reinterpret_cast<decltype(&XCloseDisplay)>(dlsym(lib, "XCloseDisplay")); if (!open || !atom || !get || !fr || !close) return false;
    Display* d = open(nullptr); if (!d) return false;
    Atom type = 0; int fmt = 0; unsigned long n = 0, left = 0; unsigned char* p = nullptr; bool yes = false;
    if (get(d, Window(reinterpret_cast<uintptr_t>(nativeWindow)), atom(d, "_NET_WM_STATE", False), 0, 64, False, 4 /* XA_ATOM */, &type, &fmt, &n, &left, &p) == Success && p) {
        const Atom v = atom(d, "_NET_WM_STATE_MAXIMIZED_VERT", False), h = atom(d, "_NET_WM_STATE_MAXIMIZED_HORZ", False), f = atom(d, "_NET_WM_STATE_FULLSCREEN", False);
        if (fmt == 32) for (unsigned long i = 0; i < n; ++i) { const Atom a = reinterpret_cast<Atom*>(p)[i]; yes = yes || a == v || a == h || a == f; }
        fr(p);
    }
    close(d); return yes;
}
bool menuProperties(void* nativeWindow, const char* busName, const char* path) {
    static void* lib = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL); if (!lib || !nativeWindow || !busName) return false;
    const auto open = reinterpret_cast<decltype(&XOpenDisplay)>(dlsym(lib, "XOpenDisplay")); const auto atom = reinterpret_cast<decltype(&XInternAtom)>(dlsym(lib, "XInternAtom"));
    const auto set = reinterpret_cast<decltype(&XChangeProperty)>(dlsym(lib, "XChangeProperty")); const auto close = reinterpret_cast<decltype(&XCloseDisplay)>(dlsym(lib, "XCloseDisplay"));
    if (!open || !atom || !set || !close) return false;
    Display* d = open(nullptr); if (!d) return false;
    const auto w = Window(reinterpret_cast<uintptr_t>(nativeWindow)); const Atom string = 31;   // XA_STRING
    auto put = [&](const char* name, const char* v) { set(d, w, atom(d, name, False), string, 8, PropModeReplace, reinterpret_cast<const unsigned char*>(v), int(std::strlen(v))); };
    put("_KDE_NET_WM_APPMENU_SERVICE_NAME", busName); put("_KDE_NET_WM_APPMENU_OBJECT_PATH", path); close(d); return true;
}
}  // namespace wmui
