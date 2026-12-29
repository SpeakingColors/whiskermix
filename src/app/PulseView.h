// Pulse 16 page: connection, clock, headphones, levels, routing, presets and unit settings.
// All values come from wm::pulse16::Session. Nothing is sent until the user changes a control, and the page shows
// what the unit reported on connect (the unit's own screen can disagree with what it is really running).
#pragma once
#include "StayOnTop.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>
#include "PulseLink.h"
#include "MixerView.h"
#include "Look.h"
#include "MockKit.h"
#include "../routing/AdatRouting.h"

namespace wmui {

class PulseView : public juce::Component, private juce::Timer {
public:
    // Applies the Pulse side of a clock plan: clock source, and the master rate when the Pulse leads. Does nothing when the Pulse is not
    // connected. Returns true when the commands were sent.
    bool applyClockPlan(const wm::routing::ClockPlan& p) {
        if (!p.ok || !session.connected()) return false;
        if (p.sendPulseClock) session.setClock(p.pulseClock);
        if (p.sendPulseRate) session.setRate(p.pulseRate);
        return true;
    }
    // 1 = the Pulse makes its own clock, 0 = it follows an input, -1 = not known (not connected).
    int leadsClock() const { return session.connected() && session.state().clockKnown ? (session.state().clock == wm::pulse16::Clock::Master ? 1 : 0) : -1; }
    PulseView() : session(link) {
        link.onSysEx = [this](const wm::pulse16::Bytes& m) { feedSysEx(m); };
        link.onSent = [this](const wm::pulse16::Bytes& m) { logSysEx("OUT", m); };
        auto lab = [this](juce::Label& l, const char* t) { l.setText(t, juce::dontSendNotification); l.setColour(juce::Label::textColourId, col::dim); l.setFont(mock::font(mock::fs(12.5f))); addAndMakeVisible(l); };
        auto btn = [this](juce::TextButton& b, const char* t, std::function<void()> f, const char* tip) { b.setButtonText(t); b.setTooltip(tip); b.onClick = std::move(f); addAndMakeVisible(b); };

        lab(inLab, "MIDI in"); lab(outLab, "MIDI out");
        addAndMakeVisible(inBox); addAndMakeVisible(outBox);
        btn(findB, "Find Pulse", [this] { findPulse(); }, "Tries each MIDI port pair and keeps the one the Pulse answers on. Sends one short SysEx query to every port.");
        btn(connectB, "Connect", [this] { connect(); }, "Open the selected ports and read the unit's state");
        statusLab.setColour(juce::Label::textColourId, col::dim); addAndMakeVisible(statusLab);

        // header band: status pills, Connect / Unplug cable
        unplugB.setButtonText("Unplug cable"); unplugB.setTooltip("Close the MIDI ports and stop talking to the Pulse (nothing is changed on the unit)");
        unplugB.onClick = [this] { link.close(); session.disconnect(); setControlsEnabled(false); stopTimer(); statusLab.setText("Not connected", juce::dontSendNotification); repaint(); };
        addAndMakeVisible(unplugB);
        // clock source as three buttons (the combo below stays as the model and is hidden)
        { const char* cn[3] = {"Master", "ADAT", "BNC"}; for (int i = 0; i < 3; ++i) { ckB[i].setButtonText(cn[i]); ckB[i].setTooltip("Clock source: only one device may be master"); ckB[i].setClickingTogglesState(false);
            ckB[i].onClick = [this, i] { clockBox.setSelectedId(i + 1, juce::sendNotification); syncClockButtons(); }; addAndMakeVisible(ckB[i]); } }
        // clock
        lab(clockLab, "Clock source"); lab(rateLab, "Master sample rate");
        addChildComponent(clockBox); addAndMakeVisible(rateBox);
        clockBox.addItem("Master (the Pulse)", 1); clockBox.addItem("ADAT", 2); clockBox.addItem("BNC", 3);
        for (int i = 0; i < 9; ++i) rateBox.addItem(rateNames[i], i + 1);
        clockBox.setTooltip("Only one device may be master. Master = the Pulse's own clock. ADAT and BNC need a signal or it shows no lock.");
        clockBox.onChange = [this] {
            if (guard) return;
            session.setClock(wm::pulse16::Clock(clockBox.getSelectedId() - 1));
            statusLab.setText(clockBox.getSelectedId() == 1 ? "Clock: Pulse is master" : "Clock follows an input. If nothing feeds it the Pulse shows no lock; switch back to Master.", juce::dontSendNotification);
        };
        rateBox.setTooltip("Sample rate the Pulse runs at when it is master");
        rateBox.onChange = [this] { if (guard) return; session.setRate(wm::pulse16::Rate(rateBox.getSelectedId() - 1)); };
        btn(resendRateB, "Resend", [this] { if (rateBox.getSelectedId() > 0) session.setRate(wm::pulse16::Rate(rateBox.getSelectedId() - 1)); },
            "The Pulse screen can show a rate it is not running. This sends the chosen rate again.");
        clockHint.setColour(juce::Label::textColourId, col::dim); clockHint.setFont(mock::font(mock::fs(12.0f)));
        clockHint.setText("Pulse on Master: set the audio interface to follow its ADAT input. Never set both to follow each other.", juce::dontSendNotification);
        addAndMakeVisible(clockHint);

        // headphones
        lab(hpLab, "Headphone volume"); lab(hpSrcLab, "Source"); lab(hpChLab, "Channel");
        hpVol.setSliderStyle(juce::Slider::LinearHorizontal); hpVol.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 20);
        hpVol.setRange(0, 79, 1); hpVol.setColour(juce::Slider::thumbColourId, col::teal); hpVol.setTooltip("0 is the loudest (0 dB). The lowest position is Off.");
        hpVol.textFromValueFunction = [](double v) { return v < 1 ? juce::String("Off") : juce::String(int(v) - 79) + " dB"; };
        hpVol.onValueChange = [this] { if (!guard) session.sendHeadphoneVolume(int(hpVol.getValue())); };
        addAndMakeVisible(hpVol); hpVol.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        const char* srcs[8] = {"Analog In", "Analog Out", "ADAT IN", "ADAT OUT", "MADI IN", "MADI OUT", "DANTE IN", "DANTE OUT"};
        for (int i = 0; i < 8; ++i) hpSrc.addItem(srcs[i], i + 1);
        hpSrc.onChange = [this] { if (!guard) session.sendHeadphoneSource(wm::pulse16::HpSource(hpSrc.getSelectedId() - 1)); };
        addAndMakeVisible(hpSrc);
        for (int i = 0; i < 17; ++i) hpCh.addItem(juce::String(i * 2 + 1) + "+" + juce::String(i * 2 + 2), i + 1);
        hpCh.onChange = [this] { if (!guard) sendHpChannel(); };
        addAndMakeVisible(hpCh);
        hpMono.setButtonText("Mono"); hpMono.onClick = [this] { if (!guard) sendHpChannel(); }; addAndMakeVisible(hpMono);
        hpMono.setTooltip("Mono listens to one channel. Only channels 1 to 34 have been checked.");

