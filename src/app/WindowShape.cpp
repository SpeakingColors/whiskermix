// The window and its shape on Linux. See WindowShape.h.
#include "WindowShape.h"   // JUCE before X11: X11 defines everyday words
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/extensions/XShm.h>
#include <X11/Xresource.h>
#include <X11/cursorfont.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/extensions/Xinerama.h>
#include <X11/extensions/Xrandr.h>
#include <X11/XKBlib.h>
#include <juce_gui_basics/native/juce_XSymbols_linux.h>

namespace wmui {
namespace {
decltype(juce::X11Symbols::xSetWMNormalHints) realHints = nullptr; ::Window shaped = 0; int ratioW = 1, ratioH = 1;
void hintsWithShape(::Display* d, ::Window w, XSizeHints* h) {
    if (h && w == shaped) { h->flags |= PAspect; h->min_aspect.x = ratioW; h->min_aspect.y = ratioH; h->max_aspect.x = 8; h->max_aspect.y = 1;   // wider is welcome, narrower than the mixer is not
        }
    realHints(d, w, h);
}
}  // namespace

void keepShape(juce::ComponentPeer& p, int w, int h) {
    auto* x = juce::X11Symbols::getInstance(); if (!realHints) { realHints = x->xSetWMNormalHints; x->xSetWMNormalHints = hintsWithShape; }
    shaped = ::Window(p.getNativeHandle()); ratioW = w; ratioH = h;
}

bool followWindow(juce::ComponentPeer& p) {
    auto* x = juce::X11Symbols::getInstance(); const auto win = ::Window(p.getNativeHandle()); if (!win) return false;
    static ::Display* d = x->xOpenDisplay(nullptr); if (!d) return false;   // a line of its own: the answer never waits behind a request of ours
    ::Window root = 0; int px = 0, py = 0; unsigned w = 0, h = 0, border = 0, depth = 0; if (!x->xGetGeometry(d, win, &root, &px, &py, &w, &h, &border, &depth) || !w || !h) return false;
    const auto is = (p.getComponent().getBounds().toDouble() * p.getPlatformScaleFactor()).toNearestInt();
    if (std::abs(is.getWidth() - int(w)) <= 2 && std::abs(is.getHeight() - int(h)) <= 2) return false;
    XEvent e{}; e.xconfigure.type = ConfigureNotify; e.xconfigure.event = win; e.xconfigure.window = win; e.xconfigure.x = px; e.xconfigure.y = py; e.xconfigure.width = int(w); e.xconfigure.height = int(h);
    x->xSendEvent(d, win, False, StructureNotifyMask, &e); x->xSync(d, False); return true;
}
}  // namespace wmui
