// The approved mockup's frame, ported natively (no web view): wood cheeks, cat logo, title, page tabs, workspace row,
// "100%" size button. Everything is laid out in the mockup's own pixel coordinates (design size 1082 x 931) and the whole
// window scales with the aspect kept; a click on a wood cheek or the 100% button returns to 100%.
// Numbers come from the mockup page measured in a browser (tools/mockup_measure.py).
#pragma once
#include "BinaryData.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "AppView.h"
#include "MockKit.h"

namespace wmui {

class MockFrame : public juce::Component, private juce::Timer {
public:
    std::function<void()> resetSize;   // asks the window for 100%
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
        mk(sizeB, juce::CharPointer_UTF8("\xE2\xA4\xA1 100%"), "UI size: drag any corner or edge to resize (aspect ratio kept); click to reset to 100%", [this] { if (resetSize) resetSize(); });
        sizeB.fill = juce::Colours::transparentBlack; sizeB.edge = juce::Colour(0xff6a6f7a); sizeB.textCol = juce::Colour(0xffcfccc4); sizeB.radius = 15.0f;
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
    void showPage(int i) { page = i; app.showPage(i); layoutPage(); for (int k = 0; k < tabsBtn.size(); ++k) tabsBtn[k]->setToggleState(k == i, juce::dontSendNotification); repaint(); }
    void timerCallback() override { refreshQuick(); auto t = juce::String(juce::CharPointer_UTF8("\xF0\x9F\x92\xBE Workspace: ")) + app.workspaceName() + juce::String(juce::CharPointer_UTF8(" \xE2\x96\xBE")); if (t != wsB.getButtonText()) wsB.setButtonText(t); }
    void refreshQuick() { for (int i = 0; i < quick.size(); ++i) quick[i]->setToggleState(i == app.currentSlot(), juce::dontSendNotification); undoB.setEnabled(app.canUndo()); redoB.setEnabled(app.canRedo()); }
    void setPercent(int p) { if (p != pct) { pct = p; sizeB.setButtonText(juce::String(juce::CharPointer_UTF8("\xE2\xA4\xA1 ")) + juce::String(p) + "%"); } }
    void paint(juce::Graphics& g) override {
        using namespace mock;
        g.fillAll(outer);
        // everything below is drawn in design pixels (the frame is scaled by the window)
        g.setColour(body); g.fillRect(kCheek, 0, kW - 2 * kCheek, kH);
        wood(g, 0, true); wood(g, kW - kCheek, false);
        // logo
        juce::Path head; auto P = [](float x, float y) { return juce::Point<float>(54.0f + x * 38.0f / 40.0f, 24.0f + y * 28.0f / 30.0f); };
        head.startNewSubPath(P(5, 26)); for (auto pt : {P(5, 10), P(10, 4), P(14, 10), P(26, 10), P(30, 4), P(35, 10), P(35, 26)}) head.lineTo(pt);
        g.setColour(aqua); g.strokePath(head, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path wh; for (auto seg : {std::array<juce::Point<float>, 2>{P(2, 16), P(14, 18)}, {P(2, 21), P(14, 20)}, {P(38, 16), P(26, 18)}, {P(38, 21), P(26, 20)}}) { wh.startNewSubPath(seg[0]); wh.lineTo(seg[1]); }
        g.setColour(orange); g.strokePath(wh, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        // title
        g.setColour(ink); { juce::Font f(19.0f, juce::Font::bold); f.setExtraKerningFactor(0.08f); g.setFont(f); g.drawText("WHISKERMIX", 102, 22, 160, 21, juce::Justification::centredLeft, false); }
        g.setColour(mute); g.setFont(10.0f); g.drawText(juce::CharPointer_UTF8("studio hub \xC2\xB7 mixer + MIDI hub"), 102, 43, 160, 11, juce::Justification::centredLeft, false);
        // nav pill
        g.setColour(dark); g.fillRoundedRectangle(270.0f, 18.0f, 436.0f, 40.0f, 8.0f); g.setColour(line); g.drawRoundedRectangle(270.5f, 18.5f, 435.0f, 39.0f, 8.0f, 1.0f);
    }
    void resized() override {
        using namespace mock;
        int x = 275; for (int i = 0; i < tabsBtn.size(); ++i) { tabsBtn[i]->setBounds(x, 23, tabW[i], 30); x += tabW[i] + 3; }
        sizeB.setBounds(881, 23, 59, 30); infoB.setBounds(958, 22, 32, 32); gearB.setBounds(996, 22, 32, 32);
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
        app.setBounds(kCheek + kPadX, y, kW - 2 * (kCheek + kPadX), kH - y - 18);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!e.mouseWasDraggedSinceMouseDown() && (e.x < mock::kCheek || e.x >= mock::kW - mock::kCheek) && resetSize) resetSize();   // wood cheek click = 100%
    }
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::NormalCursor; }
private:
    // Wood cheeks: the walnut images shared with cat-ui (one image per side, stretched to the cheek, thin dark edge). The outer corners are rounded.
    static const juce::Image& woodImage(bool left) {
        static const juce::Image l = juce::ImageFileFormat::loadFrom(BinaryData::woodleft_jpg, size_t(BinaryData::woodleft_jpgSize));
        static const juce::Image r = juce::ImageFileFormat::loadFrom(BinaryData::woodright_jpg, size_t(BinaryData::woodright_jpgSize));
        return left ? l : r;
    }
    static void wood(juce::Graphics& g, int x, bool left) {
        juce::Path clip; clip.addRoundedRectangle(float(x), 0.0f, float(mock::kCheek), float(mock::kH), 6.0f, 6.0f, left, !left, left, !left);
        juce::Graphics::ScopedSaveState s(g); g.reduceClipRegion(clip);
        const juce::Rectangle<int> r(x, 0, mock::kCheek, mock::kH);
        const auto& img = woodImage(left);
        if (img.isValid()) g.drawImage(img, r.toFloat(), juce::RectanglePlacement::stretchToFit);
        else {   // the images could not be read: plain walnut colours
            juce::ColourGradient cg(juce::Colour(0xff3d2210), float(x), 0.0f, juce::Colour(0xff3d2210), float(x + mock::kCheek), 0.0f, false);
            cg.addColour(0.4, juce::Colour(0xff7b4a26)); cg.addColour(0.75, juce::Colour(0xff5a3419));
            g.setGradientFill(cg); g.fillRect(r);
        }
        g.setColour(juce::Colours::black.withAlpha(0.6f)); g.strokePath(clip, juce::PathStrokeType(2.0f));   // 1 px inside the clip
    }
    AppView& app; int page = 0, pct = 100; int tabW[6] = {}; juce::OwnedArray<MockButton> fxSubB;
    juce::OwnedArray<MockButton> tabsBtn, quick; MockButton sizeB, infoB, gearB, wsB, saveB, loadB, undoB, redoB;
};

// Window content: holds the frame at its design size and scales it to the window, aspect kept.
class ScaledHost : public juce::Component {
public:
    explicit ScaledHost(AppView& a) : frame(a) { addAndMakeVisible(frame); frame.setSize(mock::kW, mock::kH); }
    void resized() override {
        float s = juce::jmin(float(getWidth()) / mock::kW, float(getHeight()) / mock::kH);
        frame.setTransform(juce::AffineTransform::scale(s).translated((getWidth() - mock::kW * s) / 2, (getHeight() - mock::kH * s) / 2));
        frame.setPercent(int(std::lround(s * 100.0f)));
    }
    void paint(juce::Graphics& g) override { g.fillAll(mock::outer); }
    MockFrame frame;
};
}  // namespace wmui