        // levels
        for (int i = 0; i < 16; ++i) {
            for (int o = 0; o < 2; ++o) {
                auto& s = o == 0 ? inGain[size_t(i)] : outLvl[size_t(i)];
                s.setSliderStyle(juce::Slider::LinearVertical); s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 40, 16);
                s.setColour(juce::Slider::thumbColourId, o == 0 ? col::teal : col::orange);
                if (o == 0) { s.setRange(0, 28, 1); s.setDoubleClickReturnValue(true, 0); s.setTextValueSuffix(""); s.textFromValueFunction = [](double v) { return juce::String(20 - int(v)); }; s.setTooltip("Input gain, 0 to +28 dB. The number is the input level in dBu (20 minus gain). Fader up = more gain, like RemoteFish."); }
                else { s.setRange(-8, 20, 1); s.setDoubleClickReturnValue(true, 20); s.setTooltip("Output reference level in dBu."); }
                s.setValue(o == 0 ? 0 : 20, juce::dontSendNotification); s.updateText();
                s.onValueChange = [this, i, o, &s] {
                    if (guard) return;
                    if (o == 0) session.setInputGain(i + 1, int(s.getValue()));
                    else session.setOutputLevel(i + 1, wm::pulse16::dbuToOutputLevel(int(s.getValue())));
                    if (linkPairs.getToggleState()) {   // Link pairs: 1/2, 3/4, ... move together (each side is sent with the same command)
                        auto& other = o == 0 ? inGain[size_t(i ^ 1)] : outLvl[size_t(i ^ 1)];
                        if (int(other.getValue()) != int(s.getValue())) other.setValue(s.getValue(), juce::sendNotificationSync);
                    }
                };
                addAndMakeVisible(s);
            }
        }

