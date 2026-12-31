// The approved mockup's frame, ported natively (no web view): wood cheeks, cat logo, title, page tabs, workspace row,
// "100%" size button. Everything is laid out in the mockup's own pixel coordinates (design size 1082 x 931) and the whole
// window scales; a window wider or taller than the mockup gives the pages more room (more strips), the size of things stays. A click on a wood cheek or the 100% button returns to 100%.
// Numbers come from the mockup page measured in a browser (tools/mockup_measure.py).
#pragma once
#include "CatHead.h"
#include "BinaryData.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "AppView.h"
#include "MockKit.h"

namespace wmui {

class MockFrame : public juce::Component, private juce::Timer {
public:
    std::function<void()> resetSize;   // asks the window for 100%
    std::function<void(int)> setSizePercent;   // a size in percent; 0 = as big as the screen allows
    explicit MockFrame(AppView& a) : app(a) {
        app.setChromeless(true); addAndMakeVisible(app);
        static const char* names[6] = {"Mixer", "Routing", "MIDI hub", "Pulse 16", "FX", "Settings"};
        static const int widths[6] = {61, 73, 80, 76, 44, 76};
        for (int i = 0; i < 6; ++i) {
            auto* b = tabsBtn.add(new MockButton(names[i])); b->fill = juce::Colours::transparentBlack; b->edge = juce::Colours::transparentBlack; b->textCol = mock::mute;
            b->radius = 6.0f; b->fontSize = 12.0f; b->bold = true; tabW[i] = widths[i];
            b->onClick = [this, i] { showPage(i); }; b->setTooltip(juce::String("Open ") + names[i]); addAndMakeVisible(b);
        }
        auto mk = [this](MockButton& b, const juce::String& t, const char* tip, std::function<void()> f) { b.setButtonText(t); b.setTooltip(tip); b.onClick = std::move(f); addAndMakeVisible(b); };
        mk(sizeB, juce::CharPointer_UTF8("\xE2\xA4\xA1 100%"), "Window size: pick one here, drag any edge, or press Ctrl and + or -. It is remembered", [this] {
            juce::Component::SafePointer<MockFrame> safe(this); juce::PopupMenu m; for (int p : {60, 75, 90, 100, 110, 125, 150, 175, 200}) m.addItem(p, juce::String(p) + "%", true, p == pct); m.addSeparator(); m.addItem(1, "Fit the screen");
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&sizeB), [safe](int r) { if (safe && r > 0 && safe->setSizePercent) safe->setSizePercent(r == 1 ? 0 : r); }); });
        app.onZoom = [this](int d) { if (!setSizePercent) return; static const int st[] = {60, 75, 90, 100, 110, 125, 150, 175, 200}; int p = 100;
            if (d > 0) { p = 200; for (int x : st) if (x > pct) { p = x; break; } } else if (d < 0) { p = 60; for (int x : st) if (x < pct) p = x; } setSizePercent(p); };
        sizeB.fill = juce::Colours::transparentBlack; sizeB.edge = mock::tc(0xff6a6f7a); sizeB.textCol = mock::tc(0xffcfccc4); sizeB.radius = 15.0f;
        mk(topB, "Stay on top", "Keeps WhiskerMix above your other windows, so you see the meters while you play in your DAW. Click again to switch it off", [this] { app.setAlwaysTop(wm::mixer::settings().getOpt("alwaysTop", 0) < 0.5f); refreshQuick(); });
        topB.fill = juce::Colours::transparentBlack; topB.edge = mock::tc(0xff6a6f7a); topB.textCol = mock::tc(0xffcfccc4); topB.radius = 15.0f; topB.setWantsKeyboardFocus(false); topB.fillOn = mock::aqua; topB.textOn = juce::Colours::black;
        mk(infoB, "i", "What this plugin does", [this] { app.showAbout(); }); mk(gearB, juce::CharPointer_UTF8("\xE2\x9A\x99"), "Settings: MIDI, I/O, controller maps, help", [this] { app.showOptionsMenu(&gearB); });
        for (auto* b : {&infoB, &gearB}) { b->circle = true; b->fill = mock::btn; b->fontSize = 14.0f; b->bold = true; }
        mk(wsB, juce::CharPointer_UTF8("\xF0\x9F\x92\xBE Workspace: Studio main \xE2\x96\xBE"), "Pick a saved workspace (snapshot)", [this] { app.showSnapshotMenu(&wsB); });
        wsB.edge = mock::aqua; wsB.radius = 6.0f; wsB.fontSize = 12.0f;
        for (int i = 0; i < 5; ++i) {
            auto* q = quick.add(new MockButton(juce::String(i + 1))); q->setTooltip("Quick workspace " + juce::String(i + 1) + " (click to recall, shift-click to store)");
            q->onClick = [this, i] { app.quickSlot(i, juce::ModifierKeys::currentModifiers.isShiftDown()); refreshQuick(); }; addAndMakeVisible(q);
        }
        mk(saveB, "Save", "Save the workspace to a .wmix file", [this] { app.doSave(); }); mk(loadB, juce::CharPointer_UTF8("Load\xE2\x80\xA6"), "Open a .wmix workspace file", [this] { app.doLoad(); });
        for (auto* b : {&saveB, &loadB}) { b->fill = mock::btn; b->radius = 7.0f; b->bold = true; }
        mk(undoB, juce::CharPointer_UTF8("\xE2\x86\xB6"), "Undo", [this] { app.doUndo(); }); mk(redoB, juce::CharPointer_UTF8("\xE2\x86\xB7"), "Redo", [this] { app.doRedo(); });
        for (auto* b : {&undoB, &redoB}) b->fontSize = 14.0f;
        for (int k = 0; k < 2; ++k) {   // FX tab: channel FX or the FX bus (reverb and echo)
            auto* b = fxSubB.add(new MockButton(k == 0 ? "Channel FX" : juce::String(juce::CharPointer_UTF8("Reverb \xC2\xB7 Echo"))));
            b->setTooltip(k == 0 ? "EQ, dynamics and the effect chain of the selected channel" : "The FX bus: reverb and echo every channel can send to");
            b->fill = mock::btn; b->radius = 7.0f; b->bold = true; b->fillOn = mock::aqua; b->textOn = juce::Colours::black;
            b->onClick = [this, k] { app.showFxSub(k); layoutPage(); }; addChildComponent(b);
        }
        app.openPage = [this](int p) { showPage(p); };
        showPage(0); refreshQuick(); startTimerHz(8);
    }
    bool keyPressed(const juce::KeyPress& k) override { return app.keyPressed(k); }   // also when a button of the top bar has the focus
    void showPage(int i) { page = i; app.showPage(i); layoutPage(); for (int k = 0; k < tabsBtn.size(); ++k) tabsBtn[k]->setToggleState(k == i, juce::dontSendNotification); repaint(); }
    // Our own boxes and the system's file windows must not open behind a mixer that stays on top: it steps down while one is up.
    void topStep() {
#if defined(__linux__) && !defined(WM_JUCE_AUDIO)
        bool box = dialogOpen(); for (int i = 0; i < juce::Component::getNumCurrentlyModalComponents(); ++i) box = box || dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent(i)) != nullptr;
        if (box == boxWas) return;
        boxWas = box; if (wm::mixer::settings().getOpt("alwaysTop", 0) > 0.5f && app.onAlwaysOnTop) app.onAlwaysOnTop(!box);
