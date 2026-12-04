// Volume pop-up: a small window in the top-left corner of the screen that shows the playing monitor's volume for two seconds after a volume key,
// Mute or Dim (key listener or the wm-monitor pipe), also while WhiskerMix is behind other windows. Idea and look after totalmix-volume-control's
// volume indicator (github.com/fgimian/totalmix-volume-control, MIT): dB readout and bar, orange while dimmed, 40 px from the corner, 2 s.
// It never takes the keyboard focus or mouse clicks. On Linux it is an X11 override-redirect window (JUCE "temporary" window); under Wayland it
// goes through XWayland. Steam Gaming Mode (gamescope) may not show it over a game.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "MixerView.h"
#include "../mixer/RemoteOsc.h"

namespace wmui {

class VolumePopup : public juce::Component, private juce::Timer {
public:
    VolumePopup() { setSize(300, 96); setInterceptsMouseClicks(false, false); setWantsKeyboardFocus(false); }
    ~VolumePopup() override { if (isOnDesktop()) removeFromDesktop(); }
    // name: the monitor ("Main"); db: its volume; dim / mute: its state.
    void show(const juce::String& name, float db, bool dim, bool mute) {
        monitor = name; volDb = db; dimmed = dim; muted = mute;
        if (!isOnDesktop()) {
            addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses | juce::ComponentPeer::windowIgnoresMouseClicks);
            setAlwaysOnTop(true);
        }
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
            const auto a = d->userArea;
            setTopLeftPosition(a.getX() + 40, a.getY() + 40);
        }
        setVisible(true); toFront(false); repaint();
        startTimer(2000);
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff1e2328)); g.fillRoundedRectangle(r, 10.0f);
        g.setColour(col::line); g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
        auto in = r.reduced(16.0f, 10.0f);
        g.setFont(juce::FontOptions(13.0f)); g.setColour(col::title);
        g.drawText("WhiskerMix  " + monitor, in.removeFromTop(18.0f), juce::Justification::centredLeft);
        const juce::Colour accent = muted ? col::pink : dimmed ? col::orange : col::text;
        g.setColour(accent); g.setFont(juce::FontOptions(30.0f, juce::Font::bold));
        juce::String t = volDb <= -119.5f ? juce::String("off") : juce::String(volDb, 1) + " dB";
        if (muted) t << "  muted"; else if (dimmed) t << "  dim";
        g.drawText(t, in.removeFromTop(40.0f), juce::Justification::centredLeft);
        auto bar = in.removeFromTop(8.0f);
        g.setColour(juce::Colour(0xff333333)); g.fillRoundedRectangle(bar, 3.0f);
        const float f = wm::mixer::dbToOscFader(volDb);   // same travel as a TotalMix fader
        g.setColour(muted ? col::pink.darker(0.6f) : dimmed ? juce::Colour(0xff996500) : juce::Colour(0xff999999));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * f), 3.0f);
    }
private:
    void timerCallback() override { stopTimer(); setVisible(false); }
    juce::String monitor; float volDb = 0.0f; bool dimmed = false, muted = false;
};

}  // namespace wmui