        linkPairs.setButtonText("Link pairs"); linkPairs.setTooltip("Inputs and outputs 1/2, 3/4, ... move together"); addAndMakeVisible(linkPairs);
        allPlus20.setButtonText("All +20"); allPlus20.setTooltip("Set every input to +20 dBu (gain 0 dB, the most headroom)"); addAndMakeVisible(allPlus20);
        allPlus20.onClick = [this] {
            juce::Component::SafePointer<PulseView> safe(this);   // made here, not in the inner capture: MSVC rejects `this` there
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle("All inputs to +20 dBu").withMessage("This sets the gain of all 16 inputs to 0 dB on the Pulse.").withButton("Set").withButton("Cancel").withAssociatedComponent(this),
                [safe](int r) { if (!safe || r != 1) return; for (auto& g : safe->inGain) g.setValue(0, juce::sendNotificationSync); });
        };

        // presets
        for (int i = 0; i < 6; ++i) {
            btn(loadB[size_t(i)], "Load", [this, i] { loadMenu(i + 1); }, "Recall this preset stored in the Pulse: everything, or only the gains, the levels or the routing");
            btn(saveB[size_t(i)], "Save", [this, i] { confirmSave(i + 1); }, "Store the Pulse's current settings in this slot (overwrites it)");
        }

        // unit settings
        lab(brLab, "Display brightness");
        bright.setSliderStyle(juce::Slider::LinearHorizontal); bright.setTextBoxStyle(juce::Slider::TextBoxRight, false, 50, 20); bright.setRange(0, 15, 1);
        bright.setColour(juce::Slider::thumbColourId, col::teal); bright.setTooltip("Higher = brighter display (the unit takes 0 as brightest, so the value is flipped when sent)");
        bright.onValueChange = [this] { if (!guard) session.sendBrightness(15 - int(bright.getValue())); };
        addAndMakeVisible(bright);
        keyClick.setButtonText("Key click"); keyClick.onClick = [this] { if (!guard) session.sendKeyClick(keyClick.getToggleState()); }; addAndMakeVisible(keyClick);
        keyClick.setToggleState(true, juce::dontSendNotification);
        metersTgl.setButtonText("Level meters"); addAndMakeVisible(metersTgl);
        metersTgl.setTooltip("The unit's own levels beside each fader, top 0, bottom -60 dBFS. How many dB each step in between is worth is not known yet, so read them as a guide");
        metersTgl.onClick = [this] { repaint(lvlR); };
        btn(backupB, "To file...", [this] { backupToFile(); }, "Save gains, levels, routing, clock, rate and headphone settings to a file");
        btn(restoreB, "From file...", [this] { restoreFromFile(); }, "Load a backup file and send it to the Pulse");
        btn(backupNowB, "Backup now", [this] { backupText.setText(juce::String(wm::pulse16::toText(session.state())), false); showPane(false, true); }, "Write the unit's gains, levels, routing, clock, rate and headphone settings as text");
        btn(copyBackB, "Copy", [this] { juce::SystemClipboard::copyTextToClipboard(backupText.getText()); }, "Copy the backup text");
        btn(restoreTxtB, "Restore", [this] {
            wm::pulse16::Pulse16State b; if (!wm::pulse16::fromText(backupText.getText().toStdString(), b)) { statusLab.setText("Not a valid Pulse 16 backup text", juce::dontSendNotification); return; }
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle("Restore backup").withMessage("This sends the pasted gains, levels, routing, clock, sample rate and headphone settings to the Pulse.").withButton("Restore").withButton("Cancel").withAssociatedComponent(this),
                [this, b](int r) { if (r == 1) { int n = session.applyState(b); statusLab.setText("Restored (" + juce::String(n) + " settings sent)", juce::dontSendNotification); refreshFromState(); } }); }, "Send the pasted backup text to the unit");
        // options the unit reports in its settings block; each change is read back from the unit
        for (size_t k = 0; k < wm::pulse16::optionList().size(); ++k) {
            const auto& o = wm::pulse16::optionList()[k]; auto* c = optBox.add(new juce::ComboBox()); for (size_t v = 0; v < o.values.size(); ++v) c->addItem(o.values[v], int(v) + 1);
            c->setTooltip(juce::String(o.name) + (o.seenOnWire ? "" : ". Reading it works; changing it follows the unit's own numbering but has never been tried, so WhiskerMix reads it back and says whether it took. If the sample rate moves instead, it is put back"));
            c->onChange = [this, id = o.id, c] { if (!guard && c->getSelectedId() > 0) session.setOption(id, c->getSelectedId() - 1); }; addAndMakeVisible(c);
        }
        backupText.setMultiLine(true); backupText.setTooltip("Backup text: press Backup now, or paste a saved backup and press Restore"); 
        btn(logToggle, juce::CharPointer_UTF8("\xE2\x96\xB8 SysEx log"), [this] { showPane(!logOpen, false); }, "Show the last messages between WhiskerMix and the Pulse 16. The unit's ID is shown as -- unless you made it visible above");
        logToggle.setButtonText(juce::String(juce::CharPointer_UTF8("\xE2\x96\xB8 SysEx log")));
        btn(textB, "Text", [this] { showPane(false, !textOpen); }, "Show the backup as text: copy it, or paste a saved one and press Restore");
        addChildComponent(pane); pane.addChildComponent(backupText);
        pane.onPaint = [this](juce::Graphics& g) {
            auto r = pane.getLocalBounds(); g.setColour(mock::tc(0xff34373e)); g.fillRoundedRectangle(r.toFloat(), 8.0f); g.setColour(col::line); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 8.0f, 1.0f);
            g.setColour(mock::tc(0xffeceae4)); g.setFont(mock::font(mock::fs(11.0f), juce::Font::bold)); g.drawText(logOpen ? "SYSEX LOG, NEWEST FIRST" : "BACKUP AS TEXT", 12, 8, 300, 18, juce::Justification::centredLeft, false);
            if (!logOpen) return;
            auto lr = r.reduced(12).withTrimmedTop(24); g.setColour(mock::tc(0xff1f2125)); g.fillRoundedRectangle(lr.toFloat(), 4.0f);
            g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), mock::fs(9.5f), juce::Font::plain)); int n = (lr.getHeight() - 4) / 13;
            for (int i = 0; i < n && i < logLines.size(); ++i) { const auto& ln = logLines[logLines.size() - 1 - i]; g.setColour(ln.contains(" OUT ") ? col::orange : col::mint); g.drawText(ln, lr.getX() + 6, lr.getY() + 2 + i * 13, lr.getWidth() - 12, 13, juce::Justification::centredLeft, true); } };
        btn(logClear, "Clear", [this] { logLines.clear(); pane.repaint(); }, "Empty the log"); btn(logCopy, "Copy", [this] { juce::SystemClipboard::copyTextToClipboard(logLines.joinIntoString("\n")); }, "Copy the log text");
        pollsTgl.setButtonText("show meter polls"); pollsTgl.setTooltip("The unit is asked for meter data several times a second; hidden unless this is on"); addAndMakeVisible(pollsTgl);

        unitNote.setColour(juce::Label::textColourId, col::dim); unitNote.setFont(mock::font(mock::fs(11.5f)));
        unitNote.setText("", juce::dontSendNotification);
        addAndMakeVisible(unitNote);
        setControlsEnabled(false);
        refreshPorts();
        statusLab.setText("Not connected", juce::dontSendNotification);
    }
    ~PulseView() override { link.close(); }

    // Starts a session without opening ports (replaying a capture in tests and screenshots).
    void beginReplay() { session.connect(juce::Time::getMillisecondCounter()); }

    // Everything the Pulse sends ends up here. Also usable to replay a captured connect (tests, screenshots).
    void feedSysEx(const wm::pulse16::Bytes& m) {
        logSysEx("IN ", m);
        session.onSysEx(m);
        const bool isMeter = m.size() == 46 && m[9] == 0x04;
        if (session.connected() && session.haveState() && !controlsOn) { statusLab.setText(connectedText(), juce::dontSendNotification); setControlsEnabled(true); }
        if (isMeter) { if (metersTgl.getToggleState()) repaint(lvlR); return; }    // 4.5 polls a second: do not rebuild every control
        refreshFromState();
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(col::bg);
        const juce::Colour mute = mock::tc(0xffa8a59d), ink = mock::tc(0xffeceae4);
        // header band
        g.setColour(mock::tc(0xff34373e)); g.fillRoundedRectangle(conn.toFloat(), 8.0f); g.setColour(col::line); g.drawRoundedRectangle(conn.toFloat().reduced(0.5f), 8.0f, 1.0f);
        { juce::Font f(mock::fs(20.0f), juce::Font::bold); f.setExtraKerningFactor(0.08f); g.setFont(f); g.setColour(ink); g.drawText("PULSE 16", conn.getX() + 12, conn.getY() + 5, 130, 30, juce::Justification::centredLeft); }
        g.setFont(mock::font(mock::fs(10.0f))); g.setColour(mute); g.drawText("Ferrofish Pulse 16 over MIDI SysEx", conn.getX() + 140, conn.getY() + 10, 220, 20, juce::Justification::centredLeft);
        bool on = session.status() == wm::pulse16::Status::Connected;
        auto pill = [&](juce::Rectangle<int> r, const juce::String& t, bool dot, juce::Colour dc, bool mono) {
            g.setColour(mock::tc(0xff1f2125)); g.fillRoundedRectangle(r.toFloat(), 11.0f); g.setColour(col::line); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 11.0f, 1.0f);
            if (dot) { g.setColour(dc); g.fillEllipse(float(r.getX() + 9), float(r.getCentreY() - 3), 6.0f, 6.0f); }
            g.setColour(ink); g.setFont(mono ? juce::Font(juce::Font::getDefaultMonospacedFontName(), mock::fs(10.0f), juce::Font::plain) : mock::font(mock::fs(10.0f))); g.drawText(t, r.withTrimmedLeft(dot ? 18 : 10), juce::Justification::centredLeft, false); };
        pill({conn.getX() + 368, conn.getY() + 9, 120, 22}, on ? "Connected" : session.status() == wm::pulse16::Status::Lost ? "Connection lost" : "Not connected", true, on ? col::teal : mock::tc(0xff6a6f7a), false);
        idR = {conn.getX() + 498, conn.getY() + 9, 176, 22};   // the ID holds the unit's serial number: hidden until clicked, so a screenshot is safe to share
        pill(idR, "unit ID: " + (!on ? juce::String("not read yet") : showId ? juce::String(wm::pulse16::idText(session.unitId())) : juce::String("hidden, click")), false, col::teal, true);
        g.setColour(mute); g.setFont(mock::font(mock::fs(11.0f))); g.drawText("MIDI in", conn.getX() + 12, conn.getY() + 44, 48, 28, juce::Justification::centredLeft); g.drawText("MIDI out", conn.getX() + 254, conn.getY() + 44, 56, 28, juce::Justification::centredLeft);
        g.setFont(mock::font(mock::fs(10.5f))); g.drawText(infoText, infoR, juce::Justification::topLeft, true);
        drawCard(g, clockR, "Clock and sample rate"); drawCard(g, hpR, "Headphones");
        g.setColour(mute); g.setFont(mock::font(mock::fs(9.0f))); g.drawText("CLOCK SOURCE", clockR.getX() + 12, clockR.getY() + 26, 100, 12, juce::Justification::centredLeft, false); g.drawText("MASTER SAMPLE RATE", clockR.getX() + 216, clockR.getY() + 26, 140, 12, juce::Justification::centredLeft, false);
        g.drawText("SOURCE", hpR.getX() + 12, hpR.getY() + 26, 80, 12, juce::Justification::centredLeft, false); g.drawText("CHANNEL", hpR.getX() + 150, hpR.getY() + 26, 80, 12, juce::Justification::centredLeft, false); g.drawText("VOLUME", hpR.getX() + 12, hpR.getY() + 62, 80, 12, juce::Justification::centredLeft, false);
        g.setColour(mock::tc(0xff1f2125)); g.setFont(mock::font(mock::fs(10.0f))); g.setColour(mute); g.drawFittedText(clockHintTxt, clockR.getX() + 12, clockR.getY() + 73, clockR.getWidth() - 24, 28, juce::Justification::topLeft, 2, 1.0f);
        drawCard(g, lvlR, "");
        {   // levels: headings, divider and channel numbers
            int sw = (lvlR.getWidth() - 16) / 32, x0 = lvlR.getX() + 8, mid = x0 + 16 * sw;
            juce::Font hf(12.0f, juce::Font::bold); hf.setExtraKerningFactor(0.08f); g.setFont(hf);
            g.setColour(col::teal); g.drawText("INPUT GAIN 1-16", x0 + 4, lvlR.getY() + 8, 16 * sw, 16, juce::Justification::centredLeft);
            g.setColour(col::orange); g.drawText("OUTPUT LEVEL 1-16", mid + 8, lvlR.getY() + 8, 16 * sw, 16, juce::Justification::centredLeft);
            g.setColour(mute); g.setFont(mock::font(mock::fs(9.0f))); g.drawText("dBu = 20 - gain", x0 + 4 + int(textWidth(hf, "INPUT GAIN 1-16")) + 10, lvlR.getY() + 9, 90, 14, juce::Justification::centredLeft, false);
            g.drawText("dBu, double-click resets", mid, lvlR.getY() + 9, 16 * sw - 6, 14, juce::Justification::centredRight, false);
            g.setColour(mock::tc(0xff4a4e57)); g.fillRect(float(mid) - 1.0f, float(lvlR.getY() + 30), 1.0f, float(lvlR.getHeight() - 60));
            if (metersTgl.getToggleState() && session.state().metersKnown) {   // the unit's own meters
                const float top = float(lvlR.getY() + 40), h = float(lvlR.getHeight() - 80);
                for (int i = 0; i < 32; ++i) {
                    const float x = float(x0 + i * sw + 1), f = wm::pulse16::meterFraction(session.state().meters[i]);
                    g.setColour(mock::tc(0xff1f2125)); g.fillRect(x, top, 3.0f, h);
                    g.setColour(f > 0.98f ? mock::tc(0xffff4060) : i < 16 ? col::teal : col::orange); g.fillRect(x, top + h * (1.0f - f), 3.0f, h * f);
                }
                g.setColour(mute); g.setFont(mock::font(mock::fs(8.0f))); for (int k : {0, 16}) { g.drawText("0", x0 + k * sw + 1, int(top) - 10, 14, 9, juce::Justification::centredLeft, false); g.drawText("-60", x0 + k * sw + 1, int(top + h), 18, 9, juce::Justification::centredLeft, false); }
            }
            g.setColour(mute); g.setFont(mock::font(mock::fs(9.0f)));
            for (int i = 0; i < 32; ++i) g.drawText(juce::String(i % 16 + 1), x0 + i * sw, lvlR.getBottom() - 16, sw, 12, juce::Justification::centred);
        }
        // routing grid: 14 output blocks (rows) by 14 input blocks (columns, headers rotated). A row takes exactly one source.
        drawCard(g, routeR, "Routing - rows are outputs, columns are inputs - one source per row");
        const int lw = kLabW, hh = kHeadH, cw = cellW(), rh = kRowH;
        for (int c = 0; c < 14; ++c) {
            g.setColour(c < 6 ? ink : mute); g.setFont(mock::font(mock::fs(8.5f)));
            g.saveState(); g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, 0, 0).translated(float(routeR.getX() + lw + c * cw + cw / 2 + 4), float(routeR.getY() + 28 + hh - 2)));
            g.drawText(wm::pulse16::kInputBlockNames[c], 0, -6, hh - 4, 12, juce::Justification::centredLeft, false); g.restoreState();
        }
        for (int r = 0; r < 14; ++r) {
            int y = routeR.getY() + 28 + hh + r * rh;
            g.setColour(r < 6 ? ink : mute); g.setFont(mock::font(mock::fs(9.5f))); g.drawText(wm::pulse16::kOutputBlockNames[r], routeR.getX() + 12, y, lw - 12, rh, juce::Justification::centredLeft);
            for (int c = 0; c < 14; ++c) {
                auto cell = juce::Rectangle<int>(routeR.getX() + lw + c * cw, y, cw, rh).reduced(2);
                bool lit = session.haveState() && session.state().routeCol[r] == c;
                g.setColour(lit ? col::teal : mock::tc(0xff1f2125)); g.fillRoundedRectangle(cell.toFloat(), 3);
            }
        }
        g.setColour(mute); g.setFont(mock::font(mock::fs(9.5f))); g.drawText("Click a square: that output block takes that input block. Rows 14 to 21 exist in the unit's state (probably Dante) and are not shown.", routeR.getX() + 12, routeR.getBottom() - 28, routeR.getWidth() - 24, 26, juce::Justification::topLeft, true);
        drawCard(g, presetR, "Presets - stored in the Pulse"); drawCard(g, unitR, "Unit settings"); drawCard(g, backR, "Backup and restore");
        { int bw = (presetR.getWidth() - 22) / 6; for (int i = 0; i < 6; ++i) { auto c = juce::Rectangle<int>(presetR.getX() + 11 + i * bw, presetR.getY() + 28, bw - 6, 64);
            g.setColour(mock::tc(0xff2b2e34)); g.fillRoundedRectangle(c.toFloat(), 6.0f); g.setColour(col::line); g.drawRoundedRectangle(c.toFloat().reduced(0.5f), 6.0f, 1.0f);
            if (session.state().settingsKnown && session.state().activePreset == i + 1) { g.setColour(col::teal); g.drawRoundedRectangle(c.toFloat().reduced(0.5f), 6.0f, 1.5f); }
            g.setColour(ink); g.setFont(mock::font(mock::fs(16.0f), juce::Font::bold)); g.drawText(juce::String(i + 1), c.getX(), c.getY() + 3, c.getWidth(), 22, juce::Justification::centred, false); } }
        g.setColour(mute); g.setFont(mock::font(mock::fs(9.5f))); g.drawFittedText("Save overwrites the slot and asks you to confirm. Load offers everything or one part. Headphone volume is not part of a preset.", presetR.getX() + 11, presetR.getY() + 96, presetR.getWidth() - 22, 24, juce::Justification::topLeft, 2, 1.0f);
        g.drawText("DISPLAY BRIGHTNESS", unitR.getX() + 11, unitR.getY() + 24, 140, 12, juce::Justification::centredLeft, false);
        g.drawText(optNote, unitR.getX() + 11, unitR.getBottom() - 20, unitR.getWidth() - 22, 14, juce::Justification::centredLeft, true);
        for (int k = 0; k < optBox.size(); ++k) { auto o = optRect(k); g.drawText(wm::pulse16::optionList()[size_t(k)].name, o.withHeight(12), juce::Justification::centredLeft, false); }
        // SysEx log bar
        g.setColour(mock::tc(0xff34373e)); g.fillRoundedRectangle(logR.toFloat(), 8.0f); g.setColour(col::line); g.drawRoundedRectangle(logR.toFloat().reduced(0.5f), 8.0f, 1.0f);
    }
    void resized() override {
        auto r = getLocalBounds();
        const int W = r.getWidth(); int y = 0;
        // Everything fits the page height (847): no scrollbar. The log and the backup text open as a pane over the lower cards.
        conn = {0, y, W, 82}; infoR = {2, 87, W - 4, 16};
        clockR = {0, 108, int(W * 0.55f) - 4, 106}; hpR = {clockR.getRight() + 8, 108, W - clockR.getRight() - 8, 106};
        lvlR = {0, 220, W, 194}; y = 420;
        logR = {0, juce::jmax(kPageH, r.getHeight()) - 36, W, 36}; const int low = logR.getY() - 6 - y;
        routeR = {0, y, 530, low}; int rx = routeR.getRight() + 8, rw = W - rx;
        presetR = {rx, y, rw, 122}; unitR = {rx, y + 128, rw, 184}; backR = {rx, y + 318, rw, low - 318};
        pane.setBounds(0, y, W, low); pane.setVisible(logOpen || textOpen); if (pane.isVisible()) pane.toFront(false);
        backupText.setVisible(textOpen); backupText.setBounds(pane.getLocalBounds().reduced(12).withTrimmedTop(24));

        { auto c = juce::Rectangle<int>(conn.getRight() - 12 - 90 - 8 - 70, conn.getY() + 8, 160, 24); connectB.setBounds(c.removeFromLeft(70)); c.removeFromLeft(8); unplugB.setBounds(c); }
        inBox.setBounds(conn.getX() + 62, conn.getY() + 48, 180, 24); outBox.setBounds(conn.getX() + 312, conn.getY() + 48, 180, 24);
        findB.setBounds(conn.getX() + 504, conn.getY() + 48, 90, 24); backupB.setBounds(juce::Rectangle<int>(0, 0, 0, 0)); restoreB.setBounds(juce::Rectangle<int>(0, 0, 0, 0));
        statusLab.setBounds(conn.getX() + 604, conn.getY() + 44, conn.getWidth() - 616, 32);
        inLab.setBounds({}); outLab.setBounds({});
        for (int i = 0; i < 3; ++i) ckB[i].setBounds(clockR.getX() + 12 + i * 64, clockR.getY() + 40, 62, 26);
        rateBox.setBounds(clockR.getX() + 216, clockR.getY() + 40, 110, 26); resendRateB.setBounds(clockR.getX() + 334, clockR.getY() + 40, 84, 26); clockLab.setBounds({}); rateLab.setBounds({}); clockHint.setBounds({});
        hpSrc.setBounds(hpR.getX() + 12, hpR.getY() + 40, 130, 24); hpCh.setBounds(hpR.getX() + 150, hpR.getY() + 40, 90, 24); hpMono.setBounds(hpR.getX() + 252, hpR.getY() + 40, 70, 24);
        hpVol.setBounds(hpR.getX() + 12, hpR.getY() + 74, hpR.getWidth() - 24, 24); hpLab.setBounds({}); hpSrcLab.setBounds({}); hpChLab.setBounds({});

        auto l = lvlR.reduced(8, 0).withTrimmedTop(32).withTrimmedBottom(16); int sw = l.getWidth() / 32;
        for (int i = 0; i < 16; ++i) inGain[size_t(i)].setBounds(l.getX() + i * sw, l.getY(), sw, l.getHeight());
        for (int i = 0; i < 16; ++i) outLvl[size_t(i)].setBounds(l.getX() + (16 + i) * sw, l.getY(), sw, l.getHeight());
        { const int right = l.getX() + 16 * sw - 6; allPlus20.setBounds(right - 62, lvlR.getY() + 6, 62, 20); linkPairs.setBounds(right - 62 - 90, lvlR.getY() + 6, 86, 20); }

        { int bw = (presetR.getWidth() - 22) / 6; for (int i = 0; i < 6; ++i) { auto c = juce::Rectangle<int>(presetR.getX() + 11 + i * bw, presetR.getY() + 28, bw - 6, 64); auto row = c.removeFromBottom(38).reduced(4, 0);
            loadB[size_t(i)].setBounds(row.removeFromTop(18)); saveB[size_t(i)].setBounds(row.withTrimmedTop(2)); } }
        brLab.setBounds({}); bright.setBounds(unitR.getX() + 11, unitR.getY() + 36, unitR.getWidth() - 22, 20); keyClick.setBounds(unitR.getX() + 11, unitR.getY() + 58, 100, 20); metersTgl.setBounds(unitR.getX() + 120, unitR.getY() + 58, unitR.getWidth() - 130, 20); unitNote.setBounds({}); for (int k = 0; k < optBox.size(); ++k) optBox[k]->setBounds(optRect(k).withTrimmedTop(12));
        auto brow = backR.reduced(11, 0).withTrimmedTop(28).withHeight(24);
        int bx = brow.getX(); for (auto* b : {&backupNowB, &textB, &copyBackB, &restoreTxtB, &backupB, &restoreB}) { int w = b == &backupNowB ? 80 : b == &textB ? 40 : b == &copyBackB ? 44 : b == &restoreTxtB ? 58 : 80; b->setBounds(bx, brow.getY(), w, 24); bx += w + 5; }
        logToggle.setBounds(logR.getX() + 10, logR.getY() + 5, 96, 26); pollsTgl.setBounds(logR.getRight() - 360, logR.getY() + 5, 150, 26); logClear.setBounds(logR.getRight() - 190, logR.getY() + 5, 60, 26); logCopy.setBounds(logR.getRight() - 124, logR.getY() + 5, 60, 26);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (idR.contains(e.getPosition()) && session.connected()) { showId = !showId; repaint(idR); return; }
        if (!session.haveState()) return;
        const int lw = kLabW, hh = kHeadH, cw = cellW(), rh = kRowH;
        auto p = e.getPosition(); int c = (p.x - routeR.getX() - lw) / cw, r = (p.y - routeR.getY() - 28 - hh) / rh;
        if (p.x < routeR.getX() + lw || p.y < routeR.getY() + 28 + hh || c < 0 || c > 13 || r < 0 || r > 13) return;
        session.setRoute(r, c); repaint(routeR);
    }
    static constexpr int kPageH = 847; int neededHeight() const { return kPageH; }

