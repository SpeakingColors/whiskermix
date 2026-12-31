// Routing page, ported natively from the approved mockup: "Audio device aggregation" panel and the routing matrix
// (inputs -> outputs) with Matrix / Cables views. Geometry measured in the mockup (page area 974 wide).
#pragma once
#include "MixerView.h"
#include "MockKit.h"
#include "../mixer/RoutingMatrix.h"
#include "../mixer/Submix.h"

namespace wmui {

class MockRoutingView : public juce::Component {
#ifdef WM_JUCE_AUDIO
    static constexpr bool kPipeWire = false;
#else
    static constexpr bool kPipeWire = true;
#endif
public:
    struct Dev { std::string name, detail, status; bool enabled = true; };
    std::function<std::vector<Dev>()> devices;    // real audio devices when the build can list them
    std::function<void()> onBeforeEdit, onEdited;  // undo step; hand the change to the engine
    std::function<void()> onPrefs;                // clock / drift changed: save the preferences

    MockRoutingView(wm::mixer::Mixer& m, wm::mixer::RoutingMatrix& r) : mx(m), rt(r) {
        auto seg = [this](MockButton& b, const juce::String& t, const char* tip, std::function<void()> f) { b.setButtonText(t); b.setTooltip(tip); b.fill = mock::dark; b.edge = mock::line; b.textCol = mock::ink; b.fontSize = 11.0f; b.bold = true; b.radius = 4.0f; b.onClick = std::move(f); addAndMakeVisible(b); };
        const char* why = "PipeWire picks the clock and does the resampling by itself; the Digiface clock is set in Settings, Devices";
        seg(ckDig, "Digiface", why, [] {}); seg(ckGpu, "GPU", why, [] {}); seg(ckAuto, "Auto", why, [] {}); seg(drAd, "Adaptive resample", why, [] {}); seg(drOff, "Off", why, [] {});
        for (auto* x : {&ckDig, &ckGpu, &ckAuto, &drAd, &drOff}) { x->setEnabled(false); x->setAlpha(0.55f); }
        seg(vMatrix, "Matrix", "Routing matrix view", [this] { cables = false; sync(); });
        seg(vCables, "Cables", "Cables view: lines from inputs to outputs", [this] { cables = true; sync(); });
        seg(vMono, "Mono", "Mono mode: every square splits into four, left and right of the channel (rows) to left and right of the output (columns). Click a quarter to switch that one connection; drag still sets the level of the whole route", [this] { mono = !mono; sync(); });
        sync(); refreshDevices();
        setWantsKeyboardFocus(false);
    }
    void refreshDevices() { devs = devices ? devices() : std::vector<Dev>{}; if (devs.empty()) devs.push_back({"Digiface USB", "ADAT, USB", "clock master", true}); resized(); repaint(); }
    void visibilityChanged() override { if (isVisible()) refreshDevices(); }

