// Text commands for the monitor outputs, one per line, as sent by tools/wm-monitor from keyboard shortcuts or other programs.
// Pure C++. Commands: next, prev, a, b, c, d, vol+ [dB], vol- [dB], mute, dim, link, recall, talkback, listenback, extin, mutefx. Case does not matter. Unknown lines are ignored.
#pragma once
#include <cctype>
#include <cstdlib>
#include <string>
#include "MixerModel.h"

namespace wm::mixer {

struct ParsedMonitorCmd { MonitorCmd cmd; float stepDb; };

// Returns true and fills out when the line is a command. The dB step (vol+ / vol-) defaults to 2 and must be between 0.1 and 12.
inline bool parseMonitorCmd(const std::string& line, ParsedMonitorCmd& out) {
    std::string w, arg;
    size_t i = 0;
    while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
    while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) w += char(std::tolower(static_cast<unsigned char>(line[i++])));
    while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
    while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) arg += line[i++];
    while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
    if (i != line.size()) return false;   // trailing words: not a command we know
    out.stepDb = 2.0f;
    if (w == "vol+" || w == "vol-") {
        if (!arg.empty()) {
            char* end = nullptr; const double d = std::strtod(arg.c_str(), &end);
            if (end == arg.c_str() || *end != '\0' || !(d >= 0.1 && d <= 12.0)) return false;
            out.stepDb = float(d);
        }
        out.cmd = w == "vol+" ? MonitorCmd::VolumeUp : MonitorCmd::VolumeDown; return true;
    }
    if (!arg.empty()) return false;
    if (w == "next") out.cmd = MonitorCmd::Next;
    else if (w == "prev") out.cmd = MonitorCmd::Prev;
    else if (w == "a") out.cmd = MonitorCmd::SelectA;
    else if (w == "b") out.cmd = MonitorCmd::SelectB;
    else if (w == "c") out.cmd = MonitorCmd::SelectC;
    else if (w == "d") out.cmd = MonitorCmd::SelectD;
    else if (w == "mute") out.cmd = MonitorCmd::MuteToggle;
    else if (w == "dim") out.cmd = MonitorCmd::DimToggle;
    else if (w == "link") out.cmd = MonitorCmd::LinkToggle;
    else if (w == "recall") out.cmd = MonitorCmd::Recall;
    else if (w == "talkback") out.cmd = MonitorCmd::TalkbackToggle;
    else if (w == "listenback") out.cmd = MonitorCmd::ListenbackToggle;
    else if (w == "extin") out.cmd = MonitorCmd::ExtInputToggle;
    else if (w == "mutefx") out.cmd = MonitorCmd::MuteFxToggle;
    else return false;
    return true;
}

}  // namespace wm::mixer