private:
    struct Pane : juce::Component { std::function<void(juce::Graphics&)> onPaint; void paint(juce::Graphics& g) override { if (onPaint) onPaint(g); } };
    void showPane(bool log, bool text) {
        logOpen = log; textOpen = text; logToggle.setButtonText(juce::String(juce::CharPointer_UTF8(log ? "\xE2\x96\xBE SysEx log" : "\xE2\x96\xB8 SysEx log"))); resized(); pane.repaint(); repaint(); }
    Pane pane; juce::TextButton textB; bool textOpen = false, showId = false; juce::Rectangle<int> idR;
    juce::Rectangle<int> optRect(int k) const { const int w = (unitR.getWidth() - 22 - 12) / 3; return {unitR.getX() + 11 + (k % 3) * (w + 6), unitR.getY() + 82 + (k / 3) * 40, w, 36}; }
    bool partLoad = false; juce::OwnedArray<juce::ComboBox> optBox; juce::String optNote = "Read from the unit on connect.";
    static constexpr int kLabW = 110, kHeadH = 84, kRowH = 17;
    int cellW() const { return juce::jmax(20, (routeR.getWidth() - kLabW - 12) / 14); }
    void syncClockButtons() { for (int i = 0; i < 3; ++i) ckB[i].setToggleState(clockBox.getSelectedId() == i + 1, juce::dontSendNotification); clockHintTxt = "Pulse on Master: set the audio interface to follow its ADAT input. Never set both to follow each other. With nothing feeding ADAT or BNC the Pulse shows no lock."; repaint(); }
    void logSysEx(const char* dir, const wm::pulse16::Bytes& m) {
        const bool poll = m.size() == 46 && m.size() > 9 && m[9] == 0x04;
        if (poll && !pollsTgl.getToggleState()) return;
        juce::String t = juce::Time::getCurrentTime().formatted("%H:%M:%S") + " " + dir + " "; for (size_t i = 0; i < m.size() && i < 40; ++i) if (!showId && i >= 4 && i < 9 && m.size() > 9) t << "-- "; else t << juce::String::toHexString(int(m[i])).paddedLeft('0', 2).toUpperCase() << " "; if (m.size() > 40) t << "...";
        logLines.add(t); while (logLines.size() > 400) logLines.remove(0); if (logOpen) pane.repaint();
    }
    static constexpr const char* rateNames[9] = {"32 kHz", "44.1 kHz", "48 kHz", "64 kHz", "88.2 kHz", "96 kHz", "128 kHz", "176.4 kHz", "192 kHz"};

    void refreshPorts() {
        inBox.clear(juce::dontSendNotification); outBox.clear(juce::dontSendNotification); ins = juce::MidiInput::getAvailableDevices(); outs = juce::MidiOutput::getAvailableDevices();
        for (int i = 0; i < ins.size(); ++i) inBox.addItem(ins[i].name, i + 1);
        for (int i = 0; i < outs.size(); ++i) outBox.addItem(outs[i].name, i + 1);
        for (int i = 0; i < ins.size(); ++i) if (ins[i].name.containsIgnoreCase("UM-ONE")) inBox.setSelectedId(i + 1, juce::dontSendNotification);
        for (int i = 0; i < outs.size(); ++i) if (outs[i].name.containsIgnoreCase("UM-ONE")) outBox.setSelectedId(i + 1, juce::dontSendNotification);
    }
    bool openSelected() {
        int i = inBox.getSelectedId() - 1, o = outBox.getSelectedId() - 1;
        return i >= 0 && o >= 0 && link.open(ins[i].identifier, outs[o].identifier);
    }
    void connect() {
        if (!openSelected()) { statusLab.setText("Pick a MIDI in and out port", juce::dontSendNotification); return; }
        statusLab.setText("Waiting for the Pulse...", juce::dontSendNotification);
        session.connect(juce::Time::getMillisecondCounter()); startTimerHz(10);
    }
    // 10 Hz: runs the session clock (meter polling is also the keep-alive) and reports connection loss.
    void timerCallback() override {
        session.tick(juce::Time::getMillisecondCounter());
        switch (session.status()) {
            case wm::pulse16::Status::NoAnswer:
                link.close(); setControlsEnabled(false); stopTimer();
                statusLab.setText("No answer. Check the cables (MIDI in and out may be swapped) and that RemoteFish is closed.", juce::dontSendNotification); break;
            case wm::pulse16::Status::Lost:
                if (controlsOn) { setControlsEnabled(false); statusLab.setText("Connection lost. Press Connect to try again.", juce::dontSendNotification); } break;
            case wm::pulse16::Status::Connected:
                if (!controlsOn && session.haveState()) { setControlsEnabled(true); statusLab.setText(connectedText(), juce::dontSendNotification); }
                else if (controlsOn && statusLab.getText().startsWith("Connection lost")) statusLab.setText(connectedText(), juce::dontSendNotification);
                break;
            default: break;
        }
    }
    // Find: try each in/out pair with the same device name first, then wait for the probe answer.
    void findPulse() {
        refreshPorts(); scanList.clear();
        for (int i = 0; i < ins.size(); ++i) for (int o = 0; o < outs.size(); ++o) if (ins[i].name == outs[o].name) scanList.push_back({i, o});
        if (scanList.empty()) { statusLab.setText("No matching MIDI in/out pair found", juce::dontSendNotification); return; }
        scanIdx = 0; scanNext();
    }
    void scanNext() {
        if (scanIdx >= int(scanList.size())) { statusLab.setText("No Pulse answered", juce::dontSendNotification); link.close(); return; }
        auto [i, o] = scanList[size_t(scanIdx)];
        statusLab.setText("Trying " + ins[i].name + "...", juce::dontSendNotification);
        if (!link.open(ins[i].identifier, outs[o].identifier)) { ++scanIdx; scanNext(); return; }
        session.connect(juce::Time::getMillisecondCounter());
        juce::Timer::callAfterDelay(500, [safe = juce::Component::SafePointer<PulseView>(this), idx = scanIdx] {
            if (safe == nullptr || safe->scanIdx != idx) return;
            if (safe->session.connected()) { auto [ii, oo] = safe->scanList[size_t(idx)]; safe->inBox.setSelectedId(ii + 1, juce::dontSendNotification); safe->outBox.setSelectedId(oo + 1, juce::dontSendNotification);
                safe->scanIdx = 1 << 20; safe->startTimerHz(10); }
            else { ++safe->scanIdx; safe->scanNext(); }
        });
    }
    void sendHpChannel() {
        int pair = hpCh.getSelectedId() - 1; if (pair < 0) return;
        if (hpMono.getToggleState()) session.sendHeadphoneMono(pair * 2 + 1); else session.sendHeadphoneStereo(pair * 2 + 1);
    }
    void loadMenu(int n) {
        juce::PopupMenu m; m.addItem(7, "Load everything"); m.addSeparator(); m.addItem(1, "Only the input gains"); m.addItem(2, "Only the output levels"); m.addItem(4, "Only the routing");
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&loadB[size_t(n - 1)]), [this, n, safe = juce::Component::SafePointer<PulseView>(this)](int r) {
            if (!safe || r <= 0) return;
            partLoad = r != 7; if (r == 7) session.loadPresetSlot(n); else session.loadPresetPart(n, r);
            statusLab.setText("Loading preset " + juce::String(n) + "...", juce::dontSendNotification); });
    }
    static juce::String hz(int v) { return v >= 1 && v <= 9 ? juce::String(rateNames[v - 1]) : juce::String("no signal"); }
    void confirmSave(int n) {
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle("Save preset " + juce::String(n))
            .withMessage("This overwrites preset " + juce::String(n) + " stored in the Pulse with its current settings.").withButton("Save").withButton("Cancel").withAssociatedComponent(this),
            [this, n](int result) { if (result == 1) session.savePresetSlot(n); });
    }
    juce::String connectedText() const { return "Connected"; }
    void backupToFile() {
        chooser = std::make_unique<juce::FileChooser>("Save Pulse 16 backup", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("pulse16-backup.txt"), "*.txt");
        dialogOpen() = true; chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& fc) { dialogOpen() = false;
            auto f = fc.getResult(); if (f == juce::File()) return;
            statusLab.setText(f.replaceWithText(wm::pulse16::toText(session.state())) ? "Backup saved: " + f.getFileName() : "Could not write " + f.getFileName(), juce::dontSendNotification);
        });
    }
    void restoreFromFile() {
        chooser = std::make_unique<juce::FileChooser>("Restore Pulse 16 backup", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.txt");
        dialogOpen() = true; chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) { dialogOpen() = false;
            auto f = fc.getResult(); if (!f.existsAsFile()) return;
            wm::pulse16::Pulse16State b;
            if (!wm::pulse16::fromText(f.loadFileAsString().toStdString(), b)) { statusLab.setText("Not a valid Pulse 16 backup file", juce::dontSendNotification); return; }
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle("Restore backup")
                .withMessage("This sends the saved gains, levels, routing, clock, sample rate and headphone settings to the Pulse.").withButton("Restore").withButton("Cancel").withAssociatedComponent(this),
                [this, b](int result) { if (result == 1) { int n = session.applyState(b); statusLab.setText("Restored (" + juce::String(n) + " settings sent)", juce::dontSendNotification); refreshFromState(); } });
        });
    }
    void setControlsEnabled(bool on) {
        controlsOn = on;
        for (juce::Component* c : std::initializer_list<juce::Component*>{&clockBox, &rateBox, &resendRateB, &hpVol, &hpSrc, &hpCh, &hpMono, &bright, &keyClick, &metersTgl, &backupB}) c->setEnabled(on);
        restoreB.setEnabled(on);
        for (auto* c : optBox) c->setEnabled(on);
        for (auto& s : inGain) s.setEnabled(on);
        allPlus20.setEnabled(on);
        for (auto& s : outLvl) s.setEnabled(on);
        for (auto& b : loadB) b.setEnabled(on);
        for (auto& b : saveB) b.setEnabled(on);
    }
    void refreshFromState() {
        const auto& st = session.state(); guard = true; syncClockButtons();
        if (st.settingsKnown) {
            for (int k = 0; k < optBox.size(); ++k) optBox[k]->setSelectedId(st.opt[wm::pulse16::optionList()[size_t(k)].id] + 1, juce::dontSendNotification);
            if (st.opt[wm::pulse16::kOptBrightness] >= 0) bright.setValue(15 - st.opt[wm::pulse16::kOptBrightness], juce::dontSendNotification);
            if (st.opt[wm::pulse16::kOptKeyClick] >= 0) keyClick.setToggleState(st.opt[wm::pulse16::kOptKeyClick] != 0, juce::dontSendNotification);
        }
        if (st.statusKnown) {
            static const char* src[9] = {"BNC", "MADI 1", "MADI 2", "ADAT 1", "ADAT 2", "ADAT 3", "ADAT 4", "Dante", "own clock"};
            infoText = "Firmware " + juce::String(st.fwMain) + "." + juce::String(st.fwSub).paddedLeft('0', 2) + ".  " + (st.locked ? "Locked" : "NOT LOCKED") + ", running at " + (st.running ? hz(st.running) : juce::String("(settling)")) + ".  Measured by the unit:";
            for (int i : {0, 3, 4, 5, 6, 8}) infoText << (i ? ",  " : "  ") << src[i] << " " << hz(st.measured[i]);
        }
        if (partLoad && session.haveState() && session.partResult() > 0) { partLoad = false; statusLab.setText(session.partResult() == 1 ? "Loaded that part of the preset" : "The preset changed more than that; the rest was put back", juce::dontSendNotification); }
        if (session.optionResultId() >= 0) {
            juce::String n; for (auto& o : wm::pulse16::optionList()) if (o.id == session.optionResultId()) n = o.name;
            const int res = session.optionResult(); optNote = n + (res == 1 ? ": changed, the unit confirms it." : res == 2 ? ": the unit kept its old value." : res == 3 ? ": moved the sample rate instead; the rate was put back." : ": waiting for the unit...");
        }
        if (st.clockKnown) clockBox.setSelectedId(int(st.clock) + 1, juce::dontSendNotification);
        if (st.rateKnown) rateBox.setSelectedId(int(st.rate) + 1, juce::dontSendNotification);
        if (st.settingsKnown) {
            hpVol.setValue(st.hpVolumeVv, juce::dontSendNotification); hpSrc.setSelectedId(st.hpSource + 1, juce::dontSendNotification);
            int first = 1; bool stereo = true;
            if (wm::pulse16::decodeHeadphoneChannel(uint8_t(st.hpChannelCode), first, stereo)) { hpCh.setSelectedId((first - 1) / 2 + 1, juce::dontSendNotification); hpMono.setToggleState(!stereo, juce::dontSendNotification); }
        }
        if (session.haveState()) {
            for (int i = 0; i < 16; ++i) { inGain[size_t(i)].setValue(st.inputGainDb[i], juce::dontSendNotification); outLvl[size_t(i)].setValue(wm::pulse16::outputLevelToDbu(st.outputLevelDb[i]), juce::dontSendNotification); }
        }
        guard = false; repaint();
    }

    PulseLink link; wm::pulse16::Session session;
    juce::Array<juce::MidiDeviceInfo> ins, outs; std::vector<std::pair<int, int>> scanList; int scanIdx = 0; bool guard = false, controlsOn = false;
    juce::Rectangle<int> conn, clockR, hpR, lvlR, routeR, presetR, unitR, backR, logR, infoR; bool logOpen = false; juce::StringArray logLines; juce::String clockHintTxt, infoText = "Nothing is sent until you change a control. The page shows what the unit reported on connect; the unit's own screen can disagree with what it is really running.";
    juce::TextButton unplugB, ckB[3], backupNowB, copyBackB, restoreTxtB, logToggle, logClear, logCopy; juce::TextEditor backupText; juce::ToggleButton pollsTgl;
    juce::Label unitNote, inLab, outLab, statusLab, clockLab, rateLab, clockHint, hpLab, hpSrcLab, hpChLab, brLab;
    juce::ComboBox inBox, outBox, clockBox, rateBox, hpSrc, hpCh;
    juce::TextButton findB, connectB, resendRateB, backupB, restoreB; juce::ToggleButton metersTgl; std::unique_ptr<juce::FileChooser> chooser; std::array<juce::TextButton, 6> loadB, saveB;
    juce::Slider hpVol, bright; juce::ToggleButton hpMono, keyClick; std::array<juce::Slider, 16> inGain, outLvl; juce::ToggleButton linkPairs; juce::TextButton allPlus20;
};

}  // namespace wmui
