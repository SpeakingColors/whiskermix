// The Mixer page, ported natively from the approved mockup (no web view). Same layout, numbers measured in the mockup:
// three rows (hardware inputs, software playback, hardware outputs) plus the control room, 74 px strips with pan knob,
// M/S, peak readouts, mockup fader scale, T / wrench / FX / D buttons, gain box, ST and routing arrow, the 108 px channel
// settings column, the FX panel and the right sidebar. Every control writes into the mixer state the engine reads.
#pragma once
#include "../mixer/Speakers.h"
#include "../mixer/Layout.h"
#include "../mixer/Submix.h"
#include "../mixer/MasterSolo.h"
#include "../mixer/Groups.h"
#include "MixerView.h"
#include "MockKit.h"

namespace wmui {
namespace mx_ {
inline juce::Colour secBg = mock::named(secBg, 0xff1a1c1f), side = mock::named(side, 0xff22252a), bar = mock::named(bar, 0xff1e2024), pill = mock::named(pill, 0xff3a3e45), 
    pillEdge = mock::named(pillEdge, 0xff555a63), slot = mock::named(slot, 0xff1f2125), ink = mock::named(ink, 0xffeceae4), mute = mock::named(mute, 0xffb9b6ae), 
    yel = mock::named(yel, 0xffffd100), lav = mock::named(lav, 0xffc0a9fe), knobEdge = mock::named(knobEdge, 0xff1a1c1f);
inline juce::Font f(float h, bool bold = false) { return mock::font(mock::fs(h), bold ? juce::Font::bold : juce::Font::plain); }
inline juce::Font mono(float h) { return juce::Font(juce::Font::getDefaultMonospacedFontName(), h, juce::Font::plain); }
// Fader thumb top (px in the 120 px block) for a dB value, measured in the mockup.
inline float thumbTop(float db) {
    static const float d[7] = {6, 0, -6, -12, -24, -48, -60}, y[7] = {0, 12, 31, 48, 74, 105, 109};
    if (db >= d[0]) return y[0];
    for (int i = 0; i < 6; ++i) if (db >= d[i + 1]) return y[i] + (y[i + 1] - y[i]) * (d[i] - db) / (d[i] - d[i + 1]);
    return y[6];
}
inline float dbFromTop(float t) {
    static const float d[7] = {6, 0, -6, -12, -24, -48, -60}, y[7] = {0, 12, 31, 48, 74, 105, 109};
    if (t <= y[0]) return d[0];
    for (int i = 0; i < 6; ++i) if (t <= y[i + 1]) return d[i] + (d[i + 1] - d[i]) * (t - y[i]) / (y[i + 1] - y[i]);
    return -60.0f;
}
inline juce::String dbText(float db, int dp = 1) { return db <= -59.9f ? juce::String(juce::CharPointer_UTF8("-\xE2\x88\x9E")) : dp > 0 ? juce::String(db, dp) : juce::String(juce::roundToInt(db)); }
}  // namespace mx_

// Wrench drawn as a vector path (no emoji font needed): open-jaw head at the top right, handle to the bottom left.
inline void drawWrench(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float s = juce::jmin(r.getWidth(), r.getHeight()); auto ctr = r.getCentre(); g.setColour(c);
    juce::Path handle; handle.startNewSubPath(ctr.x - s * 0.38f, ctr.y + s * 0.38f); handle.lineTo(ctr.x + s * 0.12f, ctr.y - s * 0.12f);
    g.strokePath(handle, juce::PathStrokeType(s * 0.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path head; head.addEllipse(ctr.x + s * 0.02f, ctr.y - s * 0.48f, s * 0.46f, s * 0.46f);
    juce::Path jaw; jaw.addRectangle(0.0f, -s * 0.08f, s * 0.3f, s * 0.16f);
    g.fillPath(head); g.setColour(mock::tc(0xff3a3e45));
    g.fillPath(jaw, juce::AffineTransform::rotation(-0.785f).translated(ctr.x + s * 0.42f, ctr.y - s * 0.4f));
}

// Round knob drawn like the mockup's (dark disc, yellow indicator).
class MockKnob : public juce::Slider {
public:
    juce::Colour fill{mock::tc(0xff3a3e45)};
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        if (wm::mixer::settings().getOpt("noWheel", 0) > 0.5f) juce::Component::mouseWheelMove(e, w); else juce::Slider::mouseWheelMove(e, w); }
    MockKnob() { setSliderStyle(RotaryVerticalDrag); setTextBoxStyle(NoTextBox, false, 0, 0); setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true); }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat().reduced(1.0f); float d = juce::jmin(r.getWidth(), r.getHeight()); auto c = r.getCentre();
        g.setColour(fill); g.fillEllipse(c.x - d / 2, c.y - d / 2, d, d);
        g.setColour(mx_::knobEdge); g.drawEllipse(c.x - d / 2, c.y - d / 2, d, d, 2.0f);
        float ang = getRotaryParameters().startAngleRadians + float(valueToProportionOfLength(getValue())) * (getRotaryParameters().endAngleRadians - getRotaryParameters().startAngleRadians);
        g.setColour(mx_::yel); juce::Path p; p.addRectangle(-1.0f, -d / 2 + 1.0f, 2.0f, 8.0f);
        g.fillPath(p, juce::AffineTransform::rotation(ang).translated(c.x, c.y));
    }
};

// Fader block (67 x 120): dB scale, two meters, slot and the striped thumb, all at the mockup's pixel positions.
class MockFader : public juce::Component {
public:
    std::function<void(float)> onChange; std::function<void()> onShiftClick; float db = 0.0f; bool dragging = false; bool ganged = false;
    // Meter per side (TotalMix 19.3): the bar is the RMS level, the yellow line the peak, the white line the held peak, red on top = over.
    struct Side { float rms = -60.0f, peak = -60.0f, hold = -60.0f; bool ovr = false; bool operator!=(const Side& o) const { return rms != o.rms || peak != o.peak || hold != o.hold || ovr != o.ovr; } };
    Side m[2]; float six[6] = {-60, -60, -60, -60, -60, -60}; bool has6 = false, one = false;   // one = a single wide bar (mono meter); has6 = a 5.1 output: a thin bar each for front left, front right, centre, sub, rear left, rear right
    void meters6(const float* v) { bool ch = has6 != (v != nullptr); has6 = v != nullptr; if (v) for (int k = 0; k < 6; ++k) { const float x = juce::jlimit(-60.0f, 6.0f, v[k]); if (std::fabs(x - six[k]) > 0.2f) { six[k] = x; ch = true; } } if (ch) repaint(); }
    void oneBar(bool v) { if (one != v) { one = v; repaint(); } }
    void set(float v) { db = juce::jlimit(-60.0f, 6.0f, v); repaint(); }
    void meters(Side l, Side r) {
        for (auto* x : {&l, &r}) { x->rms = juce::jlimit(-60.0f, 6.0f, x->rms); x->peak = juce::jlimit(-60.0f, 6.0f, x->peak); x->hold = juce::jlimit(-60.0f, 6.0f, x->hold); }
        if (l != m[0] || r != m[1]) { m[0] = l; m[1] = r; repaint(); }
    }
    void paint(juce::Graphics& g) override {
        static const struct { const char* t; float db; int unused; } sc[6] = {{"+6", 6, 0}, {"0", 0, 0}, {"-6", -6, 0}, {"-12", -12, 0}, {"-24", -24, 0}, {"-48", -48, 0}};
        // each label sits at the middle of the thumb and at the meter height for its value
        g.setFont(mx_::f(7.0f)); g.setColour(mx_::mute);
        for (auto& s : sc) g.drawText(juce::CharPointer_UTF8(s.t), 0, int(std::lround(mx_::thumbTop(s.db) + 11.0f - 4.5f)), 19, 9, juce::Justification::centredRight, false);
        for (int k = 0; has6 && k < 6; ++k) {
            auto box = juce::Rectangle<float>(20.6f + 2.1f * float(k), 11.0f, 1.7f, 109.0f); g.setColour(mx_::slot); g.fillRect(box);
            if (six[k] > -59.9f) { g.setColour(six[k] > -0.1f ? mock::tc(0xffff2a2a) : six[k] > -9.0f ? mock::tc(0xffa43dff) : mock::tc(0xff6cc9f5)); g.fillRect(box.withTop(juce::jmax(box.getY(), mx_::thumbTop(six[k]) + 11.0f))); }
        }
        for (int k = 0; !has6 && k < (one ? 1 : 2); ++k) {
            auto box = juce::Rectangle<float>(21.0f + 6.0f * float(k), 11.0f, one ? 11.0f : 5.0f, 109.0f);
            g.setColour(mx_::slot); g.fillRect(box);
            const Side& sd = m[k]; float top = mx_::thumbTop(sd.rms) + 11.0f;
            if (sd.rms > -59.9f) {
                juce::ColourGradient gr(mock::tc(0xffff1383), 0, box.getY(), mock::tc(0xff6cc9f5), 0, box.getBottom(), false);
                gr.addColour(0.10, mock::tc(0xffff1383)); gr.addColour(0.10001, mock::tc(0xffa43dff)); gr.addColour(0.40, mock::tc(0xffa43dff)); gr.addColour(0.40001, mock::tc(0xff6cc9f5));
                g.setGradientFill(gr); g.fillRect(box.withTop(juce::jmax(box.getY(), top)));
            }
            if (sd.peak > -59.9f) { g.setColour(mx_::yel); g.fillRect(box.getX(), juce::jmax(box.getY(), mx_::thumbTop(sd.peak) + 11.0f), box.getWidth(), 1.0f); }
            if (sd.hold > sd.peak + 0.5f) { g.setColour(juce::Colours::white); g.fillRect(box.getX(), juce::jmax(box.getY(), mx_::thumbTop(sd.hold) + 11.0f), box.getWidth(), 1.0f); }
            if (sd.ovr) { g.setColour(mock::tc(0xffff2a2a)); g.fillRect(box.getX(), box.getY(), box.getWidth(), 4.0f); }
        }
        g.setColour(mx_::slot); g.fillRoundedRectangle(41.0f, 11.0f, 3.0f, 109.0f, 2.0f);
        auto th = juce::Rectangle<float>(34.5f, mx_::thumbTop(db), 16.0f, 22.0f);
        for (int y = 0; y < 22; y += 2) { g.setColour(((y / 2) % 2) == 0 ? mock::tc(0xffcfcdc7) : mock::tc(0xff8e8c87)); g.fillRect(th.getX(), th.getY() + float(y), 16.0f, 2.0f); }
        g.setColour(ganged ? mx_::yel : mock::tc(0xff1a1c1f)); g.drawRoundedRectangle(th, 2.0f, ganged ? 2.0f : 1.0f);   // yellow: in a fader group
    }
    std::function<void()> onMenu;   // right-click: the strip's menu, the fader stays where it is
    void mouseDown(const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; } if (e.mods.isShiftDown() && onShiftClick) { onShiftClick(); return; } dragging = true; drag(e); }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragging) drag(e); }
    void mouseUp(const juce::MouseEvent&) override { dragging = false; }
    void mouseDoubleClick(const juce::MouseEvent&) override { if (wm::mixer::settings().doubleClickReset) { set(0.0f); if (onChange) onChange(0.0f); } }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        if (wm::mixer::settings().getOpt("noWheel", 0) > 0.5f) { juce::Component::mouseWheelMove(e, w); return; }   // Settings: wheel off (the page still scrolls)
        set(db + w.deltaY * 3.0f); if (onChange) onChange(db); }
private:
    void drag(const juce::MouseEvent& e) { set(std::round(mx_::dbFromTop(float(e.y) - 11.0f) * 10.0f) / 10.0f); if (onChange) onChange(db); }
};

// Loudness of the playing monitor (ITU-R BS.1770-4 / EBU R128): momentary, short term, integrated, true peak and correlation.
class LoudPanel : public juce::Component, public juce::SettableTooltipClient {
public:
    std::function<void()> onReset;
    std::function<int(float*, float*, int)> scope;   // newest points of what the monitors play
    bool showScope = false;
    float m = -120, st = -120, in = -120, tp = -120, corr = 0;
    LoudPanel() { setTooltip("Loudness of the monitor that is playing, before its volume (ITU-R BS.1770-4, EBU R128): M = momentary (0.4 s), S = short term (3 s), I = integrated since the last reset, TP = highest true peak. The bar is the correlation: right = mono, middle = unrelated, left (red) = out of phase. Click to reset I and TP. The corner button shows the vector scope: a line straight up is mono, a wide cloud is wide stereo, a line lying flat is out of phase."); }
    void set(float m2, float s2, float i2, float t2, float c2) { if (m2 != m || s2 != st || i2 != in || t2 != tp || c2 != corr) { m = m2; st = s2; in = i2; tp = t2; corr = c2; repaint(); } }
    void mouseDown(const juce::MouseEvent& e) override { if (e.x >= getWidth() - 16 && e.y < 15) { showScope = !showScope; repaint(); return; } if (onReset) onReset(); }
    void tick() { if (showScope && isShowing()) repaint(); }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat(); g.setColour(mx_::slot); g.fillRoundedRectangle(r, 4.0f);
        g.setColour(mx_::pill); g.fillRoundedRectangle(r.getRight() - 15.0f, 2.0f, 13.0f, 12.0f, 3.0f); g.setColour(mx_::yel); g.setFont(mx_::f(8.0f, true)); g.drawText(showScope ? "#" : juce::String(juce::CharPointer_UTF8("\xE2\x97\x87")), getWidth() - 15, 2, 13, 12, juce::Justification::centred, false);
        if (showScope) {
            const float cx = 56.0f, cy = r.getHeight() * 0.5f, rad = cy - 3.0f; g.setColour(mock::tc(0xff3a3d44)); juce::Path d; d.addQuadrilateral(cx, cy - rad, cx + rad, cy, cx, cy + rad, cx - rad, cy); g.strokePath(d, juce::PathStrokeType(1.0f)); g.drawLine(cx, cy - rad, cx, cy + rad, 0.5f); g.drawLine(cx - rad, cy, cx + rad, cy, 0.5f);
            static float l[1024], q[1024]; const int n = scope ? scope(l, q, 700) : 0; float pk = 1.0e-4f; for (int i = 0; i < n; ++i) pk = juce::jmax(pk, std::fabs(l[i]), std::fabs(q[i]));
            const float sc = rad * 0.5f / pk; g.setColour(mock::tc(0xff01fcdc).withAlpha(0.75f));   // scaled to the loudest point: the shape shows at any level
            if (pk > 1.1e-4f) for (int i = 0; i < n; ++i) g.fillRect(cx + (q[i] - l[i]) * sc - 0.6f, cy - (l[i] + q[i]) * sc - 0.6f, 1.2f, 1.2f);
            g.setColour(mx_::mute); g.setFont(mx_::f(7.0f)); g.drawText("L", int(cx - rad * 0.5f) - 14, 6, 8, 9, juce::Justification::centred, false); g.drawText("R", int(cx + rad * 0.5f) + 6, 6, 8, 9, juce::Justification::centred, false);
            g.drawText("corr", 100, 34, 34, 9, juce::Justification::centred, false); g.setFont(mx_::mono(9.0f)); g.setColour(corr < 0.0f ? mock::tc(0xffff2a2a) : mx_::yel); g.drawText(juce::String(corr, 2), 98, 44, 38, 12, juce::Justification::centred, false);
            return;
        }
        auto v = [](float x) { return x <= -119.0f ? juce::String("--") : juce::String(x, 1); };
        g.setFont(mx_::mono(9.0f));
        g.setColour(mx_::mute); g.drawText("M", 6, 4, 12, 12, juce::Justification::centredLeft, false); g.drawText("S", 72, 4, 12, 12, juce::Justification::centredLeft, false);
        g.drawText("I", 6, 18, 12, 12, juce::Justification::centredLeft, false); g.drawText("TP", 72, 18, 16, 12, juce::Justification::centredLeft, false);
        g.setColour(mx_::yel); g.drawText(v(m), 16, 4, 50, 12, juce::Justification::centredLeft, false); g.drawText(v(st), 84, 4, 50, 12, juce::Justification::centredLeft, false);
        g.drawText(v(in), 16, 18, 50, 12, juce::Justification::centredLeft, false);
        g.setColour(tp > -1.0f ? mock::tc(0xffff2a2a) : mx_::yel); g.drawText(v(tp), 90, 18, 44, 12, juce::Justification::centredLeft, false);
        g.setColour(mx_::mute); g.setFont(mx_::f(7.0f)); g.drawText("LUFS", 6, 31, 40, 9, juce::Justification::centredLeft, false); g.drawText("dBTP", 100, 31, 32, 9, juce::Justification::centredRight, false);
        const float x0 = 8.0f, w = r.getWidth() - 16.0f, y = 44.0f;
        g.setColour(mock::tc(0xff3a3d44)); g.fillRect(x0, y, w, 6.0f); g.setColour(mx_::mute); g.fillRect(x0 + w * 0.5f, y - 1.0f, 1.0f, 8.0f);
        const float c = juce::jlimit(-1.0f, 1.0f, corr), px = x0 + w * (c + 1.0f) * 0.5f;
        g.setColour(c < 0.0f ? mock::tc(0xffff2a2a) : mock::tc(0xff01fcdc)); g.fillRect(juce::jmin(px, x0 + w * 0.5f), y, std::fabs(px - (x0 + w * 0.5f)) + 1.0f, 6.0f);
        g.setColour(mx_::mute); g.setFont(mx_::f(7.0f)); g.drawText("-1", int(x0), 52, 14, 9, juce::Justification::centredLeft, false); g.drawText("+1", int(x0 + w) - 14, 52, 14, 9, juce::Justification::centredRight, false);
        g.drawText("correlation", int(x0), 52, int(w), 9, juce::Justification::centred, false);
    }
};

