// Keeps the window above the others on Linux without making it anew (JUCE takes the window down and builds it again, which flashes): asks the
// window manager with the standard _NET_WM_STATE message. KDE, GNOME and most others follow it, also for X11 programs on Wayland.
#pragma once
namespace wmui {
inline bool& dialogOpen() { static bool b = false; return b; }   // a file window of the system is open: it is not ours, and would hide behind a window that stays on top
bool stayOnTop(void* nativeWindow, bool on);   // false = could not ask
bool keepShape(void* nativeWindow, int w, int h);   // the window manager keeps w : h while the window is resized; asked again after each size change, JUCE writes its own hints over it
bool filledByDesktop(void* nativeWindow);   // maximised (also in one direction only) or full screen: that shape is the desktop's, leave it
bool menuProperties(void* nativeWindow, const char* busName, const char* path);   // tells KWin where the menu of this window is on D-Bus
}
