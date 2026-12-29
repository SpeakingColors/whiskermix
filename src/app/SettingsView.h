// Settings page, as in the approved mockup: channel layout table, then option cards (Mixer, Level meters, Mixer views,
// Operation, Snapshots and workspaces, Devices, Remote control). Names, icons and colours show everywhere.
// Options the app honours are wired (peak hold, OVR samples, RMS +3 dB, gain reduction, double-click reset, autosave, tooltips, dim amount);
// the rest are stored in settings.json under "x_<name>" so they can be backed later.
#pragma once
#include "StayOnTop.h"
#include "../mixer/MixerModel.h"
#include "../mixer/RoutingMatrix.h"
#include "../mixer/Settings.h"
#include "../mixer/Layout.h"
#include "MixerView.h"
#include "MockKit.h"
#include "Tray.h"

namespace wmui {

class LayoutTable : public juce::Component {
public:
    std::function<void()> onChanged;
    int mode = 0;   // 0 inputs, 1 playbacks, 2 outputs
    LayoutTable(wm::mixer::Mixer& m, wm::mixer::RoutingMatrix& r) : mx(m), rt(r) {}
    std::vector<int> indices() const {
        std::vector<int> v;
        if (mode == 2) { for (size_t i = 0; i < mx.state().buses.size(); ++i) v.push_back(int(i)); }
        else for (size_t i = 0; i < mx.state().channels.size(); ++i) if (mx.state().channels[i].playback == (mode == 1)) v.push_back(int(i));
        return v;
    }
    void rebuild() {
        rows.clear(); removeAllChildren(); idx = indices();
        for (int c : idx) {
            auto row = std::make_unique<Row>();
            row->name.setTooltip("Name"); row->name.setFont(mock::font(mock::fs(14.0f))); row->name.setJustification(juce::Justification::centredLeft); row->name.setIndents(5, 0);
            row->name.onTextChange = [this, c, r = row.get()] { if (mode == 2) mx.state().buses[size_t(c)].name = r->name.getText().toStdString(); else mx.rename(c, r->name.getText().toStdString()); if (onChanged) onChanged(); };
            for (auto& e : emojiList()) row->emoji.addItem(e.empty() ? juce::String("(none)") : juce::String(juce::CharPointer_UTF8(e.c_str())), row->emoji.getNumItems() + 1);
            row->emoji.onChange = [this, c, r = row.get()] { (mode == 2 ? mx.state().buses[size_t(c)].emoji : mx.state().channels[size_t(c)].emoji) = emojiList()[size_t(r->emoji.getSelectedId() - 1)]; if (onChanged) onChanged(); };
            for (int k = 0; k < 9; ++k) row->colour.addItem(stripColourName(k), k + 1);
            row->colour.onChange = [this, c, r = row.get()] { (mode == 2 ? mx.state().buses[size_t(c)].colour : mx.state().channels[size_t(c)].colour) = r->colour.getSelectedId() - 1; if (onChanged) onChanged(); repaint(); };
            row->stereo.setTooltip("Stereo pair (two hardware channels, one strip)");
            row->stereo.onClick = [this, c, r = row.get()] { (mode == 2 ? mx.state().buses[size_t(c)].stereo : mx.state().channels[size_t(c)].stereoLinked) = r->stereo.getToggleState(); if (onChanged) onChanged(); };
            row->hide.setTooltip("Hide this channel strip in the mixer");
            row->hide.onClick = [this, c, r = row.get()] { (mode == 2 ? mx.state().buses[size_t(c)].hidden : mx.state().channels[size_t(c)].hidden) = r->hide.getToggleState(); if (onChanged) onChanged(); };
            addAndMakeVisible(row->name);
            row->hide.setEnabled(mode != 2 || c != wm::mixer::crMainIndex(mx.state()));
            for (auto* x : std::initializer_list<juce::Component*>{&row->emoji, &row->colour, &row->stereo, &row->hide}) addAndMakeVisible(x);
            rows.push_back(std::move(row));
        }
        refresh(); setSize(getWidth(), neededHeight()); resized();
    }
    void refresh() {
        for (size_t i = 0; i < rows.size() && i < idx.size(); ++i) {
            auto& r = *rows[i]; const int c = idx[i];
            if (mode == 2) { auto& b = mx.state().buses[size_t(c)]; r.name.setText(b.name, false); r.emoji.setSelectedId(emojiIndex(b.emoji) + 1, juce::dontSendNotification); r.colour.setSelectedId(b.colour + 1, juce::dontSendNotification); r.stereo.setToggleState(b.stereo, juce::dontSendNotification); r.hide.setToggleState(b.hidden, juce::dontSendNotification); continue; }
            auto& ch = mx.state().channels[size_t(c)];
            r.name.setText(ch.name, false); r.emoji.setSelectedId(emojiIndex(ch.emoji) + 1, juce::dontSendNotification);
            r.colour.setSelectedId(ch.colour + 1, juce::dontSendNotification);
            r.stereo.setToggleState(ch.stereoLinked, juce::dontSendNotification);
            r.hide.setToggleState(ch.hidden, juce::dontSendNotification);
        }
        repaint();
    }
    void hideUnused() {
        for (int c : idx) {
            if (mode == 2) { if (c != wm::mixer::crMainIndex(mx.state())) mx.state().buses[size_t(c)].hidden = !outputUsed(c); continue; }
            bool used = false; for (int b = 0; b < rt.outputs(); ++b) used = used || rt.routed(c, b);
            mx.state().channels[size_t(c)].hidden = !used;
        }
        refresh(); if (onChanged) onChanged();
    }
    void resetNames() {
        for (int c : idx) { if (mode == 2) { auto& b = mx.state().buses[size_t(c)]; if (b.hwFirst >= 0) b.name = wm::mixer::ioName(b.hwFirst, b.stereo); b.emoji.clear(); b.colour = 0; continue; } auto& ch = mx.state().channels[size_t(c)]; ch.name = ch.hwFirst >= 0 ? wm::mixer::ioName(ch.hwFirst, ch.stereoLinked) : "In " + std::to_string(c + 1); ch.emoji.clear(); ch.colour = 0; }
        refresh(); if (onChanged) onChanged();
    }
    juce::String label(int c) const {
        if (mode == 2) { auto& b = mx.state().buses[size_t(c)]; if (b.hwFirst < 0) return "Software"; if (b.hwFirst >= 32) return "PH"; return "ADAT " + juce::String(b.hwFirst + 1) + (b.stereo ? "/" + juce::String(b.hwFirst + 2) : juce::String()); }
        auto& ch = mx.state().channels[size_t(c)];
        if (ch.hwFirst < 0) return "In " + juce::String(c + 1);
        if (ch.playback && ch.hwFirst >= 32) return "PH";
        juce::String s = juce::String(ch.playback ? "PB " : "ADAT ") + juce::String(ch.hwFirst + 1);
        return ch.stereoLinked ? s + "/" + juce::String(ch.hwFirst + 2) : s;
    }
    void paint(juce::Graphics& g) override {
        using namespace mock;
        g.setColour(mute); g.setFont(mock::font(mock::fs(12.0f)));
        auto head = [&](const char* t, int x) { g.drawText(t, x, 0, 100, headH, juce::Justification::centredLeft, false); };
        head("Channel", cX[0]); head("Name", cX[1]);
        { head("Icon", cX[2]); head("Colour", cX[3]); head("Stereo", cX[4]); head("Hide in mixer", cX[5]); head("In use", cX[6]); }
        for (size_t i = 0; i < rows.size() && i < idx.size(); ++i) {
            int y = headH + int(i) * rowH, c = idx[i];
            if (i % 2 == 0) { g.setColour(mock::tc(0xff3a3d45)); g.fillRect(0, y, getWidth(), rowH); }
            g.setColour(ink); g.setFont(mock::font(mock::fs(14.0f))); g.drawText(label(c), cX[0], y, 98, rowH, juce::Justification::centredLeft, false);
            if (mode == 2) { g.setColour(outputUsed(c) ? aqua : mock::tc(0xff6a6f7a)); g.fillEllipse(float(cX[6]) + 2, float(y + rowH / 2 - 3), 6, 6); g.setColour(stripColour(mx.state().buses[size_t(c)].colour)); g.fillEllipse(float(cX[3]) - 14, float(y + rowH / 2 - 5), 10, 10); continue; }
            bool used = false; for (int b = 0; b < rt.outputs(); ++b) used = used || (c < rt.inputs() && rt.routed(c, b));
            g.setColour(used ? aqua : mock::tc(0xff6a6f7a)); g.fillEllipse(float(cX[6]) + 2, float(y + rowH / 2 - 3), 6, 6);
            g.setColour(stripColour(mx.state().channels[size_t(c)].colour)); g.fillEllipse(float(cX[3]) - 14, float(y + rowH / 2 - 5), 10, 10);
        }
    }
    void resized() override {
        int w = getWidth(); cX[0] = 8; cX[1] = 108; const int nameW = juce::jmax(130, w * 24 / 100);
        cX[2] = cX[1] + nameW + 12; cX[3] = cX[2] + 110; cX[4] = cX[3] + 136; cX[5] = cX[4] + 90; cX[6] = cX[5] + 116;
        for (size_t i = 0; i < rows.size(); ++i) {
            int y = headH + int(i) * rowH; auto& r = *rows[i];
            r.name.setBounds(cX[1], y + 3, nameW, rowH - 6); r.emoji.setBounds(cX[2], y + 3, 76, rowH - 6); r.colour.setBounds(cX[3], y + 3, 112, rowH - 6);
            r.stereo.setBounds(cX[4] + 4, y + 2, 22, rowH - 4); r.hide.setBounds(cX[5] + 4, y + 2, 22, rowH - 4);
        }
    }
    // An output is in use when something plays into its mix, or when it is a control room output or a subwoofer.
    bool outputUsed(int b) const { const auto& st = mx.state(); if (st.buses[size_t(b)].controlRoom || st.buses[size_t(b)].followOf >= 0) return true; for (auto& o : st.buses) if (o.subBus == b) return true; for (int c = 0; c < rt.inputs(); ++c) if (b < rt.outputs() && rt.routed(c, b)) return true; return false; }
    int neededHeight() const { return headH + int(rows.size()) * rowH + 6; }
private:
    struct Row { juce::TextEditor name; juce::ComboBox emoji, colour; juce::ToggleButton stereo, hide; };
    wm::mixer::Mixer& mx; wm::mixer::RoutingMatrix& rt; std::vector<std::unique_ptr<Row>> rows; std::vector<int> idx;
    static constexpr int headH = 26, rowH = 34; int cX[7] = {8, 90, 280, 380, 496, 606, 726};
};

// One option row of an option card: label on the left, control on the right.
struct OptSpec {
    enum Kind { Toggle, Seg, Slider, Drop, Note } kind;
    juce::String label, key; float def = 0; juce::StringArray opts; float lo = 0, hi = 1, step = 1; juce::String suffix, hint, tip;
    std::function<float()> get; std::function<void(float)> set;   // set for options the app really honours; otherwise stored under x_<key>
};

// 5.1 on speaker C: switched on, or automatic and an output with six channels was seen.
inline bool surroundOn() { const auto& s = wm::mixer::settings(); const float m = s.getOpt("c51m", 0); return m < 1.5f && (m > 0.5f || s.getOpt("c51seen", 0) > 0.5f); }

class SettingsView : public juce::Component {
public:
    std::function<void()> onChanged;           // channel layout changed
    std::function<void()> onSettingsChanged;   // preferences changed
    std::function<juce::String()> audioStatus;       // what the audio device really opened (set by the app)
    bool takeClockClick() { const bool c = clockClick; clockClick = false; return c; }   // a click on Clock master, also on the choice that is lit
    std::function<juce::String()> saveStatus;        // when the mix was written to disk
    std::function<juce::String()> gapStatus;         // Linux: did the computer deliver the sound in time
    std::function<juce::String()> computerSound;     // Linux: where the computer's sound arrives
    std::function<juce::String()> screenStatus, soundReport;   // Linux: what speaker C plays on; what plays where, to paste
    std::function<std::vector<std::pair<std::string, std::string>>()> screenList;   // Linux: outputs for speaker C (node name, text)
    // The list follows what is plugged in. The choice is kept by name, so it survives a TV that is off for a while.
    void refreshScreens() {
        if (!screenList) return; auto v = screenList(); const auto want = wm::mixer::settings().getStr("pwScreen"); bool there = want.empty(); for (auto& x : v) there = there || sameScreen(x.first, want);
        if (!there) v.push_back({want, wm::mixer::settings().getStr("pwScreenText") + " (not there now)"});
        if (v == screens && screensShown) return;
        screens = v; screensShown = true;
        juce::StringArray l{"Automatic"}; for (auto& x : screens) l.add(juce::String(juce::CharPointer_UTF8(x.second.c_str())));
        for (auto& c : cards) for (auto& r : c.rows) if (r->s.key == "screenC") r->fill(l);
    }
    static bool sameScreen(const std::string& a, const std::string& b) { auto k = [](const std::string& n) { return juce::String(n).replace("hdmi-surround71", "hdmi-stereo").replace("hdmi-surround", "hdmi-stereo"); }; return k(a) == k(b); }
    std::vector<std::pair<std::string, std::string>> screens; bool screensShown = false;
    std::function<juce::String()> loopStatus, hwStatus;   // hwStatus: what the Digiface link says
    std::function<juce::String()> tmStatus, webStatus;   // the link to TotalMix; address and code of the phone remote
    std::function<juce::String()> clockStatus;   // result of the last clock change (Devices card)
    std::function<juce::StringArray()> loopList;     // outputs whose sound can be captured as computer audio (Windows)
    std::function<void(int)> onDevice;               // Linux: interface chosen, -1 = automatic, else its place in deviceList without the first line
    void devicesChanged() { for (auto& c : cards) for (auto& r : c.rows) if (r->s.key == "iface" && deviceList && deviceList() != r->s.opts) r->fill(deviceList()); }
    std::function<juce::StringArray()> deviceList;   // audio interfaces the build can open (set by the app)
    SettingsView(wm::mixer::Mixer& m, wm::mixer::RoutingMatrix& r) : mx(m), table(m, r) {
        table.onChanged = [this] { if (onChanged) onChanged(); };
        vp.setViewedComponent(&inner, false); vp.setScrollBarsShown(true, false); addAndMakeVisible(vp);
        inner.addAndMakeVisible(table); table.rebuild();
        auto mk = [this](MockButton& b, const char* t, const char* tip, std::function<void()> f, juce::Component& parent) { b.setButtonText(t); b.setTooltip(tip); b.onClick = std::move(f); b.bold = true; b.radius = 6.0f; b.fill = mock::btn; parent.addAndMakeVisible(b); };
        mk(hideB, "Hide unused", "Hide channels that are not routed to any bus", [this] { table.hideUnused(); }, inner);
        mk(resetB, "Reset names", "Back to In 1, In 2, ... and clear icons and colours", [this] { table.resetNames(); }, inner);
        mk(exportB, "Export settings...", "Save the settings to a file", [this] { exportSettings(); }, *this);
        mk(importB, "Import...", "Load settings from a file", [this] { importSettings(); }, *this);
        const char* st[3] = {"Inputs", "Playbacks", "Outputs"};
        for (int i = 0; i < 3; ++i) { auto* b = modeB.add(new MockButton(st[i])); b->bold = true; b->radius = 5.0f; b->onClick = [this, i] { setMode(i); }; inner.addAndMakeVisible(b); }
        modeB[0]->setToggleState(true, juce::dontSendNotification);
        const char* sn[5] = {"Channel layout", "Mixer", "Preferences", "Devices", "Remote"};
        for (int i = 0; i < 5; ++i) { auto* b = subB.add(new MockButton(sn[i])); b->bold = true; b->radius = 5.0f; b->fill = juce::Colours::transparentBlack; b->edge = juce::Colours::transparentBlack; b->textCol = mock::mute; b->fontSize = 13.5f; b->onClick = [this, i] { gotoSection(i); }; addAndMakeVisible(b); }
        subB[0]->setToggleState(true, juce::dontSendNotification);
        buildCards();
    }
    void rebuild() { table.rebuild(); rebuildDrops(); resized(); }
    void refresh() { table.refresh(); resized(); }
    void showSection(int i) { gotoSection(i); }
    int currentSection() const { return section; } int scrollPos() const { return vp.getViewPositionY(); } void scrollTo(int y) { vp.setViewPosition(0, y); }
    void syncSettings() { for (auto& c : cards) for (auto& r : c.rows) r->sync(); }
    void paint(juce::Graphics& g) override {
        g.fillAll(col::bg);
        g.setColour(mock::dark); g.fillRoundedRectangle(0.0f, 0.0f, float(subW), 34.0f, 6.0f); g.setColour(mock::line); g.drawRoundedRectangle(0.5f, 0.5f, float(subW) - 1.0f, 33.0f, 6.0f, 1.0f);
    }
    void resized() override {
        auto r = getLocalBounds();
        int x = 3; for (auto* b : subB) { int w = int(textWidth(mock::font(mock::fs(13.5f), juce::Font::bold), b->getButtonText())) + 24; b->setBounds(x, 3, w, 28); x += w + 2; } subW = x + 2;
        for (auto* b : {&importB, &exportB}) b->fontSize = 13.0f;
        importB.setBounds(r.getRight() - 90 - 8, 3, 90, 28); exportB.setBounds(importB.getX() - 6 - 136, 3, 136, 28);
        vp.setBounds(r.withTrimmedTop(42));
        const int w = juce::jmax(640, vp.getWidth() - vp.getScrollBarThickness());
        inner.layoutAll(w);
        inner.setSize(w, inner.totalH);
    }
private:
    struct OptRow : juce::Component {
        OptSpec s; SettingsView* owner;
        juce::ToggleButton tog; juce::Slider sld; juce::ComboBox drop; juce::OwnedArray<MockButton> segs;
        float val() const { return s.get ? s.get() : wm::mixer::settings().getOpt(s.key.toStdString(), s.def); }
        void put(float v) { if (s.set) s.set(v); else wm::mixer::settings().setOpt(s.key.toStdString(), v); if (owner->onSettingsChanged) owner->onSettingsChanged(); }
        OptRow(const OptSpec& sp, SettingsView* o) : s(sp), owner(o) {

            if (s.kind == OptSpec::Toggle) { tog.setTooltip(s.tip); tog.onClick = [this] { put(tog.getToggleState() ? 1.0f : 0.0f); }; addAndMakeVisible(tog); }
            if (s.kind == OptSpec::Slider) {
                sld.setSliderStyle(juce::Slider::LinearHorizontal); sld.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 22); sld.setRange(double(s.lo), double(s.hi), double(s.step));
                sld.setTextValueSuffix(s.suffix); sld.setColour(juce::Slider::thumbColourId, col::teal); sld.setDoubleClickReturnValue(true, double(s.def)); sld.setTooltip(s.tip); sld.setScrollWheelEnabled(false);   // the wheel scrolls the page and never changes a value by accident
                sld.onValueChange = [this] { put(float(sld.getValue())); }; addAndMakeVisible(sld);
            }
            if (s.kind == OptSpec::Seg) for (int i = 0; i < s.opts.size(); ++i) { auto* b = segs.add(new MockButton(s.opts[i])); b->radius = 3.0f; b->bold = true; b->fontSize = 13.0f; b->onClick = [this, i] { put(float(i)); sync(); }; addAndMakeVisible(b); }
            if (s.kind == OptSpec::Drop) { fill(s.opts); drop.onChange = [this] { put(float(drop.getSelectedId() - 1)); }; addAndMakeVisible(drop); }
            sync();
        }
        void fill(const juce::StringArray& o) { s.opts = o; drop.clear(juce::dontSendNotification); for (int i = 0; i < o.size(); ++i) drop.addItem(o[i], i + 1); sync(); }
        void sync() {
            const float v = val();
            tog.setToggleState(v > 0.5f, juce::dontSendNotification); sld.setValue(double(v), juce::dontSendNotification);
            for (int i = 0; i < segs.size(); ++i) segs[i]->setToggleState(i == int(v + 0.5f), juce::dontSendNotification);
            if (drop.getNumItems() > 0) drop.setSelectedId(juce::jlimit(0, drop.getNumItems() - 1, int(v + 0.5f)) + 1, juce::dontSendNotification);
        }
        void paint(juce::Graphics& g) override {
            g.setColour(mock::tc(0xffeceae4)); g.setFont(mock::font(mock::fs(14.5f))); g.drawText(s.label, 0, 0, s.kind == OptSpec::Toggle ? getWidth() - 30 : getWidth() * 60 / 100, getHeight(), juce::Justification::centredLeft, true);
            const juce::String hint = (s.key == "devStatus" && owner->audioStatus) ? owner->audioStatus() : (s.key == "saveNote" && owner->saveStatus) ? owner->saveStatus() : (s.key == "screenNote" && owner->screenStatus) ? owner->screenStatus() : (s.key == "gapNote" && owner->gapStatus) ? owner->gapStatus() : (s.key == "pwNote" && owner->computerSound) ? owner->computerSound() : (s.key == "loopStatus" && owner->loopStatus) ? owner->loopStatus() : (s.key == "hwNote" && owner->hwStatus) ? owner->hwStatus() : (s.key == "clkStatus" && owner->clockStatus) ? owner->clockStatus() : (s.key == "tmStatus" && owner->tmStatus) ? owner->tmStatus() : (s.key == "webStatus" && owner->webStatus) ? owner->webStatus() : s.hint;
            if (hint.isNotEmpty()) { g.setColour(s.kind == OptSpec::Note ? mock::tc(0xffffd100) : mock::tc(0xffb9b6ae)); g.setFont(mock::font(mock::fs(13.0f))); g.drawText(hint, getLocalBounds().withTrimmedRight(s.kind == OptSpec::Toggle ? 30 : 0), juce::Justification::centredRight, true); }
        }
        void resized() override {
            auto r = getLocalBounds();
            if (s.kind == OptSpec::Toggle) tog.setBounds(r.removeFromRight(24).withSizeKeepingCentre(22, 22));
            if (s.kind == OptSpec::Slider) sld.setBounds(r.removeFromRight(juce::jmin(200, r.getWidth() * 42 / 100)));
            if (s.kind == OptSpec::Drop) drop.setBounds(r.removeFromRight(juce::jmin((s.key == "iface" || s.key == "loopSrc") ? 220 : 150, r.getWidth() * ((s.key == "iface" || s.key == "loopSrc") ? 3 : 1) / 2 - ((s.key == "iface" || s.key == "loopSrc") ? 20 : 0))).reduced(0, 4));
            if (s.kind == OptSpec::Seg) { int x = r.getRight(); for (int i = segs.size() - 1; i >= 0; --i) { int w = int(textWidth(mock::font(mock::fs(13.0f), juce::Font::bold), s.opts[i])) + 20; x -= w; segs[i]->setBounds(x, 4, w, r.getHeight() - 8); } }
        }
    };
    struct Card { juce::String title; std::vector<std::unique_ptr<OptRow>> rows; juce::Rectangle<int> r; int col = 0, rowTop = 0; };
    struct Inner : juce::Component {
        SettingsView* o = nullptr; int totalH = 0; juce::Rectangle<int> layoutCard;
        void paint(juce::Graphics& g) override {
            g.fillAll(col::bg);
            if (!layoutCard.isEmpty()) drawCard(g, layoutCard, juce::String(juce::CharPointer_UTF8("Channel layout \xC2\xB7 names, icons and colours show everywhere (mixer, routing, MIDI hub)")), col::title);
            for (auto& c : o->cards) if (!c.r.isEmpty()) drawCard(g, c.r, c.title, col::title);
        }
        // Every tab shows its own cards, so nothing has to be scrolled. Tab 0 is the channel table.
        static int tabOf(const juce::String& t) {
            if (t == "Mixer" || t == "Level meters" || t == "Mixer views") return 1;
            if (t == "Devices" || t == "TotalMix link") return 3;
            if (t == "Remote control" || t == "Volume keys") return 4;
            return 2; }
        void layoutAll(int w) {
            const int gap = 10, rowH = 36, pad = 12, sec = o->section; const bool table = sec == 0;
            for (auto* b : o->modeB) b->setVisible(table); hideB().setVisible(table); resetB().setVisible(table); o->table.setVisible(table);
            layoutCard = table ? juce::Rectangle<int>(0, 0, w, 38 + 32 + o->table.neededHeight() + 8) : juce::Rectangle<int>();
            for (auto* b : o->modeB) b->fontSize = 13.0f; hideB().fontSize = resetB().fontSize = 13.0f;
            o->modeB[0]->setBounds(10, 32, 70, 28); o->modeB[1]->setBounds(84, 32, 90, 28); o->modeB[2]->setBounds(178, 32, 78, 28);
            hideB().setBounds(w - 10 - 116 - 6 - 116, 32, 116, 28); resetB().setBounds(w - 10 - 116, 32, 116, 28);
            o->table.setBounds(10, 66, w - 20, o->table.neededHeight());
            totalH = table ? layoutCard.getBottom() + 8 : 8; std::vector<Card*> v;
            for (auto& c : o->cards) { const bool on = !table && tabOf(c.title) == sec; c.r = {}; for (auto& x : c.rows) x->setVisible(on); if (on) v.push_back(&c); }
            if (v.empty()) return;
            const int cols = v.size() == 1 ? 1 : 2, cw = (w - (cols - 1) * gap) / cols; int ys[2] = {0, 0};
            for (auto* c : v) {   // the next card goes under the shorter column
                const int k = cols == 2 && ys[1] < ys[0] ? 1 : 0; c->r = {k * (cw + gap), ys[k], cw, 30 + int(c->rows.size()) * rowH + pad}; int yy = c->r.getY() + 30;
                for (auto& x : c->rows) { x->setBounds(c->r.getX() + pad, yy, cw - 2 * pad, rowH); yy += rowH; }
                ys[k] = c->r.getBottom() + gap;
            }
            totalH = juce::jmax(ys[0], ys[1]);
        }
        MockButton& hideB() { return o->hideB; } MockButton& resetB() { return o->resetB; }
    } inner;
    void setMode(int m) { table.mode = m; for (int i = 0; i < 3; ++i) modeB[i]->setToggleState(i == m, juce::dontSendNotification); table.rebuild(); resized(); }
    void gotoSection(int i) {
        for (int k = 0; k < subB.size(); ++k) subB[k]->setToggleState(k == i, juce::dontSendNotification);
        section = i; resized(); inner.repaint(); vp.setViewPosition(0, 0);
    }
    void addCard(const char* title, std::vector<OptSpec> specs) {
        cards.emplace_back(); auto& c = cards.back(); c.title = title;
        for (auto& sp : specs) {
#if JUCE_LINUX && !defined(WM_JUCE_AUDIO)
            if (sp.key == "loopSrc" || sp.key == "loopStatus") continue;   // Windows only
#endif
            c.rows.push_back(std::make_unique<OptRow>(sp, this)); inner.addAndMakeVisible(*c.rows.back()); }
    }
    static OptSpec T(const char* l, const char* k, bool d, const char* tip = "") { OptSpec s{OptSpec::Toggle, l, k, d ? 1.0f : 0.0f}; s.tip = tip; return s; }
    static OptSpec S(const char* l, const char* k, int d, juce::StringArray o, const char* tip = "") { OptSpec s{OptSpec::Seg, l, k, float(d), o}; s.tip = tip; return s; }
    static OptSpec D(const char* l, const char* k, int d, juce::StringArray o, const char* tip = "") { OptSpec s{OptSpec::Drop, l, k, float(d), o}; s.tip = tip; return s; }
    static OptSpec L(const char* l, const char* k, float d, float lo, float hi, float st, const char* suf, const char* tip = "") { OptSpec s{OptSpec::Slider, l, k, d, {}, lo, hi, st, suf}; s.tip = tip; return s; }
    bool accessCopied = false, reportCopied = false, clockClick = false;
    // One line that installs the same rule as packaging/udev/70-whiskermix-digiface.rules (tests/udev_command.sh compares them).
    static juce::String usbRuleCommand() {
        return R"CMD(printf '%s\n' 'SUBSYSTEM=="usb", ATTR{idVendor}=="2a39", ATTR{idProduct}=="3fa0", TAG+="uaccess"' 'SUBSYSTEM=="usb", ATTR{idVendor}=="2a39", ATTR{idProduct}=="3f8c", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/70-whiskermix-digiface.rules && sudo udevadm control --reload-rules && sudo udevadm trigger)CMD";
    }
    void buildCards() {
        inner.o = this;
        auto& st = wm::mixer::settings();
        auto real = [&](OptSpec s, std::function<float()> g, std::function<void(float)> f) { s.get = std::move(g); s.set = std::move(f); return s; };
        auto none = juce::StringArray{"None"};
        auto dim = real(L("Main out dim", "maindim", -20, -60, 0, 1, " dB", "How far Dim lowers the control room outputs"), [] { return 0.0f; }, [](float) {});
        dim.get = [this] { for (auto& b : mx.state().buses) if (b.controlRoom) return b.dimDb; return -20.0f; };
        dim.set = [this](float v) { for (auto& b : mx.state().buses) if (b.controlRoom) b.dimDb = v; };
        // Talkback, listenback, recall and external input act on the mixer (see the control room buttons); the inputs are the hardware input strips.
        auto chanToDrop = [this](int ch) { int k = 0; for (int i = 0; i < int(mx.state().channels.size()); ++i) { if (mx.state().channels[size_t(i)].playback) continue; ++k; if (i == ch) return float(k); } return 0.0f; };
        auto dropToChan = [this](float v) { const int want = int(v + 0.5f); int k = 0; for (int i = 0; i < int(mx.state().channels.size()); ++i) { if (mx.state().channels[size_t(i)].playback) continue; if (++k == want) return i; } return -1; };
        auto& fn = mx.state().fn; (void)fn;
        addCard("Mixer", {real(D("Talkback input", "talkIn", 0, none, "The talkback microphone (control room). Talkback sends it to the Phones outputs and lowers what else plays there"), [this, chanToDrop] { return chanToDrop(mx.state().fn.talkIn); }, [this, dropToChan](float v) { mx.state().fn.talkIn = dropToChan(v); }),
            real(L("Talkback dim", "talkDim", -20, -60, 0, 1, " dB", "How far the Phones outputs are lowered while Talkback is on"), [this] { return mx.state().fn.talkDimDb; }, [this](float v) { mx.state().fn.talkDimDb = v; }),
            real(D("Listenback input", "listenIn", 0, none, "The listenback microphone (recording room). Listenback plays it on the monitor outputs and lowers the mix there"), [this, chanToDrop] { return chanToDrop(mx.state().fn.listenIn); }, [this, dropToChan](float v) { mx.state().fn.listenIn = dropToChan(v); }),
            real(L("Listenback dim", "listenDim", -20, -60, 0, 1, " dB", "How far the monitor outputs are lowered while Listenback is on"), [this] { return mx.state().fn.listenDimDb; }, [this](float v) { mx.state().fn.listenDimDb = v; }),
            real(L("Main out recall", "recall", -10, -60, 6, 1, " dB", "The listening level the Recall button sets on the playing monitor"), [this] { return mx.state().fn.recallDb; }, [this](float v) { mx.state().fn.recallDb = v; }),
            dim,
            L("Maximum monitor volume", "monCap", 6, -40, 6, 1, " dB", "The monitor outputs (A, B, C, ...) never play louder than this, whatever the fader, a key, MIDI or OSC asks. Protects ears and speakers"),
            real(D("External input", "extIn", 0, none, "The stereo input the Ext. input button plays on the monitor outputs instead of the mix (for example a reference player)"), [this, chanToDrop] { return chanToDrop(mx.state().fn.extIn); }, [this, dropToChan](float v) { mx.state().fn.extIn = dropToChan(v); }),
            real(L("External input gain", "extGain", 0, -60, 6, 1, " dB", "Level of the external input on the monitor outputs, to match it to the mix"), [this] { return mx.state().fn.extGainDb; }, [this](float v) { mx.state().fn.extGainDb = v; }),
            S("Solo mode", "soloMode", 0, {"Solo", "PFL (live)"}), T("Exclusive solo", "exSolo", false, "Only one solo at a time: a new solo switches the previous one off")});
        addCard("Level meters", {L("Full scale samples for OVR", "clipN", 3, 1, 10, 1, "", "Samples in a row at or above 0 dBFS before a meter shows OVR (red); the light stays as long as the peak hold"),
            real(L("Peak hold time", "peak", 2, 0, 10, 0.5f, " s", "How long meter peaks stay. 0 = off"), [&st] { return st.peakHoldSec; }, [&st](float v) { st.peakHoldSec = v; }),
            T("RMS +3 dB", "rms3", true, "Shifts the RMS meters by +3 dB, so a full scale sine reads 0 dBFS on both peak and RMS"),
            real(T("Compressor/Expander meters", "gr", true, "Shows the compressor gain reduction under a strip when its compressor is on"), [&st] { return st.showGrOnStrips ? 1.0f : 0.0f; }, [&st](float v) { st.showGrOnStrips = v > 0.5f; })});
        addCard("Mixer views", {T("Center balance/pan when changing mono/stereo", "centerPan", true, "Splitting a stereo strip or joining two mono strips sets pan / balance to the centre"),
            T("2-row inputs", "rowsIn", false, "The hardware input strips wrap onto a second line instead of scrolling (not together with 2 ROW)"),
            T("Highlight submix frame", "hiSubmix", true, "Orange frame around the output whose mix the faders show (SUBMIX mode)")});
        addCard("Operation", {real(T("Disable double-click fader actions", "noDbl", false, "Double-click on a fader or knob does not reset it"), [&st] { return st.doubleClickReset ? 0.0f : 1.0f; }, [&st](float v) { st.doubleClickReset = v < 0.5f; }),
            T("Lock the mixer", "lockUi", false, "Faders, knobs and buttons of the strips cannot be moved by accident. The control room, snapshots and remotes still work"),
            S("Text size", "textSize", 1, {"Normal", "Large", "Larger"}, "Makes the small text bigger. To make everything bigger, resize the window or use the % button at the top"),
            T("Keep running when the window is closed", "trayOn", wmui::kStayOn > 0.5f, "Closing the window keeps the sound and the links running; the cat head in the system tray brings the window back or quits"),
            T("Start with the computer", "autoStart", wmui::kStayOn > 0.5f, "Opens WhiskerMix when you log in; with the option above it starts hidden in the tray"),
            S("Theme", "theme", 0, {"Dark", "Darker", "Light", "High contrast"}, "The colours of the window. The window is built again when you change it; sound and hardware keep running, the Pulse and TotalMix links reconnect"),
            T("Disable mouse wheel operation", "noWheel", false, "The mouse wheel does not move faders and knobs (scrolling the page still works)"),
            real(T("Save changes as you work", "auto", true, "Every fader, name and setting is saved within a second, and WhiskerMix opens where you left it. Off: only when you quit"), [&st] { return st.autosave ? 1.0f : 0.0f; }, [&st](float v) { st.autosave = v > 0.5f; }), OptSpec{OptSpec::Note, "Your mix", "saveNote"},
            real(T("Info bubbles on hover", "tips", true, "Show a short explanation when the mouse rests on a control"), [&st] { return st.tooltips ? 1.0f : 0.0f; }, [&st](float v) { st.tooltips = v > 0.5f; })});
        addCard("Snapshots and workspaces", {T("Snapshots keep the monitor volumes", "snapKeepMain", false, "Recalling a snapshot does not change how loud the monitors (Main out A, B, C, ...) are"),
            T("Load groups with snapshot", "snapGroups", false, "Off (as in TotalMix): recalling a snapshot keeps the current groups. On: the snapshot's groups are loaded too"),
            real(T("Open the autosave at start", "onstart", true, "Come back to where you left off"), [&st] { return st.loadAutosaveOnStart ? 1.0f : 0.0f; }, [&st](float v) { st.loadAutosaveOnStart = v > 0.5f; })});
        OptSpec hw{OptSpec::Note, "The Digiface's own mixer", "hwNote"}; hw.hint = "";
        OptSpec dv{OptSpec::Note, "Opened", "devStatus"};
        OptSpec ckm = S("Clock master", "clkMaster", 0, {"Digiface USB", "Pulse 16"}, "Only one unit may lead. Click again to send it again. Changing this sets the Digiface clock source (Linux, through the kernel driver's Sync Source control) and, when the Pulse is connected on its page, the Pulse clock source and rate");
        ckm.set = [this](float v) { wm::mixer::settings().setOpt("clkMaster", v); clockClick = true; };
        OptSpec ifc = D("Interface", "iface", 0, {"System default"}, "Pick the audio interface WhiskerMix opens (inputs included)");
#if JUCE_LINUX && !defined(WM_JUCE_AUDIO)
        ifc.tip = "Where Main and the other outputs play, and where the inputs come from. Automatic takes the Digiface when it is plugged in";
        ifc.get = [this] { const auto n = juce::String(juce::CharPointer_UTF8(wm::mixer::settings().getStr("pwDevName").c_str())); if (n.isEmpty() || !deviceList) return 0.0f; const int i = deviceList().indexOf(n); return float(juce::jmax(0, i)); };
        ifc.set = [this](float v) { const auto l = deviceList ? deviceList() : juce::StringArray(); const int i = int(v + 0.5f); if (onDevice) onDevice(i - 1); wm::mixer::settings().setStr("pwDevName", i > 0 && i < l.size() ? l[i].toStdString() : ""); };
#endif
        addCard("Devices", {ifc, dv, D("Computer audio from", "loopSrc", 0, {"Windows default output"}, "Windows: captures what is played to this output and feeds the COMPUTER strip. Choose an output WhiskerMix does not play to"), OptSpec{OptSpec::Note, "Capture", "loopStatus"}, S("Sample rate", "rate", 1, {"44.1", "48", "88.2", "96", "176.4", "192"}, "ADAT channels per direction: 32 at 44.1/48, 16 at 88.2/96, 8 at 176.4/192 (Digiface USB, ADAT)"), ckm, S("Pulse on Digiface input", "clkPort", 0, {"1", "2", "3", "4"}, "Which optical input of the Digiface the Pulse is plugged into; the Digiface follows this input when the Pulse leads"), OptSpec{OptSpec::Note, "Clock", "clkStatus"}, S("Buffer (samples)", "buf", 5, {"32", "64", "128", "256", "512", "1024", "2048"}, "Same list as the RME driver: 32 to 2048 samples"), hw});
#if JUCE_LINUX && !defined(WM_JUCE_AUDIO)
        OptSpec screenRow = D("HDMI speaker plays on", "screenC", 0, {"Automatic"}, "The output for the speaker that is not on the interface (HDMI, TV, receiver; speaker C in the start layout). Automatic takes the one your system used before, else the one it ranks first. With more than one HDMI output, pick your TV or receiver here");
        screenRow.get = [this] { const auto n = wm::mixer::settings().getStr("pwScreen"); if (n.empty()) return 0.0f; for (size_t i = 0; i < screens.size(); ++i) if (sameScreen(screens[i].first, n)) return float(i + 1); return 0.0f; };
        screenRow.set = [this](float v) { const int i = int(v + 0.5f) - 1; const bool on = i >= 0 && i < int(screens.size()); wm::mixer::settings().setStr("pwScreen", on ? screens[size_t(i)].first : ""); wm::mixer::settings().setStr("pwScreenText", on ? screens[size_t(i)].second : ""); };
        OptSpec reportRow = real(S("Sound report", "sndReport", 1, {"Copy"}, "Copies a text that says what plays where: devices, programs, connections, settings. Paste it where you ask for help. No serial numbers, nothing is sent anywhere. Lit = copied"),
            [this] { return reportCopied ? 0.0f : 1.0f; }, [this](float) { if (soundReport) { juce::SystemClipboard::copyTextToClipboard(soundReport()); reportCopied = true; } });
        { std::vector<OptSpec> more = {T("Computer sound plays through WhiskerMix", "pwTake", true, "While WhiskerMix is open, the system's sound output is WhiskerMix Computer: browser, games and players arrive on the first Software playback strip. Closing WhiskerMix puts your own output back. Off: choose WhiskerMix Computer yourself in the system's sound settings"),
            T("A DAW on the Digiface goes through WhiskerMix too", "pwCatch", true, "A program that plays straight to the interface, such as Bitwig with the Digiface as its device: what it sends to channels 1 and 2 arrives on the first Software playback strip, so its volume, Main and the volume keys work on it. Its other channels stay direct (an effect unit on 13/14 keeps working). When WhiskerMix closes or you switch this off, that program is silent until it opens its sound device again, so the speakers never jump to full level"),
            OptSpec{OptSpec::Note, "Computer sound", "pwNote"}, OptSpec{OptSpec::Note, "Sound gaps in the computer", "gapNote"},
            screenRow, OptSpec{OptSpec::Note, "HDMI speaker now", "screenNote"},
            S("HDMI speaker in 5.1", "c51m", 0, {"Automatic", "HDMI card", "Off"}, "Automatic: as soon as its output has six channels, for example TV_AC3 (Bazzite's Dolby Digital output for the TV). HDMI card: also switches the graphics card's own HDMI output to 5.1, for a receiver that takes six plain channels; never while TV_AC3 is there. With 5.1 the system's sound output is WhiskerMix Computer 5.1, so games and films find six channels. The other speakers play it folded to left and right"),
            T("Stereo on HDMI also from the rear speakers", "c51rear", true, "Music, YouTube and your DAW play on the HDMI speaker from the front and, 3 dB lower, from the rear. Games and films in 5.1 are not touched. The other speakers never get the copies"),
            reportRow,
            S("Mixing happens in", "mixAt", 0, {"Computer", "Digiface"}, "Computer: every effect works on every channel; inputs take the way through the computer, so you hear them a little later (see Buffer). Digiface (experimental): its own mixer does it without delay, as TotalMix does; effects then only work on the computer's sound. Needs the permission below. On the first real Digiface the levels came back but the volumes did not follow yet. Turn the speakers down first")};
          for (size_t k = 0; k < more.size(); ++k) { cards.back().rows.insert(cards.back().rows.begin() + long(2 + k), std::make_unique<OptRow>(more[k], this)); inner.addAndMakeVisible(*cards.back().rows[2 + k]); } }
#endif
#if JUCE_LINUX
        // A Flatpak cannot give itself access to a USB device, and the app never asks for administrator rights: the user pastes one line, once.
        OptSpec ac = real(S("Permission, only to let the Digiface mix", "dfAccess", 1, {"Copy command"}, "Linux only lets WhiskerMix work the Digiface's own mixer after a small USB rule is installed, once. Click to copy the command, paste it in a terminal, type your password, then unplug the Digiface and plug it back in. Lit = copied"),
            [this] { return accessCopied ? 0.0f : 1.0f; }, [this](float) { juce::SystemClipboard::copyTextToClipboard(usbRuleCommand()); accessCopied = true; });
        cards.back().rows.push_back(std::make_unique<OptRow>(ac, this)); inner.addAndMakeVisible(*cards.back().rows.back());
#endif
        OptSpec midi = T("MIDI control", "rcMidi", false, "TotalMix-style MIDI control for up to four remotes: CC 7 on channel 1 = main volume, notes on channel 1 = Dim 93, Mono 42, Talkback 94, Recall 95, Speaker B 50, cue 62 to 66, snapshots 54 to 61, and CC 102 to 117 for the faders. Pick the ports in the gear menu, MIDI remote 1 to 4");
        midi.hint = "ports: gear menu";
        OptSpec osc = T("OSC", "rcOsc", false, "Receive OSC on the port below (RME's TotalMix OSC table: /1/volume1-8, /1/mute/1/n, /1/mainDim, /setSubmix and more; see the manual). Any device on your network that reaches the port can control the mixer while this is on");
        OptSpec mk = T("Mackie Control", "rcMackie", true, "The MIDI remotes are Mackie Control surfaces (or a unit in Mackie mode): eight faders, pan, mute, solo, select, bank buttons, master fader. Pick an output port too, so the lights, motor faders and display follow the mixer");
        OptSpec ld = T("Mackie display: names and values", "rcLcd", true, "Channel names and fader values on the unit's display. Off: only which strip the eight faders start at");
        OptSpec fk = T("F-keys A / B / C speakers", "rcFkeys", true, "F10, F11 and F12 select monitor A, B and C while the WhiskerMix window has the focus (on the MX Keys: Fn + F10 ...)"); fk.hint = "F10 F11 F12";
        addCard("Remote control", {midi, mk, ld, osc, L("OSC port in", "oscPort", 7001, 1024, 65535, 1, "", "UDP port WhiskerMix listens on. Set the remote's outgoing port to this (TotalMix typical: 7001 or 8000)"),
            OptSpec{OptSpec::Note, "Open on the phone", "webStatus"}, T("Phone remote", "webOn", false, "A web page for any phone or tablet on your network: faders of every mix, mute, solo, monitors, dim, mono, talkback, snapshots. The page asks for the code shown here. Off = nothing listens"),
            L("Phone remote port", "webPort", 8087, 1024, 65535, 1, "", "TCP port of the phone page"),
            T("OSC meter levels", "oscLevels", false, "Sends the levels too, ten times a second. Off saves network traffic. Both OSC forms work: RME's classic table (/1/level1Left) and Global OSC (/level/in/0, in dBFS)"),
            T("OSC feedback", "oscFb", true, "Sends fader positions, dB values, names, mute, solo and the monitor buttons back to the device that last sent OSC, so the remote follows the mixer. Meter levels are not sent"),
            L("OSC port out", "oscPortOut", 9001, 1024, 65535, 1, "", "UDP port on the remote that feedback goes to. Set the remote's incoming port to this (TotalMix typical: 9001 or 9000)"), fk});
#ifdef WM_JUCE_AUDIO
        addCard("TotalMix link", {T("Control the hardware through TotalMix", "tmLink", false, "RME's driver holds the Digiface on Windows and macOS, so WhiskerMix works it through TotalMix FX (2.1 or later): faders, volumes, mutes, control room and meters both ways. Your TotalMix mix is read first and taken over, nothing changes when you switch it on. In TotalMix: Options, Settings, OSC, a free Remote Controller: In Use, address 127.0.0.1, the two ports below, Mode Global OSC; Details: Send changes, Send status, Send Level Messages. Then Options, Enable OSC Control, and switch Follow Submix off"),
            OptSpec{OptSpec::Note, "State", "tmStatus"},
            T("Use the channel names from TotalMix", "tmNames", false, "Puts TotalMix's names on the strips of the hardware and keeps them the same. Icons and colours stay yours. Off: your WhiskerMix names stay"),
            L("TotalMix port incoming", "tmOut", 7002, 1024, 65535, 1, "", "The port TotalMix listens on (its Port incoming)"), L("TotalMix port outgoing", "tmIn", 9002, 1024, 65535, 1, "", "The port TotalMix sends to (its Port outgoing)")});
#endif
        // after totalmix-volume-control (github.com/fgimian/totalmix-volume-control): same step limits (up to 6 dB in 0.5 steps, fine up to 3 dB in 0.25 steps)
        addCard("Volume keys", {S("Keyboard volume keys control", "rcVolKeys", 0, {"Main", "System"}, "Main: the volume and mute keys move the playing monitor (WhiskerMix's key listener). Linux output: WhiskerMix leaves them to the desktop. Ctrl or Alt + a volume key is always left to the desktop"),
            L("Volume key step", "volStep", 2, 0.5f, 6, 0.5f, " dB", "How much one press of Volume up / down changes the playing monitor (also wm-monitor vol+ and vol- without a number)"),
            L("Fine step (Shift + volume key)", "volFine", 1, 0.25f, 3, 0.25f, " dB", "Hold Shift while pressing a volume key for this smaller step (also wm-monitor vol+ fine)"),
            T("Snap to whole steps", "volSnap", true, "The volume lands on whole steps: -13.3 dB up by 2 gives -12, then -10. Off: -11.3, then -9.3"),
            S("Mute key", "muteKey", 0, {"Mute", "Dim"}, "What the keyboard's Mute key does to the playing monitor"),
            T("Volume pop-up", "volPopup", true, "Shows the monitor's volume in the top-left corner of the screen for 2 seconds after a volume key, Mute or Dim, also when WhiskerMix is behind other windows")});
        rebuildDrops();
    }
    void rebuildDrops() {
        juce::StringArray in{"None"}; for (auto& c : mx.state().channels) if (!c.playback) in.add(juce::String(c.name));
        const juce::ScopeGuard after{[this] { refreshScreens(); }};
        for (auto& c : cards) for (auto& r : c.rows) if (r->s.kind == OptSpec::Drop) { if (r->s.key == "iface") { if (deviceList) r->fill(deviceList()); } else if (r->s.key == "screenC") { screensShown = false; } else if (r->s.key == "loopSrc") { if (loopList) r->fill(loopList()); } else r->fill(in); }
    }
    void exportSettings() {
        chooser = std::make_unique<juce::FileChooser>("Export settings", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("whiskermix-settings.json"), "*.json");
        dialogOpen() = true; chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& fc) { dialogOpen() = false;
            auto f = fc.getResult(); if (f != juce::File()) f.replaceWithText(juce::String(wm::mixer::settings().toJson())); });
    }
    void importSettings() {
        chooser = std::make_unique<juce::FileChooser>("Import settings", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.json");
        dialogOpen() = true; chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) { dialogOpen() = false;
            auto f = fc.getResult(); if (f == juce::File() || !f.existsAsFile()) return;
            if (wm::mixer::settings().fromJson(f.loadFileAsString().toStdString())) { syncSettings(); if (onSettingsChanged) onSettingsChanged(); } });
    }
    wm::mixer::Mixer& mx; LayoutTable table; juce::Viewport vp; MockButton hideB, resetB, exportB, importB; juce::OwnedArray<MockButton> modeB, subB;
    std::vector<Card> cards; std::unique_ptr<juce::FileChooser> chooser; int subW = 0, section = 0;
};

}  // namespace wmui