// One strip of the page. A channel strip (isBus false) edits mixer.channels[idx]; a bus strip edits mixer.buses[idx].
// Asks for a name: the field is ready to type in with the old name selected, Enter takes it, Esc cancels.
inline void askName(const juce::String& title, const juce::String& now, std::function<void(const std::string&)> done) {
    auto* aw = new juce::AlertWindow(title, "New name:", juce::MessageBoxIconType::NoIcon); aw->addTextEditor("n", now);
    aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey)); aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    aw->enterModalState(true, juce::ModalCallbackFunction::create([aw, done](int r) { const auto t = aw->getTextEditorContents("n").toStdString(); delete aw; if (r == 1) done(t); }), false);
    for (int ms : {60, 250}) juce::Timer::callAfterDelay(ms, [w = juce::Component::SafePointer<juce::AlertWindow>(aw)] { if (w) if (auto* t = w->getTextEditor("n")) if (!t->hasKeyboardFocus(false)) { t->grabKeyboardFocus(); t->selectAll(); } });   // some window managers give a new window the keys late
}

class MockStrip : public juce::Component {
public:
    static constexpr int kW = 74, kNarrow = 20;   // full strip, narrow strip (mockup)
    std::function<void(MockStrip*)> onNarrow;
    std::function<void(MockStrip*, juce::PopupMenu&)> onMenuItems;   // extra items of the right-click menu (ids 2 to 99)
    std::function<void(MockStrip*, int)> onMenuChoice;
    bool narrow() { return isBus ? bus().narrow : ch().narrow; }
    int stripW() { return narrow() ? kNarrow : kW; }
    std::function<void(MockStrip*, float)> onGain;   // bus fader moved by this many dB (for linked outputs)
    std::function<void(MockStrip*)> onLinkToggle;
    // SUBMIX mode, shared by all strips (owned by the mixer view): the routing matrix and the output whose mix the channel faders show.
    struct SubmixCtx { wm::mixer::RoutingMatrix* rt = nullptr; int bus = -1; bool active = false; };
    SubmixCtx* sub = nullptr;
    bool submixSelected = false;   // this output strip is the current submix
    std::function<void(MockStrip*)> onSubmixMenu;
    std::function<void()> onSoloOrCue;
    std::function<void(MockStrip*, float)> onGang;        // channel fader moved by this many dB: move its fader group
    std::function<void(MockStrip*)> onShiftFader;          // Shift-click on a channel fader: in or out of the temporary fader group   // a solo or cue changed: other strips may change too (exclusive solo, one cue at a time)   // right-click on an output strip: copy, mirror, clear its mix
    std::function<void(MockStrip*)> onSelect, onWrench, onFx, onSplit, onRoute, onLook;
    bool isBus, selected = false; int idx;
    MockStrip(wm::mixer::Mixer& m, bool asBus, int i) : mx(m), isBus(asBus), idx(i) {
        auto tog = [this](MockButton& b, const juce::String& t, const char* tip) { b.setButtonText(t); b.setTooltip(tip); b.fill = mx_::pill; b.edge = mx_::pillEdge; b.textCol = mx_::mute; b.bold = true; b.fontSize = 8.0f; b.radius = 3.0f; addAndMakeVisible(b); };
        tog(m_, "M", "Mute"); tog(s_, "S", "Solo"); tog(dim_, "LINK", "Link the control room volumes: moving one moves the others by the same amount");
        for (auto* b : {&m_, &s_}) { b->fontSize = 9.0f; b->radius = 9.0f; }
        m_.fillOn = mock::tc(0xffff1383); m_.textOn = juce::Colours::white; s_.fillOn = mx_::yel; s_.textOn = mx_::mute.darker(5.0f); dim_.fillOn = mock::tc(0xffff9000); dim_.textOn = juce::Colours::black; dim_.fontSize = 7.0f;
        tog(t_, "T", "Trim: in SUBMIX mode the fader moves this channel in every mix at once (the channel fader) instead of only in the current submix"); t_.circle = true; t_.fillOn = mock::tc(0xff01fcdc); t_.textOn = juce::Colours::black;
        tog(w_, "", "Channel settings (stereo, width, M/S, phase, EQ, dynamics, send)"); w_.icon = drawWrench; tog(fx_, "FX", "Open this channel's FX panel"); tog(d_, "D", "Dynamics on/off (Off = bypassed, the sound passes untouched)");
        for (auto* b : {&w_, &fx_, &d_}) { b->fillOn = mock::tc(0xffa43dff); b->textOn = juce::Colours::white; }
        d_.fillOn = mock::tc(0xffa43dff); fx_.fillOn = mock::tc(0xff01fcdc); fx_.textOn = juce::Colours::black; w_.fillOn = mock::tc(0xffff9000); w_.textOn = juce::Colours::black;
        tog(st_, "ST", "Stereo: split a stereo strip into two mono strips, or join this mono strip with the next one"); st_.radius = 3.0f; st_.fillOn = mock::tc(0xffff9000); st_.textOn = juce::Colours::black;
        tog(go_, juce::CharPointer_UTF8("\xE2\x97\x82"), "Narrow this strip; the arrow on the narrow strip opens it again"); go_.radius = 3.0f;
        pan.setRange(-1.0, 1.0, 0.01); pan.setTooltip("Pan (pair: balance); double-click resets"); addAndMakeVisible(pan);
        addAndMakeVisible(fader); fader.toBack(); addAndMakeVisible(gainBox);
        gainBox.setJustificationType(juce::Justification::centred); gainBox.setEditable(false, true); gainBox.setFont(mx_::mono(8.5f)); gainBox.setColour(juce::Label::textColourId, mx_::yel);
        gainBox.setTooltip("Fader value in dB; double-click to type one"); gainBox.setColour(juce::Label::backgroundColourId, mx_::slot);
        gainBox.onTextChange = [this] { float v = gainBox.getText().trim().startsWith("-") && gainBox.getText().contains("inf") ? -60.0f : gainBox.getText().getFloatValue(); setGain(juce::jlimit(-60.0f, 6.0f, v)); refresh(); };
        fader.onChange = [this](float v) { float old = isBus ? bus().volumeDb : gainNow(); setGain(v); if (isBus && bus().link && onGain) onGain(this, v - old); if (!isBus && onGang) onGang(this, gainNow() - old); gainBox.setText(mx_::dbText(v), juce::dontSendNotification); };
        fader.onMenu = [this] { if (onSelect) onSelect(this); showMenu(); };
        fader.onShiftClick = [this] { if (!isBus && onShiftFader) onShiftFader(this); };
        pan.onValueChange = [this] { if (isBus) bus().pan = float(pan.getValue()); else ch().pan = float(pan.getValue()); };
        m_.onClick = [this] { if (isBus) bus().mute = !bus().mute; else ch().mute = !ch().mute; refresh(); };
        if (isBus) { s_.setButtonText("C"); s_.setTooltip("Cue: this output plays on the Cue/PFL output (Assign, Cue/PFL to; the playing monitor when none is set). Click again to stop"); s_.fillOn = mock::tc(0xff01fcdc); }
        s_.onClick = [this] {
            if (isBus) wm::mixer::toggleCue(mx.state(), idx);
            else wm::mixer::setSolo(mx.state(), idx, !ch().solo, wm::mixer::settings().getOpt("exSolo", 0) > 0.5f);   // Settings: exclusive solo
            if (onSoloOrCue) onSoloOrCue(); else refresh();
        };
        dim_.onClick = [this] { if (isBus && onLinkToggle) onLinkToggle(this); };
        t_.onClick = [this] { if (!isBus) { ch().trim = !ch().trim; refresh(); } };
        d_.onClick = [this] { if (!isBus) { ch().fx.compOn = !ch().fx.compOn; refresh(); } };
        w_.onClick = [this] { if (onWrench) onWrench(this); }; fx_.onClick = [this] { if (onFx) onFx(this); };
        st_.onClick = [this] { if (onSplit) onSplit(this); }; go_.onClick = [this] { if (onNarrow) onNarrow(this); };
        refresh();
    }
    wm::mixer::Channel& ch() { return mx.state().channels[size_t(idx)]; }
    wm::mixer::Bus& bus() { return mx.state().buses[size_t(idx)]; }
    juce::String name() { return isBus ? juce::String(bus().name) : juce::String(ch().name); }
    juce::Colour colour() { return isBus ? (bus().colour > 0 ? stripColour(bus().colour) : mock::tc(0xff6a6f7a)) : stripColour(ch().colour); }
    // Meter values from the engine (dB, overs since the last call). The number above the fader shows the held peak, or the RMS level
    // in RMS mode (View options), and OVR after an over; it is updated twice per second, as in TotalMix (19.3).
    void setMeter6(const float* v) { fader.meters6(v); }
    void setMeterMono(bool on) { fader.oneBar(on); }
    void setMeter(const float peak[2], const float rms[2], const int overs[2], double nowSec, float holdSec, bool rmsMode, bool rms3) {
        MockFader::Side sd[2];
        for (int k = 0; k < 2; ++k) {
            hold[k].update(peak[k], overs[k] > 0, nowSec, holdSec);
            sd[k].peak = peak[k]; sd[k].rms = rms[k] + (rms3 ? wm::engine::kRms3Db : 0.0f); sd[k].hold = holdSec > 0.0f ? hold[k].holdDb : -60.0f; sd[k].ovr = hold[k].ovr;
            readMax[k] = juce::jmax(readMax[k], rmsMode ? sd[k].rms : peak[k]);
        }
        fader.meters(sd[0], sd[1]);
        if (narrow()) { const float p = juce::jmax(peak[0], peak[1]); if (std::fabs(p - narrowPk) > 0.4f) { narrowPk = p; repaint(6, 130, 8, 92); } return; }
        if (nowSec - readAt >= 0.5) {
            for (int k = 0; k < 2; ++k) { readTxt[k] = hold[k].ovr ? juce::String("OVR") : mx_::dbText(juce::jmax(-60.0f, readMax[k]), 0); readOvr[k] = hold[k].ovr; readMax[k] = -120.0f; }
            readAt = nowSec;
            repaint(14, 75, 46, 11);
        }
    }
    void setGanged(bool g) { if (fader.ganged != g) { fader.ganged = g; fader.repaint(); } }
    void setLit(bool fxOpen, bool setOpen) { fx_.setToggleState(fxOpen, juce::dontSendNotification); w_.setToggleState(setOpen, juce::dontSendNotification); }
    void showParts(bool fxB, bool trimB, bool names) { partFx = fxB; partTrim = trimB; showNames = names; resized(); repaint(); }
    void refresh() {
        float g = isBus ? bus().volumeDb : gainNow();
        fader.set(g); gainBox.setText(mx_::dbText(g), juce::dontSendNotification);
        if (isBus) { dim_.setToggleState(bus().link, juce::dontSendNotification); m_.setToggleState(bus().mute, juce::dontSendNotification); s_.setToggleState(mx.state().fn.cueBus == idx, juce::dontSendNotification); pan.setValue(bus().pan, juce::dontSendNotification); pan.setDoubleClickReturnValue(wm::mixer::settings().doubleClickReset, 0.0); }
        else {
            auto& c = ch(); m_.setToggleState(c.mute, juce::dontSendNotification); s_.setToggleState(c.solo, juce::dontSendNotification); t_.setToggleState(c.trim, juce::dontSendNotification);
            d_.setToggleState(c.fx.compOn, juce::dontSendNotification); st_.setToggleState(c.stereoLinked, juce::dontSendNotification); pan.setValue(c.pan, juce::dontSendNotification);
            pan.setDoubleClickReturnValue(wm::mixer::settings().doubleClickReset, 0.0);
        }
        resized(); repaint();
    }
    // Narrow strip (TotalMix 19.3, look from the mockup): colour bar, mute, the name upwards, a small level bar and the arrow that widens it.
    void paintNarrow(juce::Graphics& g) {
        const float h = float(getHeight()); g.setColour(mock::tc(0xff25282d)); g.fillRect(0.0f, 0.0f, float(kNarrow - 1), h);
        g.setColour(mock::tc(0xff1a1c1f)); g.fillRect(float(kNarrow - 1), 0.0f, 1.0f, h);
        g.setColour(mx_::bar); g.fillRect(0.0f, 3.0f, float(kNarrow - 1), 18.0f); g.setColour(colour()); g.fillRect(0.0f, 0.0f, float(kNarrow - 1), 3.0f);
        const std::string em = isBus ? bus().emoji : ch().emoji;
        if (!em.empty()) { g.setFont(mx_::f(10.0f)); g.setColour(mx_::ink); g.drawText(juce::String(juce::CharPointer_UTF8(em.c_str())), 0, 3, kNarrow - 1, 18, juce::Justification::centred, false); }
        { juce::Graphics::ScopedSaveState s(g); g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, 0.0f, 126.0f).translated(0.0f, 0.0f)); g.setFont(mx_::f(9.0f, true)); g.setColour(mx_::ink); g.drawText(name(), 0, 126 + 3, 80, 14, juce::Justification::centredLeft, true); }
        g.setColour(mx_::slot); g.fillRect(6.0f, 130.0f, 7.0f, 92.0f);
        const float f = juce::jlimit(0.0f, 1.0f, (narrowPk + 60.0f) / 66.0f), len = 92.0f * f;
        if (len > 0) { g.setColour(narrowPk > -0.1f ? mock::tc(0xffff2a2a) : narrowPk > -12.0f ? mock::tc(0xffffd100) : mock::tc(0xff01fcdc)); g.fillRect(6.0f, 222.0f - len, 7.0f, len); }
        if (selected) { g.setColour(mock::tc(0xff01fcdc)); g.drawRect(getLocalBounds().withTrimmedRight(1), 1); }
        if (submixSelected && wm::mixer::settings().getOpt("hiSubmix", 1) > 0.5f) { g.setColour(mock::tc(0xffff9000)); g.drawRect(getLocalBounds().withTrimmedRight(1), 2); }
    }
    void paint(juce::Graphics& g) override {
        if (narrow()) { paintNarrow(g); return; }
        auto b = getLocalBounds().toFloat();
        g.setColour(mock::tc(0xff25282d)); g.fillRect(b.withTrimmedRight(1.0f));
        g.setColour(mock::tc(0xff1a1c1f)); g.fillRect(b.getRight() - 1.0f, 0.0f, 1.0f, b.getHeight());
        g.setColour(colour()); g.fillRect(0.0f, 0.0f, float(kW - 1), 3.0f);
        g.setColour(mx_::bar); g.fillRect(0.0f, 3.0f, float(kW - 1), 18.0f);
        std::string em = isBus ? bus().emoji : ch().emoji; juce::String nm = name();
        g.setColour(mx_::ink); g.setFont(mx_::f(10.0f, true));
        g.drawText((em.empty() ? juce::String() : juce::String(juce::CharPointer_UTF8(em.c_str())) + " ") + nm, 2, 3, kW - 5, 18, juce::Justification::centred, true);
        if (selected) { g.setColour(mock::tc(0xff01fcdc)); g.drawRect(getLocalBounds().withTrimmedRight(1), 1); }
        if (submixSelected && wm::mixer::settings().getOpt("hiSubmix", 1) > 0.5f) { g.setColour(mock::tc(0xffff9000)); g.drawRect(getLocalBounds().withTrimmedRight(1), 2); }
        {   // M/S pill, pan value box
            g.setColour(mx_::pill); g.fillRoundedRectangle(11.0f, 55.0f, 52.0f, 18.0f, 10.0f);
            g.setColour(mx_::slot); g.fillRoundedRectangle(44.0f, 32.0f, 14.0f, 13.0f, 3.0f);
            g.setColour(mx_::yel); g.setFont(mx_::mono(10.0f));
            float p = isBus ? bus().pan : ch().pan; g.drawText(juce::String(int(std::round(std::fabs(p) * 50))), 44, 32, 14, 13, juce::Justification::centred, false);
        }
        g.setFont(mx_::f(8.0f));
        for (int k = 0; k < (fader.one ? 1 : 2); ++k) { g.setColour(readOvr[k] ? mock::tc(0xffff2a2a) : mx_::mute); g.drawText(readTxt[k], fader.one ? 25 : 14 + 23 * k, 75, 23, 11, juce::Justification::centred, false); }
        juce::String tag;   // an output with a listen check, polarity flip, trim or limiter shows it instead of its I/O name
        if (isBus) {
            const auto& ob = bus(); static const char* ck[5] = {"", "L ONLY", "R ONLY", "SIDE", "SWAP"};
            tag = ck[juce::jlimit(0, 4, ob.check)];
            if (ob.polL || ob.polR) tag += juce::String(tag.isEmpty() ? "" : " ") + (ob.polL && ob.polR ? "POL" : ob.polL ? "POL L" : "POL R");
            if (std::fabs(ob.trimDb) > 0.05f) tag += juce::String(tag.isEmpty() ? "" : " ") + "T" + juce::String(ob.trimDb, 0);
            if (ob.roomEqOn) tag += juce::String(tag.isEmpty() ? "" : " ") + "REQ";
            if (ob.subOn && ob.subBus >= 0) tag += juce::String(tag.isEmpty() ? "" : " ") + "SUB";
            if (ob.limiter) tag += juce::String(tag.isEmpty() ? "" : " ") + "LIM";
        }
        if (tag.isNotEmpty()) { g.setFont(mx_::f(8.0f)); g.setColour(mock::tc(0xffff9000)); g.drawFittedText(tag, 1, 230, kW - 3, 12, juce::Justification::centred, 1, 0.7f); }
        else if (showNames) { g.setFont(mx_::f(9.0f)); g.setColour(mx_::mute); g.drawText(hwLabel(), 0, 230, kW - 1, 12, juce::Justification::centred, false); }
    }
    void resized() override {
        const bool n = narrow();
        for (auto* x : std::initializer_list<juce::Component*>{&pan, &fader, &gainBox, &s_, &dim_, &t_, &w_, &fx_, &d_, &st_}) x->setVisible(!n);
        go_.setButtonText(juce::CharPointer_UTF8(n ? "\xE2\x96\xB8" : "\xE2\x97\x82")); go_.setTooltip(n ? name() + ": widen this strip" : juce::String("Narrow this strip; the arrow on the narrow strip opens it again"));
        if (n) { m_.setBounds(1, 24, 17, 16); go_.setBounds(2, 228, 15, 14); return; }
        pan.setBounds(14, 25, 26, 26); pan.setVisible(true);
        m_.setBounds(12, 56, 24, 16); s_.setBounds(38, 56, 24, 16); s_.setVisible(!isBus || !bus().controlRoom);
        dim_.setBounds(38, 56, 24, 16); dim_.setVisible(isBus && bus().controlRoom);
        fader.setBounds(3, 90, 67, 120);
        t_.setBounds(55, 92, 18, 18);
        int y = 90 + 120 - 3 * 18 - 2 * 3 - 0; w_.setBounds(52, y + 0, 18, 18); fx_.setBounds(52, y + 21, 18, 18); d_.setBounds(52, y + 42, 18, 18);
        d_.setVisible(!isBus); w_.setVisible(true); fx_.setVisible(!isBus && partFx); t_.setVisible(!isBus && partTrim); if (isBus) { w_.setVisible(false); fx_.setVisible(false); t_.setVisible(false); }
        if (isBus) gainBox.setBounds(6, 214, 46, 14); else gainBox.setBounds(4, 214, 30, 14);
        st_.setBounds(36, 214, 20, 14); go_.setBounds(58, 214, 13, 14); st_.setVisible(!isBus);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (onSelect) onSelect(this);
        if (e.mods.isPopupMenu()) showMenu();
    }
    void showMenu() { if (!isBus) lookMenu(); else if (onSubmixMenu) onSubmixMenu(this); }
    void mouseDoubleClick(const juce::MouseEvent& e) override { if (e.y < 21) rename(); }
    void rename() {
        askName("Rename", name(), [this, safe = juce::Component::SafePointer<MockStrip>(this)](const std::string& n) {
            if (!safe || n.empty()) return;
            if (isBus) bus().name = n; else mx.rename(idx, n);
            repaint(); if (onLook) onLook(this); });
    }
