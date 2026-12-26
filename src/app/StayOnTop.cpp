#include "StayOnTop.h"
#include <X11/Xlib.h>
#include <cstdint>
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
}  // namespace wmui