    void paint(juce::Graphics& g) override {
        auto lab = [&](const juce::String& t, juce::Rectangle<int> r, juce::Justification j = juce::Justification::centredLeft) { juce::Font f(mock::fs(10.0f)); f.setExtraKerningFactor(0.14f); g.setFont(f); g.setColour(mock::mute); g.drawText(t.toUpperCase(), r, j, false); };
        auto panel = [&](juce::Rectangle<int> r) { g.setColour(mock::tc(0xff34373e)); g.fillRoundedRectangle(r.toFloat(), 8.0f); g.setColour(mock::line); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 8.0f, 1.0f); };
        panel(p1()); panel(p2());
        lab("Audio device aggregation", {11, 10, 300, 14});
        int nin = 0, nout = 0; for (auto& c : mx.state().channels) nin += c.stereoLinked ? 2 : 1; for (auto& b : mx.state().buses) nout += b.stereo ? 2 : 1;
        {   // "Name: Studio Aggregate · 42 in · 44 out", right aligned
            auto f = mx_::f(11.0f); g.setFont(f);
            const juce::String a = "Name: ", b = "Studio Aggregate", c = juce::String(juce::CharPointer_UTF8(" \xC2\xB7 ")) + juce::String(nin) + juce::String(juce::CharPointer_UTF8(" in \xC2\xB7 ")) + juce::String(nout) + " out";
            int wa = int(textWidth(f, a)) + 1, wb = int(textWidth(f, b)) + 1, wc = int(textWidth(f, c)) + 2, x = getWidth() - 11 - wa - wb - wc;
            g.setColour(mock::ink); g.drawText(a, x, 8, wa, 16, juce::Justification::centredLeft, false); g.setColour(mock::aqua); g.drawText(b, x + wa, 8, wb, 16, juce::Justification::centredLeft, false);
            g.setColour(mock::ink); g.drawText(c, x + wa + wb, 8, wc, 16, juce::Justification::centredLeft, false);
        }
        for (size_t i = 0; i < devs.size(); ++i) {
            auto row = juce::Rectangle<int>(11, 36 + int(i) * 40, getWidth() - 22, 30);
            if (int(i) >= shown()) break;
            g.setColour(mock::tc(0xff3a3d45)); g.fillRoundedRectangle(row.toFloat(), 4.0f);
            auto box = juce::Rectangle<float>(float(row.getX() + 8), float(row.getY() + 5), 20.0f, 20.0f);
            static const juce::uint32 cs[4] = {0xff02ebba, 0xffc9a8ff, 0xffff9000, 0xff02ebba};
            if (devs[i].enabled) { g.setColour(juce::Colour(cs[i % 4])); g.fillRoundedRectangle(box, 3.0f); } else { g.setColour(mock::mute); g.drawRoundedRectangle(box, 3.0f, 1.5f); }
            g.setColour(devs[i].enabled ? mock::ink : mock::mute); g.setFont(mx_::f(14.0f)); g.drawText(juce::CharPointer_UTF8(devs[i].name.c_str()), row.getX() + 40, row.getY(), 500, 30, juce::Justification::centredLeft, true);
            g.setColour(mock::mute); g.setFont(mx_::f(11.0f)); g.drawText(juce::CharPointer_UTF8(devs[i].detail.c_str()), 560 + (getWidth() - 974) / 2, row.getY(), 280, 30, juce::Justification::centredLeft, true);
            std::string stat = i == 0 ? (devs[i].enabled ? (devs[i].status.empty() ? std::string("clock master") : devs[i].status) : std::string("off")) : (devs[i].status.empty() ? std::string(kPipeWire ? "resampled" : "not open") : devs[i].status);
            g.setColour(devs[i].enabled && stat != "off" ? mock::aqua : mock::mute); g.drawText(juce::CharPointer_UTF8(stat.c_str()), getWidth() - 130, row.getY(), 106, 30, juce::Justification::centredLeft, true);
        }
        lab("Clock", {11, 48 + 40 * shown(), 50, 28}); lab("Drift fix", {196 + 14, 48 + 40 * shown(), 70, 28});
        g.setColour(mock::mute); g.setFont(mx_::f(10.0f)); g.drawText(kPipeWire ? "PipeWire joins every device into one graph: programs reach all of them through WhiskerMix, and it resamples the ones that are not the clock by itself." : "This build opens one device at a time (Settings, Devices). Joining devices needs PipeWire, so it works on Linux.", 11, 76 + 40 * shown(), 800, 14, juce::Justification::centredLeft, false);
        // matrix panel
        auto q = p2(); lab(juce::String(juce::CharPointer_UTF8("Routing matrix \xC2\xB7 inputs \xE2\x86\x92 outputs")), {q.getX() + 11, q.getY() + 12, 400, 14});
        auto& st = mx.state(); int nb = int(st.buses.size()), nc = int(st.channels.size());
        if (cables) { paintCables(g, q); return; }
        const int x0 = q.getX() + 135, pitch = juce::jmin(104, (q.getWidth() - 135 - 20) / juce::jmax(1, nb));
        const int cell = pitch - 4;
        for (int b = 0; b < nb; ++b) {
            g.setColour(mock::mute); g.setFont(mx_::f(10.0f));
            g.drawText(juce::CharPointer_UTF8(st.buses[size_t(b)].name.c_str()), x0 + b * pitch, q.getY() + 54, cell, 14, juce::Justification::centred, true);
        }
        auto vp = matrixView(); g.saveState(); g.reduceClipRegion(vp);
        for (int c = 0; c < nc; ++c) {
            int y = vp.getY() + c * 27 - scrollY; if (y + 24 < vp.getY() || y > vp.getBottom()) continue;
            auto& ch = st.channels[size_t(c)];
            g.setColour(mock::ink); g.setFont(mx_::f(11.0f));
            g.drawText((ch.emoji.empty() ? juce::String() : juce::String(juce::CharPointer_UTF8(ch.emoji.c_str())) + " ") + juce::String(juce::CharPointer_UTF8(ch.name.c_str())), q.getX() + 11, y, 118, 24, juce::Justification::centredLeft, true);
            for (int b = 0; b < nb; ++b) {
                auto r = juce::Rectangle<int>(x0 + b * pitch, y, cell, 24); const int q = src(b); const bool on = rt.routed(c, q), mu = on && rt.muted(c, q), iv = on && rt.inverted(c, q);
                juce::Colour cc = st.buses[size_t(b)].controlRoom ? mock::tc(0xffff9000) : (b == nb - 1 ? mock::tc(0xffffd100) : mock::tc(0xff01fcdc));
                g.setColour(on ? (mu ? mock::tc(0xff6e2440) : q != b ? cc.withAlpha(0.45f) : cc) : mock::tc(0xff1f2125)); g.fillRoundedRectangle(r.toFloat(), 3.0f);
                if (mono) { paintCross(g, r, c, q, on && !mu, cc); if (!on) continue; g.setColour(mock::ink); g.setFont(mx_::f(9.0f)); g.drawText(juce::String(rt.get(c, q), 1), r.withTrimmedLeft(r.getWidth() / 2 + 2), juce::Justification::centred, true); continue; }
                if (hoverC == c && hoverB == b && !on) { g.setColour(mock::line); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 3.0f, 1.0f); }
                if (on) { const float v = rt.get(c, q); g.setColour(mu ? mock::ink : mock::tc(0xff1e1f23)); g.setFont(mx_::f(10.0f)); g.drawText((iv ? juce::String(juce::CharPointer_UTF8("\xC3\x98 ")) : juce::String()) + (mu ? juce::String("M ") : juce::String()) + juce::String(v, v == std::floor(v) ? 0 : 1) + (mu || iv || cell < 44 ? "" : " dB"), r, juce::Justification::centred, false); }
            }
        }
        g.restoreState();
        if (maxScroll() > 0) { auto tr = juce::Rectangle<float>(float(q.getRight() - 8), float(vp.getY()), 4.0f, float(vp.getHeight())); g.setColour(mock::tc(0xff1f2125)); g.fillRoundedRectangle(tr, 2.0f);
            float f = float(vp.getHeight()) / float(nc * 27), th = juce::jmax(20.0f, tr.getHeight() * f); g.setColour(mock::tc(0xff6a6f7a)); g.fillRoundedRectangle(tr.getX(), tr.getY() + (tr.getHeight() - th) * float(scrollY) / float(maxScroll()), 4.0f, th, 2.0f); }
        g.setColour(mock::mute); g.setFont(mx_::f(10.0f)); g.drawText(mono ? "Mono mode. In each square: top row = left of the channel, bottom row = right; left column = left of the output, right column = right. Tap a quarter to connect it." : "Tap to route, drag up/down for level, right-click for mute and phase. Right-click a name for its whole row or column. Pale = this monitor plays the Main mix.", q.getX() + 11, q.getBottom() - 18, 700, 14, juce::Justification::centredLeft, false);
    }
    void resized() override {
        int ys = 44 + 40 * shown(); ckDig.setBounds(58, ys, 60, 28); ckGpu.setBounds(118, ys, 41, 28); ckAuto.setBounds(159, ys, 42, 28);
        drAd.setBounds(275, ys, 118, 28); drOff.setBounds(393, ys, 32, 28);
        auto q = p2(); vMatrix.setBounds(q.getRight() - 117, q.getY() + 10, 53, 30); vCables.setBounds(q.getRight() - 64, q.getY() + 10, 53, 30); vMono.setBounds(q.getRight() - 178, q.getY() + 10, 53, 30);
        hoverC = hoverB = -1;
    }
    void mouseMove(const juce::MouseEvent& e) override { int c, b; if (cellAt(e.position, c, b) && !cables) { if (c != hoverC || b != hoverB) { hoverC = c; hoverB = b; repaint(); } } else if (hoverC >= 0) { hoverC = hoverB = -1; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { hoverC = hoverB = -1; repaint(); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (cables) return;
        int c, b; ci = -1;
        if (e.mods.isPopupMenu() && labelMenu(e.position)) return;
        if (!cellAt(e.position, c, b)) return;
        if (e.mods.isPopupMenu()) { cellMenu(c, b); return; }
        before(); own(b);
        ci = c; bi = b; startDb = rt.routed(c, b) ? rt.get(c, b) : 0.0f; moved = false;
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (ci < 0 || !rt.routed(ci, bi)) return;
        if (std::abs(e.getDistanceFromDragStartY()) > 3) moved = true;
        if (moved) { rt.set(ci, bi, juce::jlimit(-60.0f, 6.0f, std::round((startDb - float(e.getDistanceFromDragStartY()) * 0.25f) * 2.0f) / 2.0f)); repaint(); }
    }
    void mouseUp(const juce::MouseEvent& e) override { if (ci >= 0 && !moved) { if (!mono || !toggleCross(e.position)) rt.toggle(ci, bi); repaint(); } if (ci >= 0 && onEdited) onEdited(); ci = -1; }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { scrollY = juce::jlimit(0, maxScroll(), scrollY - int(w.deltaY * 160.0f)); repaint(); }
    void refresh() { sync(); repaint(); }

private:
    // ---- mono mode: the four connections of one square, drawn in its left half
    using Cross = wm::mixer::RoutingMatrix::Cross;
    juce::Rectangle<int> quarter(juce::Rectangle<int> r, int row, int col) const { const int w = juce::jmax(6, (r.getWidth() / 2 - 2) / 2), h = r.getHeight() / 2 - 1; return {r.getX() + 1 + col * (w + 1), r.getY() + 1 + row * (h + 1), w, h - 1}; }
    static Cross crossOf(int row, int col) { return row == 0 ? (col == 0 ? Cross::LL : Cross::LR) : (col == 0 ? Cross::RL : Cross::RR); }
    void paintCross(juce::Graphics& g, juce::Rectangle<int> r, int c, int q, bool on, juce::Colour cc) const {
        g.setColour(mock::tc(0xff1f2125)); g.fillRoundedRectangle(r.toFloat(), 3.0f);
        const bool st = mx.state().channels[size_t(c)].stereoLinked;
        for (int row = 0; row < (st ? 2 : 1); ++row) for (int col = 0; col < 2; ++col) {
            const Cross k = st ? crossOf(row, col) : (col == 0 ? Cross::LL : Cross::RR); const auto z = st ? quarter(r, row, col) : quarter(r, 0, col).withHeight(r.getHeight() - 3);
            g.setColour(on && rt.cross(c, q, k) ? cc : mock::tc(0xff3a3d45)); g.fillRoundedRectangle(z.toFloat(), 1.5f);
        }
    }
    bool toggleCross(juce::Point<float> p) {
        int c, b; if (!cellAt(p, c, b) || c != ci || b != bi) return false;
        const bool st = mx.state().channels[size_t(c)].stereoLinked;
        for (int row = 0; row < 2; ++row) for (int col = 0; col < 2; ++col) {
            auto z = quarter(cellRect(c, b), row, col).expanded(1); if (!z.toFloat().contains(p)) continue;
            const Cross k = st ? crossOf(row, col) : (col == 0 ? Cross::LL : Cross::RR);
            if (!rt.routed(c, b)) { rt.set(c, b, 0.0f); for (auto x : {Cross::LL, Cross::RR, Cross::LR, Cross::RL}) rt.setCross(c, b, x, x == k); return true; }   // a first connection: only this one
            rt.setCross(c, b, k, !rt.cross(c, b, k));
            bool any = false; for (auto x : {Cross::LL, Cross::RR, Cross::LR, Cross::RL}) any = any || (rt.cross(c, b, x) && (st || x <= Cross::RR));
            if (!any) { rt.set(c, b, wm::mixer::kNoRoute); rt.setFlags(c, b, 0); }   // the last connection is gone: no route
            return true;
        }
        return false;
    }
    juce::Rectangle<int> cellRect(int c, int b) const { auto q = p2(); const int nb = int(mx.state().buses.size()), pitch = juce::jmin(104, (q.getWidth() - 135 - 20) / juce::jmax(1, nb)); return {q.getX() + 135 + b * pitch, matrixView().getY() + c * 27 - scrollY, pitch - 4, 24}; }
    int src(int b) const { return wm::mixer::mixSource(mx.state(), b); }
    void before() { if (onBeforeEdit) onBeforeEdit(); }
    // Editing the column of a monitor that plays the Main mix gives it a mix of its own, starting as a copy.
    void own(int b) { const int q = src(b); if (q != b) { wm::mixer::copySubmix(rt, q, b); mx.state().buses[size_t(b)].ownMix = true; } }
    void edited() { repaint(); if (onEdited) onEdited(); }
    void cellMenu(int c, int b) {
        const int q = src(b); juce::PopupMenu m; const bool on = rt.routed(c, q);
        m.addSectionHeader(juce::String(mx.state().channels[size_t(c)].name) + " to " + juce::String(mx.state().buses[size_t(b)].name));
        m.addItem(1, "Routed", true, on); m.addItem(2, "Mute this route", on, rt.muted(c, q)); m.addItem(3, "Invert phase of this route", on, rt.inverted(c, q)); m.addSeparator();
        for (int d : {0, -3, -6, -10, -20}) m.addItem(100 - d, juce::String(d) + " dB", true, on && std::fabs(rt.get(c, q) - float(d)) < 0.05f);
        m.showMenuAsync(juce::PopupMenu::Options(), [this, c, b, safe = juce::Component::SafePointer<MockRoutingView>(this)](int r) {
            if (!safe || r <= 0 || c >= rt.inputs() || b >= rt.outputs()) return;
            before(); own(b);
            if (r == 1) rt.toggle(c, b); else if (r == 2) rt.setMuted(c, b, !rt.muted(c, b)); else if (r == 3) rt.setInverted(c, b, !rt.inverted(c, b)); else rt.set(c, b, float(100 - r));
            edited(); });
    }
    // Right-click on an input name (its row) or an output name (its column).
    bool labelMenu(juce::Point<float> p) {
        auto q = p2(); auto vp = matrixView(); const int nb = int(mx.state().buses.size()), nc = int(mx.state().channels.size()), x0 = q.getX() + 135, pitch = juce::jmin(104, (q.getWidth() - 135 - 20) / juce::jmax(1, nb));
        const juce::Rectangle<int> heads(x0, q.getY() + 48, pitch * nb, 22);
        if (heads.toFloat().contains(p)) {
            const int b = int(p.x - float(x0)) / pitch; if (b < 0 || b >= nb) return true;
            juce::PopupMenu m, cp; m.addSectionHeader(juce::String(mx.state().buses[size_t(b)].name)); m.addItem(1, "Route every playback here at 0 dB"); m.addItem(2, "Clear this column");
            for (int k = 0; k < nb; ++k) if (k != b) cp.addItem(100 + k, juce::String(mx.state().buses[size_t(k)].name)); m.addSubMenu("Copy this column to", cp);
            m.showMenuAsync(juce::PopupMenu::Options(), [this, b, safe = juce::Component::SafePointer<MockRoutingView>(this)](int r) {
                if (!safe || r <= 0 || b >= rt.outputs()) return;
                before(); if (r >= 100) { const int to = r - 100; if (to < rt.outputs()) { const int from = src(b); if (src(to) != to) mx.state().buses[size_t(to)].ownMix = true; wm::mixer::copySubmix(rt, from, to); } }
                else { own(b); if (r == 2) wm::mixer::clearSubmix(rt, b); else for (int c = 0; c < rt.inputs(); ++c) if (mx.state().channels[size_t(c)].playback) rt.set(c, b, 0.0f); }
                edited(); });
            return true;
        }
        if (vp.toFloat().contains(p) && p.x < float(x0)) {
            const int c = int((p.y - float(vp.getY()) + float(scrollY)) / 27.0f); if (c < 0 || c >= nc) return true;
            juce::PopupMenu m; m.addSectionHeader(juce::String(mx.state().channels[size_t(c)].name)); m.addItem(1, "Copy sends"); m.addItem(2, "Paste sends", !clip.empty()); m.addItem(3, "Clear sends");
            m.showMenuAsync(juce::PopupMenu::Options(), [this, c, safe = juce::Component::SafePointer<MockRoutingView>(this)](int r) {
                if (!safe || r <= 0) return;
                if (r == 1) { clip = wm::mixer::copySends(rt, c); return; }
                before(); if (r == 2) wm::mixer::pasteSends(rt, c, clip); else wm::mixer::clearSends(rt, c); edited(); });
            return true;
        }
        return false;
    }
    wm::mixer::ChannelSends clip;
    juce::Rectangle<int> p1() const { return {0, 0, getWidth(), 97 + 40 * shown()}; }
    int shown() const { return juce::jlimit(2, 6, int(devs.size())); }   // rows in the device card: the matrix gets the rest of the page
    juce::Rectangle<int> p2() const { const int y = p1().getBottom() + 16; return {0, y, getWidth(), getHeight() - y}; }
    juce::Rectangle<int> matrixView() const { auto q = p2(); return {q.getX() + 11, q.getY() + 71, q.getWidth() - 22, q.getHeight() - 71 - 24}; }
    int maxScroll() const { return juce::jmax(0, int(mx.state().channels.size()) * 27 - matrixView().getHeight()); }
    bool cellAt(juce::Point<float> p, int& c, int& b) const {
        auto q = p2(); auto vp = matrixView(); int nb = int(mx.state().buses.size());
        const int x0 = q.getX() + 135, pitch = juce::jmin(104, (q.getWidth() - 135 - 20) / juce::jmax(1, nb));
        if (!vp.toFloat().contains(p) || p.x < x0) return false;
        c = int((p.y - float(vp.getY()) + float(scrollY)) / 27.0f); b = int((p.x - float(x0)) / float(pitch));
        return c >= 0 && c < int(mx.state().channels.size()) && b >= 0 && b < nb && std::fmod(p.y - float(vp.getY()) + float(scrollY), 27.0f) < 24.0f && std::fmod(p.x - float(x0), float(pitch)) < float(pitch - 4);
    }
    void paintCables(juce::Graphics& g, juce::Rectangle<int> q) {
        auto& st = mx.state(); int nb = int(st.buses.size()), nc = int(st.channels.size());
        auto vp = matrixView(); float rh = juce::jmin(16.0f, float(vp.getHeight()) / float(juce::jmax(1, juce::jmax(nc, nb)))); const float xl = float(q.getX() + 150), xr = float(q.getRight() - 150);
        g.setFont(mx_::f(9.0f));
        for (int c = 0; c < nc; ++c) { float y = float(vp.getY()) + rh * (float(c) + 0.5f); g.setColour(mock::ink); g.drawText(juce::CharPointer_UTF8(st.channels[size_t(c)].name.c_str()), q.getX() + 11, int(y - 7), 135, 14, juce::Justification::centredRight, true); }
        for (int b = 0; b < nb; ++b) { float y = float(vp.getY()) + rh * (float(b) + 0.5f); g.setColour(mock::ink); g.drawText(juce::CharPointer_UTF8(st.buses[size_t(b)].name.c_str()), int(xr) + 8, int(y - 7), 135, 14, juce::Justification::centredLeft, true); }
        for (int c = 0; c < nc; ++c) for (int b = 0; b < nb; ++b) if (rt.routed(c, src(b)) && !rt.muted(c, src(b))) {
            float y1 = float(vp.getY()) + rh * (float(c) + 0.5f), y2 = float(vp.getY()) + rh * (float(b) + 0.5f); juce::Path p; p.startNewSubPath(xl, y1); p.cubicTo(xl + 120, y1, xr - 120, y2, xr, y2);
            g.setColour(st.buses[size_t(b)].controlRoom ? mock::tc(0xffff9000) : mock::tc(0xff01fcdc)); g.strokePath(p, juce::PathStrokeType(1.5f));
        }
    }
    void prefs() { sync(); if (onPrefs) onPrefs(); }
    void sync() {
        MockButton* ck[3] = {&ckDig, &ckGpu, &ckAuto};
        for (int i = 0; i < 3; ++i) ck[i]->setToggleState(i == 2 && kPipeWire, juce::dontSendNotification);
        drAd.setToggleState(kPipeWire, juce::dontSendNotification); drOff.setToggleState(!kPipeWire, juce::dontSendNotification);
        vMatrix.setToggleState(!cables, juce::dontSendNotification); vCables.setToggleState(cables, juce::dontSendNotification); vMono.setToggleState(mono, juce::dontSendNotification); vMono.setVisible(!cables); repaint();
    }
    wm::mixer::Mixer& mx; wm::mixer::RoutingMatrix& rt; std::vector<Dev> devs; bool cables = false, mono = false, moved = false; int scrollY = 0, ci = -1, bi = 0, hoverC = -1, hoverB = -1; float startDb = 0;
    MockButton ckDig, ckGpu, ckAuto, drAd, drOff, vMatrix, vCables, vMono;
};
}  // namespace wmui