private:
    void lookMenu() {
        juce::PopupMenu m, cm, em; m.addItem(1, "Rename..."); if (onMenuItems) onMenuItems(this, m); m.addSeparator();
        for (int i = 0; i < 9; ++i) cm.addItem(100 + i, stripColourName(i), true, ch().colour == i);
        for (size_t i = 0; i < emojiList().size(); ++i) em.addItem(200 + int(i), emojiText(i), true, emojiIndex(ch().emoji) == int(i));
        m.addSubMenu("Colour", cm); m.addSubMenu("Icon", em);
        m.showMenuAsync(juce::PopupMenu::Options(), [this, safe = juce::Component::SafePointer<MockStrip>(this)](int r) {
            if (!safe || r == 0) return;
            if (r == 1) rename(); else if (r < 100) { if (onMenuChoice) onMenuChoice(this, r); return; } else if (r >= 200) ch().emoji = emojiList()[size_t(r - 200)]; else ch().colour = r - 100;
            repaint(); if (onLook) onLook(this); });
    }
    juce::String hwLabel() {
        int h = isBus ? bus().hwFirst : ch().hwFirst; bool st = isBus ? bus().stereo : ch().stereoLinked;
        if (isBus) if (const int k = wm::mixer::speakerRank(mx.state(), idx); k >= 0) return juce::String::charToString(juce::juce_wchar('A' + k)) + juce::String(juce::CharPointer_UTF8(" \xC2\xB7 ")) + (h < 0 ? juce::String("HDMI") : juce::String(wm::mixer::ioName(h, st)));
        if (h < 0) return isBus ? "software" : "";
        if (h >= 32) return "PH";
        return "ADAT " + juce::String(h + 1) + (st ? "/" + juce::String(h + 2) : juce::String());
    }
    // A channel fader shows the channel's level in the current submix (SUBMIX mode), or the channel fader itself (FREE mode, or Trim on).
    float gainNow() { if (sub && sub->active && sub->rt) return std::max(-60.0f, wm::mixer::stripFaderDb(mx.state(), *sub->rt, idx, sub->bus, ch().trim)); return ch().gainDb; }
    void setGain(float v) {
        if (isBus) { bus().volumeDb = v; return; }
        if (sub && sub->active && sub->rt) wm::mixer::setStripFader(mx.state(), *sub->rt, idx, sub->bus, ch().trim, v); else ch().gainDb = v;
    }
    wm::mixer::Mixer& mx; bool showNames = true, partFx = true, partTrim = true; float narrowPk = -120.0f;
    wm::engine::MeterHold hold[2]; float readMax[2] = {-120.0f, -120.0f}; double readAt = 0.0; juce::String readTxt[2]; bool readOvr[2] = {false, false};
    MockKnob pan; MockFader fader; juce::Label gainBox; MockButton m_, s_, dim_, t_, w_, fx_, d_, st_, go_;
public:
    void clearPeaks() { for (auto& h : hold) h.clear(); readOvr[0] = readOvr[1] = false; readTxt[0] = readTxt[1] = {}; repaint(); }
};

// The 108 px settings column of the selected channel.
class MockSettings : public juce::Component {
public:
    std::function<void()> onClose, onChanged, onSplit;
    MockSettings(wm::mixer::Mixer& m) : mx(m) {
        auto tog = [this](MockButton& b, const juce::String& t, const char* tip, juce::Colour on) { b.setButtonText(t); b.setTooltip(tip); b.fill = mx_::pill; b.edge = mx_::pillEdge; b.textCol = mx_::mute; b.bold = true; b.fontSize = 9.0f; b.radius = 4.0f; b.fillOn = on; b.textOn = juce::Colours::black; addAndMakeVisible(b); };
        tog(stereo, "Stereo", "Stereo strip on/off: splits a pair into two mono strips, or joins with the next strip", mock::tc(0xffff9000)); stereo.radius = 11.0f;
        tog(ms, "M/S Proc", "Input pair is Mid/Side: decode to left/right (stereo strip only)", mock::tc(0xffff9000));
        tog(pl, juce::CharPointer_UTF8("\xC3\x98L"), "Invert phase of the left channel", mock::tc(0xffff9000)); tog(pr, juce::CharPointer_UTF8("\xC3\x98R"), "Invert phase of the right channel (stereo strip)", mock::tc(0xffff9000));
        tog(fxB, "FX", "EQ on/off for this channel (Off = bypassed)", mock::tc(0xff01fcdc)); tog(dynB, "Dynamics", "Dynamics on/off for this channel (Off = bypassed)", mock::tc(0xffa43dff));
        close.setButtonText(juce::CharPointer_UTF8("\xC3\x97")); close.setTooltip("Close this panel"); close.fill = juce::Colours::transparentBlack; close.edge = juce::Colours::transparentBlack; close.fontSize = 13.0f; addAndMakeVisible(close);
        for (auto* k : {&width, &send}) { k->setTooltip(k == &width ? "Stereo width: 0 = mono, 1 = full stereo (default, fully right like TotalMix)" : "Send to the FX bus (last bus). Fully left = off"); addAndMakeVisible(*k); }
        width.setRange(0.0, 1.0, 0.01); width.setDoubleClickReturnValue(true, 1.0); send.setRange(-60.0, 0.0, 0.5); send.setDoubleClickReturnValue(true, -60.0);
        close.onClick = [this] { if (onClose) onClose(); };
        auto ch_ = [this] { onChanged ? onChanged() : void(); };
        stereo.onClick = [this] { if (onSplit) onSplit(); };
        ms.onClick = [this, ch_] { c().midSide = !c().midSide; sync(); ch_(); }; pl.onClick = [this, ch_] { c().phaseL = !c().phaseL; sync(); ch_(); }; pr.onClick = [this, ch_] { c().phaseR = !c().phaseR; sync(); ch_(); };
        fxB.onClick = [this, ch_] { c().fx.eqOn = !c().fx.eqOn; sync(); ch_(); }; dynB.onClick = [this, ch_] { c().fx.compOn = !c().fx.compOn; sync(); ch_(); };
        width.onValueChange = [this] { c().width = float(width.getValue()); }; send.onValueChange = [this] { c().fxSendDb = float(send.getValue()); };
    }
    void setChannel(int i) { ch = i; sync(); }
    void sync() {
        if (ch < 0 || ch >= int(mx.state().channels.size())) return; auto& s = c();
        stereo.setToggleState(s.stereoLinked, juce::dontSendNotification); ms.setToggleState(s.midSide, juce::dontSendNotification);
        pl.setToggleState(s.phaseL, juce::dontSendNotification); pr.setToggleState(s.phaseR, juce::dontSendNotification);
        fxB.setToggleState(s.fx.eqOn, juce::dontSendNotification); dynB.setToggleState(s.fx.compOn, juce::dontSendNotification);
        width.setValue(juce::jmin(1.0f, s.width), juce::dontSendNotification); send.setValue(s.fxSendDb, juce::dontSendNotification);
        width.setEnabled(s.stereoLinked); ms.setEnabled(s.stereoLinked); pr.setEnabled(s.stereoLinked); repaint();
    }
    void paint(juce::Graphics& g) override {
        g.setColour(mock::tc(0xff33363c)); g.fillRect(getLocalBounds());
        g.setColour(mock::tc(0xffff1383)); g.setFont(mx_::f(11.0f, true)); g.drawText("Settings", 6, 4, 80, 16, juce::Justification::centredLeft, false);
        g.setColour(mx_::mute); g.setFont(mx_::f(8.0f)); g.drawText("Width", wRect, juce::Justification::centred, false); g.drawText("FX SEND", sRect, juce::Justification::centred, false);
        g.setColour(mx_::yel); g.setFont(mx_::mono(9.0f)); g.drawText(juce::String(width.getValue(), 2), 72, 58, 32, 12, juce::Justification::centred, false);
        g.drawText(send.getValue() <= -59.9 ? juce::String("off") : juce::String(send.getValue(), 1), 72, 196, 32, 12, juce::Justification::centred, false);
    }
    void resized() override {
        close.setBounds(getWidth() - 24, 2, 20, 18); stereo.setBounds(6, 22, 96, 22);
        width.setBounds(38, 48, 32, 32); wRect = juce::Rectangle<int>(6, 82, 96, 10); ms.setBounds(6, 96, 96, 18);
        pl.setBounds(6, 118, 46, 18); pr.setBounds(56, 118, 46, 18); fxB.setBounds(6, 140, 96, 18); dynB.setBounds(6, 162, 96, 18);
        send.setBounds(38, 186, 32, 32); sRect = juce::Rectangle<int>(6, 220, 96, 10);
        wRect = wRect.withY(82); }
private:
    wm::mixer::Channel& c() { return mx.state().channels[size_t(ch)]; }
    wm::mixer::Mixer& mx; int ch = 0; juce::Rectangle<int> wRect, sRect;
    MockButton stereo, ms, pl, pr, fxB, dynB, close; MockKnob width, send;
};

// FX panel beside the strip: 214 x 366 (see FxChainView.h for the logic; this is its mockup layout).
using MockFxPanel = FxChainPanel;