#endif
    }
    bool boxWas = false;
    void timerCallback() override { topStep(); refreshQuick(); auto t = juce::String(juce::CharPointer_UTF8("\xF0\x9F\x92\xBE Workspace: ")) + app.workspaceName() + juce::String(juce::CharPointer_UTF8(" \xE2\x96\xBE")); if (t != wsB.getButtonText()) wsB.setButtonText(t); }
    void refreshQuick() { for (int i = 0; i < quick.size(); ++i) quick[i]->setToggleState(i == app.currentSlot(), juce::dontSendNotification); undoB.setEnabled(app.canUndo()); redoB.setEnabled(app.canRedo()); topB.setToggleState(wm::mixer::settings().getOpt("alwaysTop", 0) > 0.5f, juce::dontSendNotification); }
    int currentPage() const { return page; }
    int percent() const { return pct; }
    void setPercent(int p) { if (p != pct) { pct = p; sizeB.setButtonText(juce::String(juce::CharPointer_UTF8("\xE2\xA4\xA1 ")) + juce::String(p) + "%"); } }
    void paint(juce::Graphics& g) override {
        using namespace mock;
        // everything below is drawn in design pixels (the frame is scaled by the window)
        // The body colour and the wood cheeks are painted by the window (ScaledHost), out to its real edges.
        // logo: the Studio 87 cat head
        wmlogo::draw(g, {55.0f, 21.0f, 36.0f, 34.0f}, mock::tc(0xff0e0d0c), mock::tc(0xfff4efe6), 22.0f);
        // title
        g.setColour(ink); { juce::Font f(mock::fs(19.0f), juce::Font::bold); f.setExtraKerningFactor(0.08f); g.setFont(f); g.drawText("WHISKERMIX", 102, 22, 160, 21, juce::Justification::centredLeft, false); }
        g.setColour(mute); g.setFont(mock::font(mock::fs(10.0f))); g.drawFittedText(juce::CharPointer_UTF8("studio hub \xC2\xB7 mixer + MIDI hub"), 102, 42, 164, 13, juce::Justification::centredLeft, 1, 0.7f);
        // nav pill
        g.setColour(dark); g.fillRoundedRectangle(270.0f, 18.0f, 436.0f, 40.0f, 8.0f); g.setColour(line); g.drawRoundedRectangle(270.5f, 18.5f, 435.0f, 39.0f, 8.0f, 1.0f);
    }
    void resized() override {
        using namespace mock;
        int x = 275; for (int i = 0; i < tabsBtn.size(); ++i) { tabsBtn[i]->setBounds(x, 23, tabW[i], 30); x += tabW[i] + 3; }
        const int more = juce::jmax(0, getWidth() - kW);   // these stay at the right edge
        topB.setBounds(782 + more, 23, 90, 30); sizeB.setBounds(881 + more, 23, 59, 30); infoB.setBounds(958 + more, 22, 32, 32); gearB.setBounds(996 + more, 22, 32, 32);
        wsB.setBounds(54, 64, 187, 28); for (int i = 0; i < 5; ++i) quick[i]->setBounds(244 + 29 * i, 64, 26, 28);
        saveB.setBounds(389, 64, 48, 28); loadB.setBounds(441, 64, 59, 28); undoB.setBounds(502, 64, 30, 28); redoB.setBounds(535, 64, 30, 28);
        layoutPage();
    }
    void layoutPage() {
        using namespace mock;
        const bool pulse = page == 3 || page == 5;   // Pulse 16 and Settings have no workspace row in the mockup
        for (int k = 0; k < fxSubB.size(); ++k) { fxSubB[k]->setVisible(page == 4); fxSubB[k]->setToggleState(app.fxSubPage() == k, juce::dontSendNotification); fxSubB[k]->setBounds(580 + k * 104, 64, 100, 28); }
        wsB.setVisible(!pulse); saveB.setVisible(!pulse); loadB.setVisible(!pulse); undoB.setVisible(!pulse); redoB.setVisible(!pulse); for (auto* q : quick) q->setVisible(!pulse);
        const int y = pulse ? 66 : kContentY;
        app.setBounds(kCheek + kPadX, y, juce::jmax(kW, getWidth()) - 2 * (kCheek + kPadX), juce::jmax(kH, getHeight()) - y - 18);
    }
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::NormalCursor; }
    // Wood cheeks: the walnut images shared with cat-ui (one image per side, stretched to the cheek, thin dark inner edge).
    static const juce::Image& woodImage(bool left) {
        static const juce::Image l = juce::ImageFileFormat::loadFrom(BinaryData::woodleft_jpg, size_t(BinaryData::woodleft_jpgSize));
        static const juce::Image r = juce::ImageFileFormat::loadFrom(BinaryData::woodright_jpg, size_t(BinaryData::woodright_jpgSize));
        return left ? l : r;
    }
    static void wood(juce::Graphics& g, juce::Rectangle<float> r, bool left) {
        const auto& img = woodImage(left);
        if (img.isValid()) g.drawImage(img, r, juce::RectanglePlacement::stretchToFit);
        else { g.setColour(juce::Colour(0xff4a2d17)); g.fillRect(r); }   // the images could not be read: plain walnut colour
        g.setColour(juce::Colours::black.withAlpha(0.6f)); g.fillRect(left ? r.withLeft(r.getRight() - 1.0f) : r.withWidth(1.0f));
    }
