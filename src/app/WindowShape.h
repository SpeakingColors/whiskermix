// The window and its shape on Linux: the window manager resizes the window, so it has to know the proportions before it starts, and the drawing has
// to follow whatever size the window really gets.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
namespace wmui {
void keepShape(juce::ComponentPeer&, int w, int h);   // every size hint JUCE writes for this window from now on also says w : h
// JUCE ignores size reports that are older than its own last request. When the window manager turned that request down (it does while you drag an
// edge) no newer report comes, and the drawing keeps a size the window does not have: a black strip. This compares the two and, when they differ,
// has JUCE read the real size. True = they differed.
bool followWindow(juce::ComponentPeer&);
}