// One row of strips with its header bar (collapse arrow, title, hint, scrollbar, page counter).
class MockRow : public juce::Component {
public:
    static constexpr int kBar = 16, kStripH = 247;
    std::function<void()> onCollapse;
    MockRow(const juce::String& title, const juce::String& hint, bool purple = false) : titleTxt(title), hintTxt(hint), border(purple ? mock::tc(0xffa43dff) : mock::tc(0xff4a4e57)) { addAndMakeVisible(inner); inner.setInterceptsMouseClicks(false, true); }
    juce::Component inner; bool collapsed = false; int contentW = 0, offset = 0, innerH = kStripH;
    std::function<void(float)> onWheelY;
    int fullH() const { return collapsed ? kBar + 2 : innerH + kBar + 2; }
    void setContentWidth(int w) { contentW = w; offset = juce::jlimit(0, juce::jmax(0, contentW - viewW()), offset); layoutInner(); repaint(); }
    int viewW() const { return getWidth() - 2; }
    int pages() const { return juce::jmax(1, int(std::ceil(double(contentW) / juce::jmax(1, viewW())))); }
    int page() const { return juce::jmin(pages() - 1, offset / juce::jmax(1, viewW())); }
    void scrollTo(int x) { offset = juce::jlimit(0, juce::jmax(0, contentW - viewW()), x); layoutInner(); repaint(); }
    int headH() const { return kBar; }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(mx_::secBg); g.fillRoundedRectangle(r, 6.0f); g.setColour(border); g.drawRoundedRectangle(r, 6.0f, 1.0f);
        auto bar = barRect(); g.setColour(mx_::bar); g.fillRect(bar);
        g.setColour(mx_::mute); g.setFont(mx_::f(9.0f, true)); g.drawText(collapsed ? juce::CharPointer_UTF8("\xE2\x96\xB8") : juce::CharPointer_UTF8("\xE2\x96\xBE"), bar.getX() + 4, bar.getY(), 12, kBar, juce::Justification::centred, false);
        g.drawText(titleTxt, bar.getX() + 18, bar.getY(), 110, kBar, juce::Justification::centredLeft, false);
        g.setColour(mx_::mute.withAlpha(0.6f)); g.setFont(mx_::f(8.0f)); if (getWidth() > 400) g.drawText(hintTxt, bar.getX() + 128, bar.getY(), 190, kBar, juce::Justification::centredLeft, false);
        if (!collapsed && contentW > viewW()) {
            auto tr = trackRect(); g.setColour(mx_::slot); g.fillRoundedRectangle(tr, 2.0f);
            g.setColour(mock::tc(0xff6a6f7a)); g.fillRoundedRectangle(thumbRect(), 2.0f);
        }
        if (!collapsed && pages() > 1) {
            g.setColour(mx_::mute); g.setFont(mx_::f(9.0f)); int x = bar.getRight() - 12 - 12 * pages() - 14;
            g.drawText(juce::CharPointer_UTF8("\xE2\x97\x82"), x, bar.getY(), 12, kBar, juce::Justification::centred, false);
            for (int p = 0; p < pages(); ++p) { g.setColour(p == page() ? mock::tc(0xff01fcdc) : mx_::mute); g.drawText(juce::String(p + 1), x + 12 + 12 * p, bar.getY(), 12, kBar, juce::Justification::centred, false); }
            g.setColour(mx_::mute); g.drawText(juce::CharPointer_UTF8("\xE2\x96\xB8"), x + 12 + 12 * pages(), bar.getY(), 12, kBar, juce::Justification::centred, false);
        }
    }
    void resized() override { layoutInner(); }
    void layoutInner() { inner.setBounds(1 - offset, 1, juce::jmax(contentW, viewW()), innerH); inner.setVisible(!collapsed); }
    void mouseDown(const juce::MouseEvent& e) override {
        auto bar = barRect().toNearestInt();
        if (e.y >= bar.getY() && e.x < bar.getX() + 18) { collapsed = !collapsed; if (onCollapse) onCollapse(); return; }
        if (contentW > viewW() && e.y >= bar.getY()) {
            auto t = thumbRect(); if (t.expanded(0, 6).contains(e.position)) { dragX = e.x; dragOff = offset; return; }
            if (trackRect().expanded(0, 6).contains(e.position)) { scrollTo(int((e.x - trackRect().getX()) / trackRect().getWidth() * float(contentW)) - viewW() / 2); return; }
            int x = bar.getRight() - 12 - 12 * pages() - 14;
            if (e.x >= x && e.x < x + 12) scrollTo(offset - viewW()); else if (e.x >= x + 12 + 12 * pages()) scrollTo(offset + viewW());
            else if (e.x >= x + 12 && e.x < x + 12 + 12 * pages()) scrollTo((e.x - x - 12) / 12 * viewW());
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragX >= 0) scrollTo(dragOff + int(float(e.x - dragX) / trackRect().getWidth() * float(contentW))); }
    void mouseUp(const juce::MouseEvent&) override { dragX = -1; }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        if (std::fabs(w.deltaX) > std::fabs(w.deltaY) || e.mods.isShiftDown()) scrollTo(offset - int((std::fabs(w.deltaX) > std::fabs(w.deltaY) ? w.deltaX : w.deltaY) * 240.0f));
        else if (onWheelY) onWheelY(w.deltaY); }
    juce::Rectangle<float> barRect() const { return juce::Rectangle<float>(1.0f, collapsed ? 0.5f : float(innerH + 1), float(getWidth() - 2), float(kBar)); }
private:
    juce::Rectangle<float> trackRect() const { auto b = barRect(); return juce::Rectangle<float>(b.getX() + 266.0f, b.getY() + 5.5f, juce::jmax(40.0f, b.getWidth() - 266.0f - 120.0f), 5.0f); }
    juce::Rectangle<float> thumbRect() const { auto t = trackRect(); float f = float(viewW()) / float(juce::jmax(1, contentW)); float w = juce::jmax(16.0f, t.getWidth() * f); float x = t.getX() + (t.getWidth() - w) * (contentW > viewW() ? float(offset) / float(contentW - viewW()) : 0.0f); return {x, t.getY(), w, t.getHeight()}; }
    juce::String titleTxt, hintTxt; juce::Colour border; int dragX = -1, dragOff = 0;
};