private:
    AppView& app; int page = 0, pct = 100; int tabW[6] = {}; juce::OwnedArray<MockButton> fxSubB;
    juce::OwnedArray<MockButton> tabsBtn, quick; MockButton topB, sizeB, infoB, gearB, wsB, saveB, loadB, undoB, redoB;
};

// Window content: scales the frame to the window. The scale is what the mockup size needs; what is left over in one direction makes the frame itself wider or taller, so no window shape leaves empty bands.
class ScaledHost : public juce::Component {
public:
    explicit ScaledHost(AppView& a) : frame(a) { frame.setInterceptsMouseClicks(false, true); addAndMakeVisible(frame); frame.setSize(mock::kW, mock::kH); }
    void resized() override {
        s = juce::jmin(float(getWidth()) / mock::kW, float(getHeight()) / mock::kH);
        if (s <= 0.0f) return;
        const int w = juce::jmax(mock::kW, int(float(getWidth()) / s + 0.01f)), h = juce::jmax(mock::kH, int(float(getHeight()) / s + 0.01f));
        frame.setSize(w - mock::kW <= 3 ? mock::kW : w, h - mock::kH <= 3 ? mock::kH : h);
        frame.setTransform(juce::AffineTransform::scale(s).translated((float(getWidth()) - float(frame.getWidth()) * s) / 2, (float(getHeight()) - float(frame.getHeight()) * s) / 2));
        frame.setPercent(int(std::lround(s * 100.0f)));
    }
    // The cheeks stand at the window's own edges and the body fills everything between them, so no window shape (maximised, half screen) shows bars.
    void paint(juce::Graphics& g) override {
        g.fillAll(mock::body); const auto r = getLocalBounds().toFloat(); const float c = mock::kCheek * s;
        MockFrame::wood(g, r.withWidth(c), true); MockFrame::wood(g, r.withLeft(r.getRight() - c), false);
    }
    void mouseUp(const juce::MouseEvent& e) override {   // wood cheek click = 100%
        const float c = mock::kCheek * s; if (!e.mouseWasDraggedSinceMouseDown() && (float(e.x) < c || float(e.x) >= float(getWidth()) - c) && frame.resetSize) frame.resetSize();
    }
    MockFrame frame; float s = 1.0f;
};
}  // namespace wmui