class MockMixerView : public juce::Component, private juce::Timer {
public:
    int selectedChannel = 0;
    std::function<void(int)> onSelect;
    std::function<void()> onBeforeEdit;   // an edit that undo should catch is about to happen
    MockStrip::SubmixCtx subCtx;
    std::function<void()> onControlRoom;   // a control room function changed (AppView hands the state to the engine)
    std::function<void(const std::string&)> onRecallSnap;   // recall with routing resize, ports and an undo step (AppView)
    std::function<void(bool)> onTestNoise;   // pink noise on the playing monitor (engine); level matching of the monitors
    std::function<bool()> testNoiseOn;
    std::function<void(bool menu)> onRef;                       // REF button
    void setRefState(bool on) { if (refB.getToggleState() != on) refB.setToggleState(on, juce::dontSendNotification); }
    std::function<std::vector<std::string>()> appList;           // Windows: programs that make sound now; empty function = not in this build
    std::function<int()> tmSnapNow; std::function<void(int)> onTmSnap;   // TotalMix's own snapshots 1..8 over the link: the active one (-1 = not linked), and loading one
    void syncTmSnaps() { const int n = tmSnapNow ? tmSnapNow() : -1; if ((n >= 0) != tmSnapB[0].isVisible()) { for (auto& x : tmSnapB) x.setVisible(n >= 0); layoutSidebar(); } for (int i = 0; i < 8; ++i) tmSnapB[i].setToggleState(n == i + 1, juce::dontSendNotification); }
    std::function<bool()> tmLinked;                              // TotalMix does the mixing: its Loopback button is offered
    std::function<bool(bool isBus, int idx, float* peak, float* rms)> hwMeter;   // levels from the Digiface itself; false = none for this strip
    std::function<void()> onStoreSnap;      // store the mix as a new snapshot, on disk too
    std::function<void()> onSnapsChanged;   // a snapshot was renamed, overwritten or deleted
    std::function<void(int, const std::string&, const std::string&)> onSnapEdit;   // 1 overwrite, 2 rename to, 3 delete
    std::function<void()> onPrefs;          // save the preferences
    void syncNoiseButton() { crNoise.setToggleState(testNoiseOn && testNoiseOn(), juce::dontSendNotification); }
    std::function<bool()> surroundLive;       // speaker C really plays six channels
    std::function<int()> addSurroundOutput;   // creates a 5.1 output (three software buses); returns the front bus index or -1
    std::function<int(int)> addOutputPair;   // creates the output strip for a hardware pair that has none; returns its bus index or -1
    std::function<void()> onOpenFx, onUndo, onRedo, onOpenRouting, onOpenReverb, onStructure;
    std::function<std::string()> deviceStatus;
    MockMixerView(wm::mixer::Mixer& m, wm::mixer::RoutingMatrix& r, wm::engine::AudioEngine& e)
        : mx(m), rt(r), eng(e), rIn("HARDWARE INPUTS", "window grows as channels are added"), rPb("SOFTWARE PLAYBACK", "playback from the computer"), rOut("HARDWARE OUTPUTS", "outputs of the interface"), rCr("CONTROL ROOM", "", true),
          settings(m), fxPanel(m, e) {
        addAndMakeVisible(body);
        for (auto* row : {&rIn, &rPb, &rOut, &rCr}) { body.addAndMakeVisible(*row); row->onCollapse = [this] { relayoutRows(); }; row->onWheelY = [this](float dy) { scrollBy(dy); }; }
        addChildComponent(settings); addChildComponent(fxPanel);
        settings.onClose = [this] { setPanelOpen(false); }; settings.onChanged = [this] { refreshStrips(); }; settings.onSplit = [this] { split(selectedChannel); };
        fxPanel.onClose = [this] { setFxOpen(false); };
        addChildComponent(lockPane); lockPane.onWheel = [this](float dy) { scrollBy(dy); };
        setupSidebar(); rebuild(); pick(0); startTimerHz(30);
    }
    bool fxOpen() const { return fxOpen_; } bool panelOpen() const { return panelOpen_; }
    void setFxOpen(bool o) { fxOpen_ = o; fxPanel.setVisible(o); if (o) fxPanel.setChannel(selectedChannel); updateLit(); relayoutRows(); }
    void setPanelOpen(bool o) { panelOpen_ = o; settings.setVisible(o); updateLit(); relayoutRows(); }
    void select(int c) { pick(c); }
    void pick(int c) {
        selectedChannel = juce::jlimit(0, juce::jmax(0, int(mx.state().channels.size()) - 1), c);
        for (auto& s : strips) { s->selected = !s->isBus && s->idx == selectedChannel; s->repaint(); }
        settings.setChannel(selectedChannel); if (fxOpen_) fxPanel.setChannel(selectedChannel);
        updateLit(); relayoutRows(); if (onSelect) onSelect(selectedChannel);
    }
    void refreshAll() { rebuild(); for (auto& s : strips) s->refresh(); refreshSnaps(); settings.sync(); syncCr(); }
    // MIDI remote control: the output the channel faders send to (MIDI always works in submix mode), selecting it, and a light repaint.
    void refreshSnaps() { snapNames = mx.snapshotNames(); sidebar.noSnaps = [this] { return snapNames.empty(); }; sidebar.repaint(); snaps.updateContent(); snaps.repaint(); }
    int submixBus() const { return subCtx.bus; }
    wm::mixer::MasterMemory& masterMemory() { return master; }
    // Groups (TotalMix 19.5.2). Store takes what is set now: the temporary fader group (Shift-clicked faders), the mutes, the solos.
    void showGroupsMenu() {
        auto& st = mx.state(); juce::PopupMenu m;
        static const char* kn[3] = {"Fader groups", "Mute groups", "Solo groups"};
        static const char* from[3] = {"Store the temporary fader group in", "Store the channels muted now in", "Store the channels soloed now in"};
        for (int k = 0; k < 3; ++k) {
            juce::PopupMenu sub, store;
            for (int sl = 0; sl < 4; ++sl) {
                const auto& g = st.groups.members[k][sl];
                juce::String label = "Group " + juce::String(sl + 1) + (g.empty() ? juce::String(" (empty)") : " (" + juce::String(int(g.size())) + " channels)");
                sub.addItem(100 * (k + 1) + sl, label, !g.empty(), st.groups.on[k][sl]);
                store.addItem(100 * (k + 4) + sl, "Group " + juce::String(sl + 1));
            }
            sub.addSeparator(); sub.addSubMenu(from[k], store);
            m.addSubMenu(kn[k], sub);
        }
        m.addSeparator();
        m.addItem(1, "Clear the temporary fader group (" + juce::String(int(tempGroup.size())) + " faders)", !tempGroup.empty());
        m.addItem(2, "Shift-click a fader to add it to the temporary fader group", false);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&groupsB), [this, safe = juce::Component::SafePointer<MockMixerView>(this)](int r) {
            if (!safe || r <= 0) return;
            auto& s2 = mx.state();
            if (r == 1) { tempGroup.clear(); markGanged(); return; }
            if (onBeforeEdit) onBeforeEdit();
            const int k = r / 100 - 1, sl = r % 100;
            if (k >= 0 && k < 3) wm::mixer::toggleGroup(s2, k, sl, &rt, subCtx.active ? subCtx.bus : -1);
            else if (k >= 3 && k < 6) wm::mixer::storeGroup(s2, k - 3, sl, k == 3 ? tempGroup : k == 4 ? wm::mixer::mutedNow(s2) : wm::mixer::soloedNow(s2));
            markGanged(); refreshStrips(); if (onControlRoom) onControlRoom();
        });
    }
    void remoteSelectSubmix(int bus) { selectSubmix(bus); }
    void refreshValues() { for (auto& s : strips) { s->refresh(); s->repaint(); } syncCr(); }
    void paint(juce::Graphics&) override {}
    void resized() override {
        auto r = getLocalBounds(); int sideW = 150; auto sb = r.removeFromRight(sideW); r.removeFromRight(8);
        sidebar.setBounds(sb.withHeight(juce::jmax(597, getHeight()))); layoutSidebar();
        areaW = r.getWidth(); body.setSize(areaW, getHeight()); relayoutRows();
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { scrollBy(w.deltaY); }
private:
    void timerCallback() override {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001; const auto& prefs = wm::mixer::settings();
        const float holdSec = prefs.peakHoldSec; const bool rms3 = prefs.getOpt("rms3", 1) > 0.5f;
        eng.setOverSamples(int(prefs.getOpt("clipN", 3) + 0.5f));
        mx.state().fn.pfl = prefs.getOpt("soloMode", 0) > 0.5f;   // Settings, Solo mode: PFL (live)
        mx.state().fn.monitorCapDb = prefs.getOpt("monCap", 6);   // Settings, maximum monitor volume
        { const bool am = wm::mixer::anyChannelMute(mx.state()), as = wm::mixer::anyChannelSolo(mx.state());
          if (muteAll.getToggleState() != am) muteAll.setToggleState(am, juce::dontSendNotification); if (soloAll.getToggleState() != as) soloAll.setToggleState(as, juce::dontSendNotification); }
        for (auto& s : strips) {
            if (!s->isShowing()) continue;
            float pk[2], rms[2]; int ov[2];
            if (s->isBus) {
                const int b = s->idx, o[2] = {b * 2, s->bus().stereo ? b * 2 + 1 : b * 2};
                for (int k = 0; k < 2; ++k) { pk[k] = eng.outputPeakDb(o[k]); rms[k] = eng.outputRmsDb(o[k]); ov[k] = k == 1 && o[1] == o[0] ? ov[0] : eng.takeOutputOvers(o[k]); }
            } else {
                const int side[2] = {0, s->ch().stereoLinked ? 1 : 0};
                for (int k = 0; k < 2; ++k) { pk[k] = eng.inputPeakDb(s->idx, side[k]); rms[k] = eng.inputRmsDb(s->idx, side[k]); ov[k] = k == 1 && side[1] == 0 ? ov[0] : eng.takeInputOvers(s->idx, side[k]); }
            }
            float hp[2], hr[2];   // live Digiface: its own meters see the sound that never passes through the computer
            if (hwMeter && hwMeter(s->isBus, s->idx, hp, hr)) for (int k = 0; k < 2; ++k) { pk[k] = juce::jmax(pk[k], hp[k]); rms[k] = juce::jmax(rms[k], hr[k]); if (hp[k] >= -0.0001f) ov[k] = juce::jmax(ov[k], 1); }
            float v6[6]; bool is6 = false;
            const int view = s->isBus ? s->bus().meterView : 0;   // the output's menu, Level meter
            if (s->isBus && surroundLive && surroundLive()) {   // an output with six channels: six bars, or the louder of front, centre, sub and rear on each side
                int part[3] = {s->idx, -1, -1}; for (int b = 0; b < int(mx.state().buses.size()); ++b) if (b != s->idx && wm::mixer::busReference(mx.state(), b) == s->idx) { const int q = wm::mixer::surroundPart(mx.state(), b); if (q == 1 || q == 2) part[q] = b; }
                is6 = part[1] >= 0 && part[2] >= 0;
                if (is6) for (int k = 0; k < 6; ++k) { const int o = part[k / 2] * 2 + k % 2; v6[k] = meterIsRms ? eng.outputRmsDb(o) + (rms3 ? wm::engine::kRms3Db : 0.0f) : eng.outputPeakDb(o); const int n = k > 1 ? eng.takeOutputOvers(o) : 0;
                    for (int q = 0; q < 2; ++q) if (q == k % 2 || k == 2 || k == 3) { pk[q] = juce::jmax(pk[q], eng.outputPeakDb(o)); rms[q] = juce::jmax(rms[q], eng.outputRmsDb(o)); ov[q] = juce::jmax(ov[q], n); } }   // centre and sub belong to both sides
            }
            if (view == 1) for (int k = 0; k < 2; ++k) { pk[k] = juce::jmax(pk[0], pk[1]); rms[k] = juce::jmax(rms[0], rms[1]); ov[k] = juce::jmax(ov[0], ov[1]); }
            s->setMeterMono(view == 1); s->setMeter6(is6 && view == 2 ? v6 : nullptr);
            s->setMeter(pk, rms, ov, now, holdSec, meterIsRms, rms3);
        }
        loudPanel.tick(); lockPane.setVisible(prefs.getOpt("lockUi", 0) > 0.5f);
        { auto& L = eng.loudness(); loudPanel.set(L.momentary.load(), L.shortTerm.load(), L.integrated.load(), L.truePeakMaxDb.load(), L.correlation.load()); }
        if (deviceStatus && devLabel.getText() != juce::String(deviceStatus())) { devLabel.setText(deviceStatus(), juce::dontSendNotification); devLabel.setTooltip(juce::String(deviceStatus())); }
    }
    // ---- structure
    // After the current click is done: the strip that was clicked may be gone afterwards.
    void rebuildSoon() { juce::MessageManager::callAsync([this, safe = juce::Component::SafePointer<MockMixerView>(this)] { if (safe) { rebuild(); if (onStructure) onStructure(); } }); }
    void rebuild() {
        strips.clear(); stripsOwned.clear();
        auto add = [this](MockRow& row, bool bus, int i) {
            auto* s = new MockStrip(mx, bus, i); strips.emplace_back(s); row.inner.addAndMakeVisible(*s);
            s->sub = &subCtx;
            s->onSelect = [this](MockStrip* st) { if (!st->isBus) pick(st->idx); else selectSubmix(st->idx); };
            s->onSubmixMenu = [this](MockStrip* st) { submixMenu(st->idx); };
            s->onSoloOrCue = [this] { refreshStrips(); };
            s->onGang = [this](MockStrip* st, float d) {
                if (wm::mixer::gangOf(mx.state(), st->idx, tempGroup).empty()) return;
                wm::mixer::moveGang(mx.state(), rt, st->idx, subCtx.active ? subCtx.bus : -1, tempGroup, d);
                for (auto& o : strips) if (!o->isBus && o.get() != st) o->refresh();
            };
            s->onShiftFader = [this](MockStrip* st) {
                auto it = std::find(tempGroup.begin(), tempGroup.end(), st->idx);
                if (it == tempGroup.end()) tempGroup.push_back(st->idx); else tempGroup.erase(it);
                markGanged();
            };
            s->onWrench = [this](MockStrip* st) { bool same = st->idx == selectedChannel; pick(st->idx); setPanelOpen(!(same && panelOpen_)); };
            s->onFx = [this](MockStrip* st) { bool same = st->idx == selectedChannel; pick(st->idx); setFxOpen(!(same && fxOpen_)); };
            s->onSplit = [this](MockStrip* st) { split(st->idx); };
            s->onNarrow = [this](MockStrip* st) { bool& n = st->isBus ? st->bus().narrow : st->ch().narrow; n = !n; st->refresh(); st->repaint(); relayoutRows(); };
            s->onMenuItems = [this](MockStrip* st, juce::PopupMenu& m) {
                m.addItem(2, "Copy sends"); m.addItem(3, "Paste sends", !sendClip.empty()); m.addItem(4, "Clear sends"); m.addSeparator();
                m.addItem(5, "Narrow strip", true, st->ch().narrow); m.addItem(6, "Narrow all in this row"); m.addItem(7, "Widen all in this row"); m.addItem(8, "Hide this strip (Settings, Channel layout shows it again)");
                if (appList && st->ch().playback && st->ch().hwFirst >= 0) {   // Windows: the sound of one program on this strip
                    juce::PopupMenu a; const std::string now = wm::mixer::settings().getStr("app" + std::to_string(st->ch().hwFirst)); appNames = appList(); if (!now.empty() && std::find(appNames.begin(), appNames.end(), now) == appNames.end()) appNames.push_back(now);
                    a.addItem(39, "No program", true, now.empty()); for (size_t i = 0; i < appNames.size() && i < 50; ++i) a.addItem(40 + int(i), juce::String::fromUTF8(appNames[i].c_str()), true, appNames[i] == now);
                    if (appNames.empty()) a.addItem(90, "Start a program and let it play something, then it shows here", false);
                    m.addSeparator(); m.addSubMenu("Sound of a program", a);
                }
            };
            s->onMenuChoice = [this](MockStrip* st, int r) {
                const int c = st->idx; if (r >= 3 && onBeforeEdit) onBeforeEdit();
                if (r >= 39 && r < 90 && st->ch().hwFirst >= 0) { const size_t i = size_t(r - 40); wm::mixer::settings().setStr("app" + std::to_string(st->ch().hwFirst), r == 39 || i >= appNames.size() ? std::string() : appNames[i]); if (r > 39 && i < appNames.size()) { auto n = juce::String::fromUTF8(appNames[i].c_str()); st->ch().name = (n.endsWithIgnoreCase(".exe") ? n.dropLastCharacters(4) : n).toStdString(); } if (onPrefs) onPrefs(); st->refresh(); st->repaint(); return; }
                if (r == 2) sendClip = wm::mixer::copySends(rt, c); else if (r == 3) wm::mixer::pasteSends(rt, c, sendClip); else if (r == 4) wm::mixer::clearSends(rt, c);
                else if (r == 5) st->ch().narrow = !st->ch().narrow;
                else if (r == 6 || r == 7) { const bool pb = st->ch().playback; for (auto& x : mx.state().channels) if (x.playback == pb) x.narrow = r == 6; }
                else if (r == 8) { st->ch().hidden = true; rebuildSoon(); return; }
                refreshStrips(); relayoutRows(); if (onControlRoom) onControlRoom();
            };
            s->onRoute = [this](MockStrip*) { if (onOpenRouting) onOpenRouting(); };
            s->onLook = [this](MockStrip*) { refreshStrips(); };
            s->onGain = [this](MockStrip* st, float d) { for (auto& o : strips) if (o.get() != st && o->isBus && o->bus().controlRoom && o->bus().link) { o->bus().volumeDb = juce::jlimit(-60.0f, 6.0f, o->bus().volumeDb + d); o->refresh(); } };
            s->onLinkToggle = [this](MockStrip* st) { bool v = !st->bus().link; eachCr([v](wm::mixer::Bus& b) { b.link = v; }); refreshStrips(); };
            s->showParts(showFx, showTrim, showNames);
        };
        for (int i = 0; i < int(mx.state().channels.size()); ++i) { auto& c = mx.state().channels[size_t(i)]; if (c.hidden || (subView && !inSubView(i))) continue; add(c.playback ? rPb : rIn, false, i); }
        {   // control room: as many as the layout has; Main out is the last (right-most) like the mockup, Main out B before it
            for (int b = int(mx.state().buses.size()) - 1; b >= 0; --b) if (mx.state().buses[size_t(b)].controlRoom && wm::mixer::speakerRank(mx.state(), b) < 0 && !mx.state().buses[size_t(b)].hidden) add(rCr, true, b);   // phones and cue first
            const auto sp = wm::mixer::monitorBuses(mx.state()); for (size_t k = sp.size(); k-- > 0;) if (k == 0 || !mx.state().buses[size_t(sp[k])].hidden) add(rCr, true, sp[k]);   // ... D, C, B, A
        }
        for (int b = 0; b < int(mx.state().buses.size()); ++b) if (!mx.state().buses[size_t(b)].controlRoom && !mx.state().buses[size_t(b)].hidden) add(rOut, true, b);
        selectedChannel = juce::jlimit(0, juce::jmax(0, int(mx.state().channels.size()) - 1), selectedChannel);
        for (auto& s : strips) s->selected = !s->isBus && s->idx == selectedChannel;
        wm::mixer::sanitizeGroups(mx.state()); applySubmixMode(); updateLit(); markGanged(); relayoutRows();
    }
    bool monitorsLinked() { bool any = false, all = true; for (auto& b : mx.state().buses) if (b.controlRoom && (b.crRole <= 2 || b.crRole >= 8)) { any = true; all = all && b.link; } return any && all; }
    int crCount() { int n = 0; for (auto& b : mx.state().buses) if (b.controlRoom) ++n; return n; }
    template <class F> void eachCr(F f) { for (auto& b : mx.state().buses) if (b.controlRoom && (b.crRole <= 2 || b.crRole >= 8)) f(b); }
    wm::mixer::Bus* cr0() { int i = wm::mixer::crMainIndex(mx.state()); return i >= 0 ? &mx.state().buses[size_t(i)] : nullptr; }
    void refreshStrips() { for (auto& s : strips) s->refresh(); settings.sync(); syncCr(); }
    void syncCr() { auto* b = cr0(); bool has = b != nullptr; for (auto* x : {&crDim, &crMono}) x->setVisible(has); { const int nm = int(wm::mixer::monitorBuses(mx.state()).size()), sel = wm::mixer::monitorSelected(mx.state()); spkB.setVisible(false); for (int k = 0; k < wm::mixer::kMaxSpeakers; ++k) { const bool on = nm > 1 && k < nm; monBtn[k].setVisible(on); if (on) { monBtn[k].setToggleState(k == sel, juce::dontSendNotification); const int n5 = juce::jmin(wm::mixer::kMaxSpeakers, nm), gap = nm > 5 ? 2 : 4, w = (138 - gap * (n5 - 1)) / n5; monBtn[k].setBounds(6 + k * (w + gap), 414 + sidebar.crOff, w, 18); } } crLink.setVisible(nm > 1); crNoise.setVisible(nm > 0); crLink.setToggleState(monitorsLinked(), juce::dontSendNotification); syncNoiseButton(); if (nm > 1) { spkB.setButtonText(juce::String("monitor ") + juce::String::charToString(wm::mixer::monitorLetter(sel))); spkB.setToggleState(sel != 0, juce::dontSendNotification); } } dimKnob.setVisible(has); sidebar.showCr = has; if (has) { crDim.setToggleState(b->dim, juce::dontSendNotification); crMono.setToggleState(b->mono, juce::dontSendNotification); dimKnob.setValue(b->dimDb, juce::dontSendNotification); } { const auto& f = mx.state().fn; crTalk.setToggleState(f.talkback, juce::dontSendNotification); crExt.setToggleState(f.extInput, juce::dontSendNotification); crMuteFx.setToggleState(f.muteFx, juce::dontSendNotification); for (auto* x : {&crRecall, &crTalk, &crExt, &crMuteFx, &crFed}) x->setVisible(has); } sidebar.repaint(); }
    void split(int c) {
        if (c < 0 || c >= int(mx.state().channels.size())) return;
        if (mx.state().channels[size_t(c)].stereoLinked) { if (mx.splitStereo(c)) { rt.duplicateInput(c); for (int k = c; k <= c + 1; ++k) { auto& h = mx.state().channels[size_t(k)]; if (h.hwFirst >= 0 && h.name == wm::mixer::ioName(h.hwFirst - (k - c), true) + " " + std::to_string(k - c + 1)) h.name = wm::mixer::ioName(h.hwFirst, false); } } }
        else if (mx.joinStereo(c)) { rt.eraseInput(c + 1); auto& h = mx.state().channels[size_t(c)]; if (h.hwFirst >= 0 && h.name == wm::mixer::ioName(h.hwFirst, false)) h.name = wm::mixer::ioName(h.hwFirst, true); }
        else return;
        if (wm::mixer::settings().getOpt("centerPan", 1) > 0.5f)   // Settings: centre pan / balance when changing mono/stereo
            for (int k = c; k <= c + 1 && k < int(mx.state().channels.size()); ++k) if (k == c || !mx.state().channels[size_t(c)].stereoLinked) mx.state().channels[size_t(k)].pan = 0.0f;
        eng.sync(); if (onStructure) onStructure(); rebuild(); pick(c);
    }
    // SUBMIX mode: click an output to make its mix the one the channel faders show (TotalMix 19.3). Solo then works on that output only.
    void selectSubmix(int bus) {
        if (bus < 0 || bus >= int(mx.state().buses.size())) return;
        subCtx.bus = wm::mixer::mixSource(mx.state(), bus);   // monitors B, C, ... play the Main mix unless they have their own
        applySubmixMode(); if (subView) rebuildSoon();
    }
    bool inSubView(int c) const { return subCtx.bus >= 0 && c < rt.inputs() && subCtx.bus < rt.outputs() && rt.routed(c, subCtx.bus); }
    void applySubmixMode() {
        subCtx.rt = &rt; subCtx.active = !routeFree;
        if (subCtx.bus < 0 || subCtx.bus >= int(mx.state().buses.size())) subCtx.bus = juce::jmax(0, wm::mixer::crMainIndex(mx.state()));
        mx.state().fn.soloBus = routeFree ? -1 : subCtx.bus;
        for (auto& s : strips) { s->submixSelected = subCtx.active && s->isBus && s->idx == subCtx.bus; s->refresh(); s->repaint(); }
        modeSub.setToggleState(!routeFree, juce::dontSendNotification); modeFree.setToggleState(routeFree, juce::dontSendNotification);
        wm::mixer::settings().setOpt("routeMode", routeFree ? 1.0f : 0.0f);
        if (onControlRoom) onControlRoom();
    }
    void submixMenu(int bus) {
        auto& st = mx.state(); juce::PopupMenu m, cp, mi;
        for (int b = 0; b < int(st.buses.size()); ++b) if (b != bus && st.buses[size_t(b)].followOf < 0) { cp.addItem(1000 + b, juce::String(st.buses[size_t(b)].name)); mi.addItem(2000 + b, juce::String(st.buses[size_t(b)].name)); }
        const bool sharesMain = wm::mixer::mixSource(st, bus) != bus;   // this monitor plays the Main mix: copy, mirror and clear belong to Main
        m.addItem(1, sharesMain ? "Plays the Main mix (select it)" : "Use as current submix", true, !routeFree && subCtx.bus == wm::mixer::mixSource(st, bus));
        if (!sharesMain) { m.addSubMenu("Copy this mix to", cp); m.addSubMenu("Mirror this output to", mi); m.addItem(2, "Clear this mix"); }
        m.addSeparator(); m.addSubMenu(speakerTitle(bus), speakerMenu(bus));
        {   // monitor checks and speaker care (this output only)
            const auto& ob = st.buses[size_t(bus)]; juce::PopupMenu chk, trim, mv;
            const bool six = wm::mixer::surroundCompanions(st, bus).size() >= 2;
            mv.addItem(8030, "Stereo", true, ob.meterView == 0 || (ob.meterView == 2 && !six)); mv.addItem(8031, "Mono", true, ob.meterView == 1); mv.addItem(8032, six ? "5.1 (six bars while it plays 5.1)" : "5.1 (this output has two channels)", six, six && ob.meterView == 2);
            static const char* cn[5] = {"Stereo", "Left on both speakers", "Right on both speakers", "Side only (L-R)", "Swap left and right"};
            for (int k = 0; k < 5; ++k) chk.addItem(3000 + k, cn[k], true, ob.check == k);
            for (int t = -12; t <= 12; ++t) trim.addItem(4100 + t, (t > 0 ? "+" : "") + juce::String(t) + " dB", true, std::fabs(ob.trimDb - float(t)) < 0.05f);
            m.addSubMenu("Level meter", mv);
            m.addSeparator(); m.addSubMenu("Listen check", chk);
            m.addItem(3010, "Polarity left", true, ob.polL); m.addItem(3011, "Polarity right", true, ob.polR);
            m.addSubMenu("Speaker trim (" + juce::String(ob.trimDb, 1) + " dB)", trim);
            m.addItem(3012, "Safety limiter (-0.3 dBFS)", true, ob.limiter);
            m.addItem(3013, "Room EQ (edit on the FX page)", true, ob.roomEqOn);
            const bool mon = wm::mixer::isMonitorBus(st, bus);
            if (mon) {   // subwoofer: which output plays the lows of this monitor, the crossover and the level
                juce::PopupMenu sb, sf, sl; sb.addItem(6000, "None", true, ob.subBus < 0);
                for (int b = 0; b < int(st.buses.size()); ++b) if (b != bus && !wm::mixer::isMonitorBus(st, b) && st.buses[size_t(b)].followOf < 0) sb.addItem(6001 + b, juce::String(st.buses[size_t(b)].name), true, ob.subBus == b);
                for (int f : {40, 50, 60, 70, 80, 90, 100, 120, 150}) sf.addItem(6100 + f, juce::String(f) + " Hz", true, std::fabs(ob.subHz - float(f)) < 0.5f);
                for (int d = -12; d <= 6; ++d) sl.addItem(6420 + d, (d > 0 ? "+" : "") + juce::String(d) + " dB", true, std::fabs(ob.subDb - float(d)) < 0.05f);
                sb.addSeparator(); sb.addItem(6500, "Subwoofer on", ob.subBus >= 0, ob.subOn); sb.addSubMenu("Crossover (" + juce::String(int(ob.subHz)) + " Hz)", sf); sb.addSubMenu("Sub level (" + juce::String(int(ob.subDb)) + " dB)", sl);
                m.addSubMenu("Subwoofer output", sb);
                if (bus != wm::mixer::crMainIndex(st)) m.addItem(3016, "Own mix (off: plays the Main mix)", true, ob.ownMix);
            }
            m.addSeparator(); m.addItem(3014, "Talkback reaches this output", !wm::mixer::isPhonesBus(st, bus), ob.talkTo || wm::mixer::isPhonesBus(st, bus)); m.addItem(3015, "No Trim (channel faders do not change this mix)", true, ob.noTrim);
            if (tmLinked && tmLinked() && ob.hwFirst >= 0) m.addItem(3017, "Loopback (TotalMix: record this output)", true, ob.loopback);
            juce::PopupMenu cm, em; for (int i = 0; i < 9; ++i) cm.addItem(7000 + i, stripColourName(i), true, ob.colour == i);
            for (size_t i = 0; i < emojiList().size(); ++i) em.addItem(7100 + int(i), emojiText(i), true, emojiIndex(ob.emoji) == int(i));
            m.addSeparator(); m.addItem(7500, "Rename..."); m.addSubMenu("Colour", cm); m.addSubMenu("Icon", em); m.addItem(7501, "Narrow strip", true, ob.narrow); m.addItem(7502, "Hide this strip", bus != wm::mixer::crMainIndex(st));
        }
        m.showMenuAsync(juce::PopupMenu::Options(), [this, bus, safe = juce::Component::SafePointer<MockMixerView>(this)](int r) {
            if (!safe || r <= 0) return;
            if (r == 1) { routeFree = false; selectSubmix(bus); return; }
            if (r == 7500) { for (auto& s : strips) if (s->isBus && s->idx == bus) { s->rename(); break; } return; }
            if (onBeforeEdit) onBeforeEdit();
            if (bus >= int(mx.state().buses.size())) return;
            if (r >= 8030 && r <= 8032) { mx.state().buses[size_t(bus)].meterView = r - 8030; refreshStrips(); return; }
            if (r >= 8020 && r <= 8022) { if (wm::mixer::setSockets(mx.state(), bus, wm::mixer::Sockets(r - 8020))) speakersChanged(-1); return; }
            if (r >= 8000 && r < 8020) { makeSpeaker(bus, r - 8001); return; }
            if (r >= 6000 && r < 8000) {
                auto& ob = mx.state().buses[size_t(bus)];
                if (r == 6000) ob.subBus = -1; else if (r < 6100) { ob.subBus = r - 6001; ob.subOn = true; } else if (r < 6400) ob.subHz = float(r - 6100); else if (r < 6500) ob.subDb = float(r - 6420); else if (r == 6500) ob.subOn = !ob.subOn;
                else if (r < 7100) ob.colour = r - 7000; else if (r < 7500) ob.emoji = emojiList()[size_t(r - 7100)]; else if (r == 7501) ob.narrow = !ob.narrow;
                else if (r == 7502) { ob.hidden = true; rebuild(); if (onStructure) onStructure(); return; }
                refreshStrips(); relayoutRows(); if (r >= 7000 && onStructure) onStructure(); if (onControlRoom) onControlRoom(); return;
            }
            if (r >= 3000 && r < 4200) {
                if (bus >= int(mx.state().buses.size())) return;
                auto& ob = mx.state().buses[size_t(bus)];
                if (r < 3005) ob.check = r - 3000; else if (r == 3010) ob.polL = !ob.polL; else if (r == 3011) ob.polR = !ob.polR; else if (r == 3012) ob.limiter = !ob.limiter;
                else if (r == 3013) { ob.roomEqOn = !ob.roomEqOn; ob.room.eqOn = ob.roomEqOn; } else if (r == 3014) ob.talkTo = !ob.talkTo; else if (r == 3015) ob.noTrim = !ob.noTrim; else if (r == 3017) ob.loopback = !ob.loopback;
                else if (r == 3016) { if (!ob.ownMix) wm::mixer::copySubmix(rt, wm::mixer::crMainIndex(mx.state()), bus); ob.ownMix = !ob.ownMix; selectSubmix(bus); }
                else if (r >= 4088) ob.trimDb = float(r - 4100);
                refreshStrips(); if (onControlRoom) onControlRoom(); return;
            }
            if (r == 2) wm::mixer::clearSubmix(rt, bus);
            else if (r >= 1000 && r < 3000) {
                const int to = r % 1000; if (to >= int(mx.state().buses.size())) return;
                if (wm::mixer::mixSource(mx.state(), to) != to) mx.state().buses[size_t(to)].ownMix = true;   // a monitor that gets a mix copied to it has its own from now on
                if (r >= 2000) wm::mixer::mirrorSubmix(mx.state(), rt, bus, to); else wm::mixer::copySubmix(rt, bus, to);
            }
            refreshStrips(); if (onControlRoom) onControlRoom();
        });
    }
    // Speakers: any output can be A, B, C, D ..., or none (mixer/Speakers.h)
    juce::String speakerTitle(int bus) { const int k = wm::mixer::speakerRank(mx.state(), bus); return k < 0 ? juce::String("Use as speaker") : "Speaker " + juce::String::charToString(juce::juce_wchar('A' + k)); }
    juce::PopupMenu speakerMenu(int bus) {
        using namespace wm::mixer; const auto& st = mx.state(); juce::PopupMenu m; const auto v = monitorBuses(st); const int me = speakerRank(st, bus), n = int(v.size());
        if (me < 0 && !canBeSpeaker(st, bus)) { m.addItem(8019, st.buses[size_t(bus)].hwFirst < 0 ? "Programs record this output, it reaches no speaker" : "Not possible for this output", false); return m; }
        m.addItem(8000, me >= 0 && n < 2 ? "Not a speaker (one speaker has to stay)" : "Not a speaker", me < 0 || n > 1, me < 0);
        for (int k = 0; k < juce::jmin(kMaxSpeakers, me >= 0 ? n : n + 1); ++k) {
            juce::String t = "Speaker " + juce::String::charToString(juce::juce_wchar('A' + k)) + (k == 0 ? " (Main)" : "");
            if (k < n && k != me) t += (me >= 0 ? ", swap with " : ", instead of ") + juce::String(juce::CharPointer_UTF8(st.buses[size_t(v[size_t(k)])].name.c_str()));
            m.addItem(8001 + k, t, true, k == me);
        }
        m.addSeparator(); const auto& b = st.buses[size_t(bus)];
        if (b.hwFirst < 0) { m.addItem(8018, "Plays on: Settings, Devices", false); return m; }
        const int base = b.hwFirst / 2 * 2; const auto now = socketsOf(b); const juce::String taken = " (used by another output)";
        const juce::String t[3] = {"Stereo pair, ", "One mono speaker, ", "One mono speaker, "}, where[3] = {juce::String(ioName(base, true)), juce::String(ioName(base, false)), juce::String(ioName(base + 1, false))};
        for (int k = 0; k < 3; ++k) { const bool can = now == Sockets(k) || canUseSockets(st, bus, Sockets(k)); m.addItem(8020 + k, t[k] + where[k] + (can ? juce::String() : taken), can, now == Sockets(k)); }
        return m;
    }
    void makeSpeaker(int bus, int rank) { const int old = wm::mixer::crMainIndex(mx.state()); if (wm::mixer::setSpeaker(mx.state(), rt, bus, rank)) speakersChanged(old); }
    void speakersChanged(int oldMain) {   // the faders stay on the Main mix when another output became A
        if (oldMain >= 0 && subCtx.bus == oldMain) subCtx.bus = wm::mixer::crMainIndex(mx.state());
        if (subCtx.bus >= 0 && subCtx.bus < int(mx.state().buses.size())) subCtx.bus = wm::mixer::mixSource(mx.state(), subCtx.bus);
        eng.sync(); refreshAll(); if (onStructure) onStructure(); if (onControlRoom) onControlRoom();
    }
    void updateLit() { for (auto& s : strips) if (!s->isBus) s->setLit(fxOpen_ && s->idx == selectedChannel, panelOpen_ && s->idx == selectedChannel); }
    MockStrip* stripFor(int c) { for (auto& s : strips) if (!s->isBus && s->idx == c) return s.get(); return nullptr; }
    // lay the strips out in each row; the settings column and the FX panel sit right after the selected strip of its row
    void relayoutRows() {
        MockRow* rows[4] = {&rIn, &rPb, &rOut, &rCr};
        const int gap = 6, w = areaW;
        // 2 ROW (TotalMix 19.5.1): inputs and playbacks side by side in one row, outputs below. The split follows how many strips each side has.
        int want[4] = {0, 0, 0, 0}; for (int k = 0; k < 4; ++k) want[k] = rowWidth(*rows[k]);
        int wIn = w, wPb = w;
        if (twoRow) { const int tot = juce::jmax(1, want[0] + want[1]); wIn = juce::jlimit(200, w - gap - 200, (w - gap) * juce::jmax(1, want[0]) / tot); wPb = w - gap - wIn; }
        const int crW = juce::jmin(want[3] + 2, w - gap - 226); const bool hasCr = want[3] > 0; rCr.setVisible(hasCr);
        const int widths[4] = {wIn, wPb, hasCr ? w - crW - gap : w, crW};
        const bool wrapIn = wm::mixer::settings().getOpt("rowsIn", 0) > 0.5f && !twoRow;   // Settings, 2-row inputs: the input row wraps onto a second line
        for (int k = 0; k < 4; ++k) {
            auto* row = rows[k]; int x = 0, y = 0, right = 0; bool hostsFx = false, fxSecond = false;
            const bool wrap = wrapIn && k == 0 && want[0] > widths[0] - 2;
            for (auto& s : strips) {
                if (s->getParentComponent() != &row->inner) continue;
                const int sw = s->stripW(), extra = !s->isBus && s->idx == selectedChannel ? (panelOpen_ ? 108 : 0) + (fxOpen_ ? 214 : 0) : 0;
                if (wrap && y == 0 && x + sw + extra > widths[k] - 2) { x = 0; y = 247; }
                s->setBounds(x, y, sw, 247); x += sw;
                if (!s->isBus && s->idx == selectedChannel) {
                    if (panelOpen_) { row->inner.addAndMakeVisible(settings); settings.setBounds(x, y, 108, 247); x += 108; }
                    if (fxOpen_) { row->inner.addAndMakeVisible(fxPanel); fxPanel.setBounds(x, y, 214, 366); fxPanel.toFront(false); x += 214; hostsFx = true; fxSecond = y > 0; }
                }
                right = juce::jmax(right, x);
            }
            const int lines = wrap && y > 0 ? 2 : 1;
            row->innerH = hostsFx && (lines == 1 || fxSecond) ? 247 * (lines - 1) + 372 : MockRow::kStripH * lines;
            want[k] = right;
        }
        int y = 0;
        rIn.setBounds(0, y, wIn, rIn.fullH());
        if (twoRow) { rPb.setBounds(wIn + gap, y, wPb, rPb.fullH()); y += juce::jmax(rIn.fullH(), rPb.fullH()) + gap; }
        else { y += rIn.fullH() + gap; rPb.setBounds(0, y, w, rPb.fullH()); y += rPb.fullH() + gap; }
        rOut.setBounds(0, y, widths[2], rOut.fullH()); rCr.setBounds(w - crW, y, crW, rCr.fullH()); y += juce::jmax(rOut.fullH(), hasCr ? rCr.fullH() : 0);
        for (int k = 0; k < 4; ++k) rows[k]->setContentWidth(want[k]);
        totalH = y; body.setBounds(0, -scrollY(), areaW, totalH); lockPane.setBounds(0, 0, areaW, getHeight()); repaint();
    }
    int rowWidth(MockRow& row) {
        int x = 0; for (auto& s : strips) if (s->getParentComponent() == &row.inner) x += s->stripW() + (!s->isBus && s->idx == selectedChannel ? (panelOpen_ ? 108 : 0) + (fxOpen_ ? 214 : 0) : 0);
        return x;
    }
    int scrollPx = 0; int totalH = 0;
    int scrollY() { scrollPx = juce::jlimit(0, juce::jmax(0, totalH - getHeight()), scrollPx); return scrollPx; }
    void scrollBy(float dy) { scrollPx -= int(dy * 160.0f); body.setTopLeftPosition(0, -scrollY()); }
    // ---- sidebar
    void setupSidebar() {
        addAndMakeVisible(sidebar); sidebar.setInterceptsMouseClicks(false, true);
        auto b = [this](MockButton& x, const juce::String& t, const char* tip, std::function<void()> f) { x.setButtonText(t); x.setTooltip(tip); x.fill = mx_::pill; x.edge = mx_::pillEdge; x.textCol = mx_::ink; x.fontSize = 9.0f; x.bold = true; x.radius = 4.0f; x.onClick = std::move(f); sidebar.addAndMakeVisible(x); };
        devLabel.setFont(mx_::f(9.0f)); devLabel.setMinimumHorizontalScale(0.7f); devLabel.setColour(juce::Label::textColourId, mx_::ink); devLabel.setColour(juce::Label::backgroundColourId, mx_::slot); devLabel.setText("Digiface USB", juce::dontSendNotification);
        devLabel.setTooltip("Interface and connection status"); devLabel.setJustificationType(juce::Justification::centred); sidebar.addAndMakeVisible(devLabel);
        b(undoB, juce::CharPointer_UTF8("\xE2\x86\xB6"), "Undo", [this] { if (onUndo) onUndo(); }); b(redoB, juce::CharPointer_UTF8("\xE2\x86\xB7"), "Redo", [this] { if (onRedo) onRedo(); });
        for (auto* x : {&undoB, &redoB}) { x->circle = true; x->fontSize = 12.0f; }
        b(muteAll, "M", "Master mute: lit while any channel is muted. Click to switch all mutes off; click again to switch the same ones on", [this] { wm::mixer::toggleMasterMute(mx.state(), master); refreshStrips(); });
        b(soloAll, "S", "Master solo: lit while any channel is soloed. Click to switch all solos off; click again to switch the same ones on", [this] { wm::mixer::toggleMasterSolo(mx.state(), master); refreshStrips(); });
        for (auto* x : {&muteAll, &soloAll}) { x->circle = true; x->fontSize = 9.0f; }
        auto sh = [this, &b](MockButton& x, const juce::String& t, const char* tip, bool* flag) { b(x, t, tip, [this, &x, flag] { *flag = !*flag; x.setToggleState(*flag, juce::dontSendNotification); applyShow(); }); x.setToggleState(*flag, juce::dontSendNotification); x.fill = mock::tc(0xff3308af); x.edge = mock::tc(0xff3308af); x.radius = 8.0f; x.fontSize = 8.0f; x.fillOn = mock::tc(0xff01fcdc); x.textOn = juce::Colours::black; };
        sh(showFxB, "FX", "Show the FX button on channel strips", &showFx); sh(showTrimB, "TRIM", "Show the T (trim) button on channel strips", &showTrim); sh(showNamesB, "NAMES", "Show the hardware label under each strip", &showNames);
        b(storeB, "Store", "Store the current mix as a new snapshot. To overwrite one, click the disk next to it", [this] { const auto was = snapNames; if (onStoreSnap) onStoreSnap(); refreshSnaps(); for (auto& n : snapNames) if (std::find(was.begin(), was.end(), n) == was.end()) snapOn = n; });
        b(reverbB, juce::CharPointer_UTF8("FX \xC2\xB7 Reverb / Echo   \xE2\x96\xB8"), "Reverb and echo of the FX bus", [this] { if (onOpenReverb) onOpenReverb(); });
        reverbB.fill = mock::tc(0xff3308af); reverbB.edge = mock::tc(0xff3308af); reverbB.textCol = juce::Colours::white; reverbB.radius = 3.0f; reverbB.fontSize = 9.0f;
        b(crDim, "dim", "Dim the control room outputs by the dim amount; click again to return to the previous level", [this] { auto* f = cr0(); if (!f) return; bool v = !f->dim; eachCr([v](wm::mixer::Bus& b) { b.dim = v; }); refreshStrips(); });
        b(crMono, "mono", "Mono check: sums left and right on the control room outputs so you can hear if the mix holds in mono; click again for stereo (WhiskerMix's own output; the Digiface hardware mixer mono write is not decoded yet)", [this] { auto* f = cr0(); if (!f) return; bool v = !f->mono; eachCr([v](wm::mixer::Bus& b) { b.mono = v; }); refreshStrips(); });
        for (auto* x : {&crDim, &crMono}) { x->fillOn = mock::tc(0xffff9000); x->textOn = juce::Colours::black; x->fontSize = 10.0f; }
        dimKnob.setRange(-40.0, -3.0, 1.0); dimKnob.setDoubleClickReturnValue(true, -20.0); dimKnob.setTooltip("How far dim lowers the output, in dB (default -20; double-click resets)"); sidebar.addAndMakeVisible(dimKnob);
        dimKnob.onValueChange = [this] { float d = float(dimKnob.getValue()); eachCr([d](wm::mixer::Bus& b) { b.dimDb = d; }); sidebar.repaint(); };
        b(spkB, "monitor A", "Switch to the next monitor output (A, B, C, ...); only one plays at a time", [this] { wm::mixer::stepMonitor(mx.state(), 1); refreshStrips(); });
        spkB.setVisible(false);   // replaced by one button per monitor (monBtn)
        for (int k = 0; k < wm::mixer::kMaxSpeakers; ++k) {   // one button per monitor output: A B C (D to H), like the mockup's control room; the lit one plays
            b(monBtn[k], juce::String::charToString(wm::mixer::monitorLetter(k)), "Play this monitor output; the others go silent (only one plays at a time)", [this, k] { wm::mixer::selectMonitor(mx.state(), k); refreshStrips(); });
            monBtn[k].fillOn = mock::tc(0xffff9000); monBtn[k].textOn = juce::Colours::black; monBtn[k].fontSize = 11.0f;
        }
        b(crLink, "link", "Link the monitor volumes (A, B, C, ...): moving one monitor's volume or pressing a volume key moves all the others by the same number of dB, so the level differences you set between them stay. Use it to compare a mix across monitors at matched loudness; click again to unlink", [this] { bool v = !monitorsLinked(); eachCr([v](wm::mixer::Bus& b) { b.link = v; }); refreshStrips(); });
        crLink.fillOn = mock::tc(0xff2dd4bf); crLink.textOn = juce::Colours::black; crLink.fontSize = 10.0f;
        b(crNoise, "noise", "Pink noise (-20 dBFS RMS, before the monitor volume) on the monitor that is playing, to match the loudness of the monitors with a meter. It follows the monitor you switch to, goes through that monitor's volume, and switches off by itself after five minutes. Start with the volume low.", [this] { if (onTestNoise) { onTestNoise(!(testNoiseOn && testNoiseOn())); syncNoiseButton(); } });
        crNoise.fillOn = mock::tc(0xffff6aa5); crNoise.textOn = juce::Colours::black; crNoise.fontSize = 10.0f;
        // TotalMix control room functions (RME guide 19.4): Recall, Talkback, External input; and Mute FX for WhiskerMix's own effects
        auto crCmd = [this](wm::mixer::MonitorCmd c) { wm::mixer::applyMonitorCmd(mx.state(), c); refreshStrips(); if (onControlRoom) onControlRoom(); };
        b(crRecall, "Recall", "Set the playing monitor to the listening level stored in Settings (Main out recall)", [crCmd] { crCmd(wm::mixer::MonitorCmd::Recall); });
        b(crTalk, "Talkback", "Send the talkback microphone (Settings, Talkback input) to the Phones outputs and lower what else plays there", [crCmd] { crCmd(wm::mixer::MonitorCmd::TalkbackToggle); });
        b(crExt, "Ext. input", "Play the external input (Settings, External input) on the monitor outputs instead of the mix", [crCmd] { crCmd(wm::mixer::MonitorCmd::ExtInputToggle); });
        b(crMuteFx, "Mute FX", "Silence the FX sends and the reverb and echo (WhiskerMix's own effects)", [crCmd] { crCmd(wm::mixer::MonitorCmd::MuteFxToggle); });
        b(crFed, juce::CharPointer_UTF8("Main fed by  \xE2\x96\xBE"), "Choose which sources play on the monitor outputs; the routing of an unticked source is kept and comes back when ticked", [this] { showFedMenu(); });
        for (auto* x : {&crTalk, &crExt, &crMuteFx}) { x->fillOn = mock::tc(0xffff9000); x->textOn = juce::Colours::black; x->fontSize = 10.0f; }
        crRecall.fontSize = 10.0f;
        b(refB, "REF", "Reference track: a finished song at the loudness of your mix. Click to switch between mix and reference on the monitors; right-click to load a song, match, loop position", [this] { if (onRef) onRef(juce::ModifierKeys::currentModifiers.isPopupMenu()); });
        refB.fillOn = mock::tc(0xffffd100); refB.textOn = juce::Colours::black; refB.fontSize = 9.0f; refB.setTriggeredOnMouseDown(true);
        b(assignB, juce::CharPointer_UTF8("Assign  \xE2\x96\xBE"), "Choose which outputs are the speakers (A, B, C, D ...), the phones and the cue, and which sockets or system output they use. Also in the menu of every output: right-click it, Speaker", [this] { showAssignMenu(); });
        spkB.fillOn = mock::tc(0xffff9000); spkB.textOn = juce::Colours::black; spkB.fontSize = 10.0f;
        auto vo = [this](MockButton& x, const char* t, const char* tip) { x.setButtonText(t); x.setTooltip(tip); x.fill = mock::tc(0xff3308af); x.edge = mock::tc(0xff3308af); x.textCol = juce::Colours::white; x.fillOn = juce::Colours::white; x.textOn = mock::tc(0xff3308af); x.radius = 8.0f; x.fontSize = 8.0f; x.bold = true; sidebar.addAndMakeVisible(x); };
        vo(modeSub, "SUBMIX", "Routing mode SUBMIX: click an output to make it the current mix; the channel faders then set each channel's level in that output (T on a channel moves it in every mix). Right-click an output to copy, mirror or clear its mix"); vo(modeFree, "FREE", "Routing mode FREE: the channel faders are plain channel faders for every output; per-output levels are set on the Routing page");
        modeSub.setToggleState(true, juce::dontSendNotification);
        modeSub.onClick = [this] { routeFree = false; applySubmixMode(); };
        modeFree.onClick = [this] { routeFree = true; applySubmixMode(); };
        routeFree = wm::mixer::settings().getOpt("routeMode", 0.0f) > 0.5f;
        vo(meterPost, "PEAK", "The number above each fader shows the held peak level (the bar is always RMS, the yellow line the peak)"); vo(meterRms, "RMS", "The number above each fader shows the RMS level (Settings: RMS +3 dB, peak hold time, full scale samples for OVR)");
        meterPost.setToggleState(true, juce::dontSendNotification);
        meterPost.onClick = [this] { meterIsRms = false; meterPost.setToggleState(true, juce::dontSendNotification); meterRms.setToggleState(false, juce::dontSendNotification); };
        meterRms.onClick = [this] { meterIsRms = true; meterPost.setToggleState(false, juce::dontSendNotification); meterRms.setToggleState(true, juce::dontSendNotification); };
        vo(meterFx, "POST", "Post FX: the input and playback meters show the level after the channel's own EQ, dynamics and effects. Off: the level that comes in");
        eng.setPostFxMeters(wm::mixer::settings().getOpt("postFx", 0) > 0.5f); meterFx.setToggleState(eng.postFxMeters(), juce::dontSendNotification);
        meterFx.onClick = [this] { const bool v = !eng.postFxMeters(); eng.setPostFxMeters(v); meterFx.setToggleState(v, juce::dontSendNotification); wm::mixer::settings().setOpt("postFx", v ? 1.0f : 0.0f); if (onPrefs) onPrefs(); };
        twoRow = wm::mixer::settings().getOpt("twoRow", 0) > 0.5f; vo(show2Row, "2 ROW", "Two rows: inputs and playbacks side by side, outputs below"); show2Row.setToggleState(twoRow, juce::dontSendNotification);
        show2Row.onClick = [this] { twoRow = !twoRow; show2Row.setToggleState(twoRow, juce::dontSendNotification); wm::mixer::settings().setOpt("twoRow", twoRow ? 1.0f : 0.0f); if (onPrefs) onPrefs(); relayoutRows(); };
        for (auto* x : {&showFxB, &showTrimB, &showNamesB}) { x->fillOn = juce::Colours::white; x->textOn = mock::tc(0xff3308af); }
        auto menuBar = [this](MockButton& x, const juce::String& t, const char* tip, const char* what) { x.setButtonText(t); x.setTooltip(tip); x.fill = mock::tc(0xff3308af); x.edge = mock::tc(0xff3308af); x.textCol = juce::Colours::white; x.radius = 3.0f; x.fontSize = 9.0f; x.bold = true; sidebar.addAndMakeVisible(x);
            x.onClick = [&x, what] { juce::PopupMenu m; m.addItem(1, juce::String(what) + " (coming soon)", false); m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&x)); }; };
        menuBar(groupsB, juce::CharPointer_UTF8("Groups   \xE2\x96\xB8"), "Fader, mute and solo groups (4 each), and the temporary fader group (Shift-click faders)", "Groups");
        groupsB.onClick = [this] { showGroupsMenu(); };
        menuBar(presetsB, juce::CharPointer_UTF8("Layout presets   \xE2\x96\xB8"), "Which strips show, narrow strips, open panels: six presets, and the Sub view (only the strips of the current mix)", "Layout presets");
        presetsB.onClick = [this] { showLayoutMenu(); };
        menuBar(remoteB, juce::CharPointer_UTF8("Remote \xC2\xB7 MIDI / OSC   \xE2\x96\xB8"), "MIDI and OSC remote control: what is on", "Remote");
        remoteB.onClick = [this] {
            auto& p = wm::mixer::settings(); juce::PopupMenu m;
            const bool midiOn = p.getOpt("rcMidi", 0) > 0.5f, oscOn = p.getOpt("rcOsc", 0) > 0.5f;
            m.addItem(1, "MIDI control" + (p.rcMidiIn.empty() ? juce::String(": no input (gear menu, MIDI control input)") : ": " + juce::String(p.rcMidiIn)), !p.rcMidiIn.empty(), midiOn && !p.rcMidiIn.empty());
            m.addItem(2, "OSC control, UDP port " + juce::String(int(p.getOpt("oscPort", 7001) + 0.5f)) + " in, " + juce::String(int(p.getOpt("oscPortOut", 9001) + 0.5f)) + " out", true, oscOn);
            m.addItem(3, "Mackie Control on the MIDI remotes", true, p.getOpt("rcMackie", 1) > 0.5f);
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&remoteB), [](int r) {
                auto& q = wm::mixer::settings();
                if (r == 1) q.setOpt("rcMidi", q.getOpt("rcMidi", 0) < 0.5f); else if (r == 2) q.setOpt("rcOsc", q.getOpt("rcOsc", 0) < 0.5f); else if (r == 3) q.setOpt("rcMackie", q.getOpt("rcMackie", 1) < 0.5f); });
        };
        snaps.setTooltip("Snapshots: click to load, the disk overwrites, right-click to rename or delete"); snaps.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack); snaps.setModel(&snapModel); snapModel.owner = this; snaps.setRowHeight(14); sidebar.addAndMakeVisible(snaps);
        for (int i = 0; i < 8; ++i) { auto& x = tmSnapB[i]; x.setButtonText("TM " + juce::String(i + 1)); x.fontSize = 9.0f; x.setTooltip("Load TotalMix snapshot " + juce::String(i + 1) + ". Lit: the one TotalMix has active"); x.onClick = [this, i] { if (onTmSnap) onTmSnap(i + 1); }; sidebar.addChildComponent(x); }
        sidebar.addAndMakeVisible(loudPanel); loudPanel.onReset = [this] { eng.loudness().resetRequest = true; }; loudPanel.scope = [this](float* l, float* r, int n) { return eng.scope(l, r, n); };
    }
    // Layout presets (TotalMix 19.5.3): per preset which strips are hidden or narrow, which rows are closed, 2 ROW and the Sub view. Saved in the settings.
    std::string layoutNow() {
        auto& st = mx.state(); std::string o = "c"; auto fl = [](bool h, bool n) { return char('0' + (h ? 1 : 0) + (n ? 2 : 0)); };
        for (auto& c : st.channels) o += fl(c.hidden, c.narrow);
        o += "b"; for (auto& b : st.buses) o += fl(b.hidden, b.narrow);
        o += "r"; for (auto* r : {&rIn, &rPb, &rOut, &rCr}) o += r->collapsed ? '1' : '0';
        o += twoRow ? '1' : '0'; o += subView ? '1' : '0'; return o;
    }
    void applyLayout(const std::string& s) {
        auto& st = mx.state(); const size_t b = s.find('b'), r = s.find('r'); if (s.empty() || s[0] != 'c' || b == std::string::npos || r == std::string::npos) return;
        for (size_t i = 0; i < st.channels.size(); ++i) { const int f = 1 + i < b ? s[1 + i] - '0' : 0; st.channels[i].hidden = f & 1; st.channels[i].narrow = f & 2; }
        for (size_t i = 0; i < st.buses.size(); ++i) { const int f = b + 1 + i < r ? s[b + 1 + i] - '0' : 0; st.buses[i].hidden = f & 1; st.buses[i].narrow = f & 2; }
        MockRow* rows[4] = {&rIn, &rPb, &rOut, &rCr}; for (size_t k = 0; k < 4; ++k) if (r + 1 + k < s.size()) rows[k]->collapsed = s[r + 1 + k] == '1';
        if (r + 6 < s.size()) { twoRow = s[r + 5] == '1'; subView = s[r + 6] == '1'; }
        show2Row.setToggleState(twoRow, juce::dontSendNotification); wm::mixer::settings().setOpt("twoRow", twoRow ? 1.0f : 0.0f); rebuild(); if (onStructure) onStructure();
    }
    void showLayoutMenu() {
        juce::PopupMenu m, store; auto& p = wm::mixer::settings(); const auto now = layoutNow();
        m.addItem(1, "All strips"); m.addItem(2, "Sub view: only the strips of the current mix", true, subView); m.addItem(3, "Narrow every strip"); m.addItem(4, "Widen every strip"); m.addSeparator();
        for (int k = 1; k <= 6; ++k) { const auto s = p.getStr("layout" + std::to_string(k)); m.addItem(10 + k, "Layout " + juce::String(k) + (s.empty() ? " (empty)" : ""), !s.empty(), !s.empty() && s == now); store.addItem(20 + k, "Layout " + juce::String(k)); }
        m.addSeparator(); m.addSubMenu("Store the current layout in", store);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetsB), [this, safe = juce::Component::SafePointer<MockMixerView>(this)](int r) {
            if (!safe || r <= 0) return;
            auto& st = mx.state(); auto& q = wm::mixer::settings();
            if (r == 1) { for (auto& c : st.channels) c.hidden = false; for (auto& b : st.buses) b.hidden = false; subView = false; }
            else if (r == 2) subView = !subView;
            else if (r == 3 || r == 4) { for (auto& c : st.channels) c.narrow = r == 3; for (auto& b : st.buses) b.narrow = r == 3; }
            else if (r > 20) { q.setStr("layout" + std::to_string(r - 20), layoutNow()); if (onPrefs) onPrefs(); return; }
            else if (r > 10) { applyLayout(q.getStr("layout" + std::to_string(r - 10))); if (onPrefs) onPrefs(); return; }
            rebuild(); if (onStructure) onStructure();
        });
    }
    // The disk on a snapshot's row: the first click asks "Overwrite?", the second one within four seconds stores the current mix there.
    void overwriteSnap(std::string n) { snapAsk.clear(); if (!onSnapEdit) return; onSnapEdit(1, n, {}); snapOn = snapSaved = n; refreshSnaps(); snapLater(1800); }
    void snapDisk(std::string n) { if (snapAsk == n) { overwriteSnap(n); return; } snapAsk = n; snapSaved.clear(); snaps.repaint(); snapLater(4000); }
    void snapLater(int ms) { const int id = ++snapTick; juce::Timer::callAfterDelay(ms, [this, id, safe = juce::Component::SafePointer<MockMixerView>(this)] { if (safe && id == snapTick) { snapAsk.clear(); snapSaved.clear(); snaps.repaint(); } }); }
    std::string snapOn, snapAsk, snapSaved; int snapTick = 0;   // loaded or stored last / waits for the second click / just stored
    void snapMenu(int row) {
        if (row < 0 || row >= int(snapNames.size())) return; const std::string n = snapNames[size_t(row)]; juce::PopupMenu m;
        m.addItem(1, "Overwrite with the current mix"); m.addItem(2, "Rename..."); m.addItem(3, "Delete");
        m.showMenuAsync(juce::PopupMenu::Options(), [this, n, safe = juce::Component::SafePointer<MockMixerView>(this)](int r) {
            if (!safe || r <= 0 || !onSnapEdit) return;
            if (r == 1) { overwriteSnap(n); return; }
            if (r != 2) { onSnapEdit(r, n, {}); refreshSnaps(); return; }
            askName("Rename snapshot", juce::String(n), [this, n, safe](const std::string& t) { if (safe) { onSnapEdit(2, n, t); refreshSnaps(); } });
        });
    }
    void applyShow() { for (auto& s : strips) s->showParts(showFx, showTrim, showNames); }
    void layoutSidebar() {
        devLabel.setBounds(6, 6, 138, 22); undoB.setBounds(42, 34, 30, 22); redoB.setBounds(78, 34, 30, 22);
        muteAll.setBounds(40, 62, 22, 22); soloAll.setBounds(88, 62, 22, 22);
        modeSub.setBounds(14, 126, 58, 16); modeFree.setBounds(78, 126, 58, 16); meterPost.setBounds(14, 158, 38, 16); meterRms.setBounds(56, 158, 38, 16); meterFx.setBounds(98, 158, 38, 16);
        showFxB.setBounds(14, 190, 58, 16); showTrimB.setBounds(78, 190, 58, 16); show2Row.setBounds(14, 210, 58, 16); showNamesB.setBounds(78, 210, 58, 16);
        const int o = juce::jmax(0, sidebar.getHeight() - 620);   // Store, control room and the menus sit at the bottom, beside the control room strips
        sidebar.crOff = o;
        const bool loudFits = o >= 70;   // the loudness panel takes the bottom of the snapshot list when the window is tall enough
        loudPanel.setVisible(loudFits); if (loudFits) loudPanel.setBounds(6, 304 + o - 64, 138, 62);
        { const bool tm = tmSnapB[0].isVisible() && o >= 120; const int d = tm ? 46 : 0; for (int i = 0; i < 8; ++i) tmSnapB[i].setBounds(8 + (i % 4) * 34, 260 + (i / 4) * 21, 32, 18); snaps.setBounds(10, 260 + d, 130, 44 + o - d - (loudFits ? 68 : 0)); sidebar.snapHint = 262 + d; } storeB.setBounds(6, 308 + o, 138, 20);
        crDim.setBounds(6, 356 + o, 66, 18); crMono.setBounds(78, 356 + o, 66, 18); dimKnob.setBounds(14, 380 + o, 30, 30); crLink.setBounds(52, 386 + o, 44, 18); crNoise.setBounds(100, 386 + o, 44, 18);
        crRecall.setBounds(6, 436 + o, 66, 18); crTalk.setBounds(78, 436 + o, 66, 18); crExt.setBounds(6, 458 + o, 66, 18); crMuteFx.setBounds(78, 458 + o, 66, 18); crFed.setBounds(6, 480 + o, 90, 18); refB.setBounds(100, 480 + o, 44, 18);
        assignB.setBounds(6, 502 + o, 138, 18); syncCr();   // syncCr places the monitor buttons (A B C ...) in the row under the dim knob
        groupsB.setBounds(6, 530 + o, 138, 18); presetsB.setBounds(6, 552 + o, 138, 18); reverbB.setBounds(6, 574 + o, 138, 18); remoteB.setBounds(6, 596 + o, 138, 18);
    }
    static juce::String hwName(int hw, bool stereo) {
        if (hw >= 32) return stereo ? "PH 33/34" : "PH " + juce::String(hw + 1);
        return "ADAT " + juce::String(hw + 1) + (stereo ? "/" + juce::String(hw + 2) : juce::String());
    }
    // "Main fed by": the hardware inputs as one group, each software playback strip, and the external input. Ticks show what plays on the monitors.
    void showFedMenu() {
        auto& st = mx.state(); juce::PopupMenu m;
        bool anyIn = false, allIn = true;
        for (auto& c : st.channels) if (!c.playback) { anyIn = true; allIn = allIn && !c.mainFeedOff; }
        if (anyIn) m.addItem(1, "Hardware inputs (mix)", true, allIn);
        for (int i = 0; i < int(st.channels.size()); ++i) if (st.channels[size_t(i)].playback) m.addItem(100 + i, juce::String(st.channels[size_t(i)].name), true, !st.channels[size_t(i)].mainFeedOff);
        m.addSeparator(); m.addItem(2, "External input", st.fn.extIn >= 0, st.fn.extInput);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&crFed), [this, safe = juce::Component::SafePointer<MockMixerView>(this)](int r) {
            if (!safe || r <= 0) return;
            auto& s2 = mx.state();
            if (r == 1) { bool all = true; for (auto& c : s2.channels) if (!c.playback) all = all && !c.mainFeedOff; for (auto& c : s2.channels) if (!c.playback) c.mainFeedOff = all; }
            else if (r == 2) s2.fn.extInput = !s2.fn.extInput;
            else if (r >= 100 && r - 100 < int(s2.channels.size())) { auto& c = s2.channels[size_t(r - 100)]; c.mainFeedOff = !c.mainFeedOff; }
            refreshStrips(); if (onControlRoom) onControlRoom();
        });
    }
    // Assign dropdown, like TotalMix: the speakers (Main Out A, B, C, ...), Phones 1-4 and Cue/PFL to; each takes one output (or None).
    // Any socket pair can be picked; a pair without a strip gets one, and the strip moves into the control room section. Item id = role * 1000 + socket + 1.
    void showAssignMenu() {
        using namespace wm::mixer; auto& bs = mx.state().buses; juce::PopupMenu m; const auto sp = monitorBuses(mx.state()); const int n = int(sp.size());
        auto add = [&](int role, const juce::String& title, int holder, bool speaker) {
            juce::PopupMenu sub; sub.addItem(role * 1000, "None", !speaker || holder < 0 || n > 1, holder < 0);
            if (speaker) {   // a speaker can also be the screen output (HDMI or another sink) instead of a socket of the interface
                const int sc = screenBus(mx.state()); const bool old51 = sc >= 0 && bs[size_t(sc)].name == kSurroundNames[0];
                if (!old51) sub.addItem(role * 1000 + 999, "System out (HDMI / PipeWire)", true, sc >= 0 && sc == holder);
                if (sc < 0 || old51) sub.addItem(role * 1000 + 997, "System out 5.1 (HDMI surround)", true, sc >= 0 && sc == holder);
            }
            for (int hw = 0; hw <= 32; hw += 2) {
                bool any = false;
                for (size_t i = 0; i < bs.size(); ++i) if (bs[i].hwFirst >= 0 && bs[i].hwFirst / 2 == hw / 2) { any = true; sub.addItem(role * 1000 + bs[i].hwFirst + 1, juce::String(ioName(bs[i].hwFirst, bs[i].stereo)) + (bs[i].stereo ? "" : " (mono)"), true, int(i) == holder); }
                if (!any) sub.addItem(role * 1000 + hw + 1, hwName(hw, true));
            }
            m.addSubMenu(title, sub);
        };
        for (int k = 0; k < juce::jmin(kMaxSpeakers, n + 1); ++k) add(monitorRoleForRank(k), (k == 0 ? juce::String("Main Out (speaker A)") : "Speaker " + juce::String::charToString(juce::juce_wchar('A' + k))) + (k < n ? ": " + juce::String(juce::CharPointer_UTF8(bs[size_t(sp[size_t(k)])].name.c_str())) : juce::String(": none")), k < n ? sp[size_t(k)] : -1, true);
        m.addSeparator(); static const char* names[5] = {"Phones 1", "Phones 2", "Phones 3", "Phones 4", "Cue/PFL to"};
        for (int role = 3; role <= 7; ++role) { int holder = -1; for (size_t i = 0; i < bs.size(); ++i) if (bs[i].controlRoom && bs[i].crRole == role) holder = int(i); add(role, names[role - 3], holder, false); }
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&assignB), [this, safe = juce::Component::SafePointer<MockMixerView>(this)](int r) {
            if (!safe || r <= 0) return;
            const int role = r / 1000, hw = r % 1000 - 1; if (onBeforeEdit) onBeforeEdit();
            int bi = -1;
            if (hw >= 0) {
                auto& b = mx.state().buses;
                if (hw == 996) { for (size_t i = 0; i < b.size(); ++i) if (b[i].name == kSurroundNames[0]) bi = int(i); if (bi < 0 && addSurroundOutput) bi = addSurroundOutput(); }   // three software buses (FL/FR, FC/LFE, SL/SR)
                else if (hw == 998) { bi = screenBus(mx.state()); if (bi < 0 && addOutputPair) bi = addOutputPair(-1); }
                else { for (size_t i = 0; i < b.size(); ++i) if (b[i].hwFirst == hw) bi = int(i); if (bi < 0 && hwPairFree(mx.state(), hw) && addOutputPair) bi = addOutputPair(hw); }
                if (bi < 0) { refreshAll(); return; }
            }
            if (isMonitorRole(role)) {
                const int rank = role == 1 ? 0 : role == 2 ? 1 : role - 6; const auto v = monitorBuses(mx.state());
                if (hw >= 0) makeSpeaker(bi, rank); else if (rank < int(v.size())) makeSpeaker(v[size_t(rank)], -1);
                return;
            }
            if (bi >= 0 && speakerRank(mx.state(), bi) >= 0) { const int old = crMainIndex(mx.state()); if (!setSpeaker(mx.state(), rt, bi, -1)) return; if (subCtx.bus == old) subCtx.bus = crMainIndex(mx.state()); }   // the last speaker stays one
            for (auto& x : mx.state().buses) if (x.controlRoom && x.crRole == role) { x.controlRoom = false; x.crRole = 0; x.solo = false; }
            if (bi >= 0) { auto& x = mx.state().buses[size_t(bi)]; x.controlRoom = true; x.crRole = role; x.solo = false; }
            speakersChanged(-1);
        });
    }
    struct Side : juce::Component {
        bool showCr = true; int crOff = 0, snapHint = 262; std::function<bool()> noSnaps;
        void paint(juce::Graphics& g) override {
            auto r = getLocalBounds().toFloat().reduced(0.5f); g.setColour(mx_::side); g.fillRoundedRectangle(r, 6.0f); g.setColour(mock::tc(0xff4a4e57)); g.drawRoundedRectangle(r, 6.0f, 1.0f);
            auto bar = [&](int y, const char* t) { g.setColour(mock::tc(0xff3308af)); g.fillRoundedRectangle(6.0f, float(y), 138.0f, 18.0f, 3.0f); g.setColour(juce::Colours::white); g.setFont(mx_::f(10.0f, true)); g.drawText(t, 12, y, 120, 18, juce::Justification::centredLeft, false); };
            bar(92, "View options"); g.setColour(mock::tc(0xff774bf9)); g.fillRect(6, 110, 138, 120);
            g.setColour(juce::Colours::white); g.setFont(mx_::f(7.0f, true));
            g.drawText("ROUTING MODE", 6, 114, 138, 10, juce::Justification::centred, false); g.drawText("LEVEL METERS", 6, 146, 138, 10, juce::Justification::centred, false); g.drawText("SHOW", 6, 178, 138, 10, juce::Justification::centred, false);
            bar(238, "Snapshots");
            if (crOff > 60 && noSnaps && noSnaps()) { g.setColour(mx_::mute); g.setFont(mx_::f(9.0f)); g.drawFittedText("None yet. Store keeps the whole mix here; click it later to bring it back.", 12, snapHint, 126, 40, juce::Justification::topLeft, 3, 1.0f); }
            if (showCr) bar(334 + crOff, "Control room");
        }
    };
    struct SnapModel : juce::ListBoxModel {
        MockMixerView* owner = nullptr;
        int getNumRows() override { return owner ? int(owner->snapNames.size()) : 0; }
        static constexpr int kDisk = 20;   // width of the disk button
        juce::String getTooltipForRow(int) override { return "Click to load this snapshot. The disk overwrites it with the current mix: click it twice. Right-click: rename or delete"; }
        void paintListBoxItem(int r, juce::Graphics& g, int w, int h, bool) override {
            if (!owner || r >= int(owner->snapNames.size())) return;
            const auto& n = owner->snapNames[size_t(r)]; const bool ask = owner->snapAsk == n, saved = owner->snapSaved == n;
            g.setColour(owner->snapOn == n ? mock::tc(0xff774bf9) : mock::tc(0xff3a3e45)); g.fillRect(2, 3, 8, 8);
            g.setColour(ask ? mock::tc(0xffff9000) : saved ? mock::tc(0xff01fcdc) : mx_::ink); g.setFont(mx_::f(9.0f)); g.drawText(ask ? juce::String("Overwrite?") : saved ? juce::String("Saved") : juce::String(juce::CharPointer_UTF8(n.c_str())), 16, 0, w - 18 - kDisk, h, juce::Justification::centredLeft, true);
            g.setColour(ask ? mock::tc(0xffff9000) : saved ? mock::tc(0xff01fcdc) : mx_::mute); g.setFont(mx_::f(11.0f)); g.drawText(juce::String(juce::CharPointer_UTF8("\xF0\x9F\x92\xBE")), w - kDisk, 0, kDisk, h, juce::Justification::centred, false);
        }
        void listBoxItemClicked(int r, const juce::MouseEvent& e) override { if (owner && e.mods.isPopupMenu()) { owner->snapMenu(r); return; } if (owner && r < int(owner->snapNames.size())) { if (e.x >= owner->snaps.getVisibleRowWidth() - kDisk) { owner->snapDisk(owner->snapNames[size_t(r)]); return; } owner->snapAsk.clear(); owner->snapOn = owner->snapNames[size_t(r)]; owner->snaps.repaint(); if (const auto n = owner->snapNames[size_t(r)]; owner->onRecallSnap) owner->onRecallSnap(n); else { owner->mx.recall(owner->snapNames[size_t(r)]); owner->refreshAll(); } } }
    };
    wm::mixer::Mixer& mx; wm::mixer::RoutingMatrix& rt; wm::engine::AudioEngine& eng;
    MockRow rIn, rPb, rOut, rCr; MockSettings settings; MockFxPanel fxPanel;
    std::vector<std::unique_ptr<MockStrip>> strips, stripsOwned;
    wm::mixer::MasterMemory master;   // what the master mute / solo buttons switched off
    std::vector<int> tempGroup;       // temporary fader group (Shift-click), runtime only
    void markGanged() {
        auto& st = mx.state();
        tempGroup.erase(std::remove_if(tempGroup.begin(), tempGroup.end(), [&](int c) { return c < 0 || c >= int(st.channels.size()); }), tempGroup.end());
        for (auto& s : strips) {
            bool g = false;
            if (!s->isBus) { g = std::find(tempGroup.begin(), tempGroup.end(), s->idx) != tempGroup.end(); for (int sl = 0; sl < 4 && !g; ++sl) if (st.groups.on[0][sl]) for (int c : st.groups.members[0][sl]) g = g || c == s->idx; }
            s->setGanged(g);
        }
    }
    // Lock UI (TotalMix 19.6): covers the strips so nothing in the mix moves by accident; the control room, snapshots and scrolling still work.
    struct LockPane : juce::Component, juce::SettableTooltipClient {
        std::function<void(float)> onWheel; LockPane() { setTooltip("The mixer is locked (gear menu, Lock the mixer)"); }
        void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { if (onWheel) onWheel(w.deltaY); }
        void paint(juce::Graphics& g) override { auto r = juce::Rectangle<int>(getWidth() - 74, 4, 68, 16); g.setColour(mock::tc(0xffff9000)); g.fillRoundedRectangle(r.toFloat(), 4.0f); g.setColour(juce::Colours::black); g.setFont(mx_::f(9.0f, true)); g.drawText("LOCKED", r, juce::Justification::centred, false); }
    } lockPane;
    std::vector<std::string> appNames; wm::mixer::ChannelSends sendClip; bool subView = false;
    Side sidebar; LoudPanel loudPanel; juce::Label devLabel; MockButton tmSnapB[8], refB, meterFx, spkB, monBtn[wm::mixer::kMaxSpeakers], crLink, crNoise, crRecall, crTalk, crExt, crMuteFx, crFed, assignB, modeSub, modeFree, meterPost, meterRms, show2Row, groupsB, presetsB, remoteB; bool routeFree = false, meterIsRms = false, twoRow = false; MockButton undoB, redoB, muteAll, soloAll, showFxB, showTrimB, showNamesB, storeB, reverbB, crDim, crMono; MockKnob dimKnob; juce::Component body; juce::ListBox snaps; SnapModel snapModel; std::vector<std::string> snapNames;
    bool fxOpen_ = false, panelOpen_ = false, showFx = true, showTrim = true, showNames = true; int areaW = 816, settingsX = 0;
};
}  // namespace wmui
