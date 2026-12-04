// Key listener: turns chosen keys into monitor commands (see MonitorControl.h), for example the volume keys of a keyboard.
// It reads Linux input events directly (/dev/input/event*), so it works in the desktop session and in Steam Gaming Mode alike. Keys that are
// not in the key map are ignored. Linux only; on other systems it does nothing. No JUCE.
// The key map is a text file, one rule per line:   KEY_VOLUMEUP = vol+ 1      F5 = link      # comment
// A key is a KEY_ name from linux/input-event-codes.h (the KEY_ prefix may be left out), F1 to F12, or a number. The command is a line
// for parseMonitorCmd. Holding a volume key repeats it; every other command runs once per press. Shift + volume key = fine step; Ctrl or Alt +
// a mapped key is left to the desktop.
#pragma once
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <set>
#include <string>
#include <vector>
#include "../mixer/MonitorControl.h"
#ifdef __linux__
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace wmkeys {

struct KeyMap { std::map<int, std::string> byCode; };

// Key code for a name such as "KEY_VOLUMEUP", "volumeup", "F5" or "115". Returns -1 when unknown.
inline int keyCodeFromName(std::string n) {
    for (auto& c : n) c = char(std::toupper(static_cast<unsigned char>(c)));
    if (n.rfind("KEY_", 0) == 0) n = n.substr(4);
    if (n.empty()) return -1;
    if (std::isdigit(static_cast<unsigned char>(n[0]))) { char* e = nullptr; const long v = std::strtol(n.c_str(), &e, 10); return (*e == '\0' && v > 0 && v < 768) ? int(v) : -1; }
    static const std::map<std::string, int> t = {
        {"MUTE", 113}, {"VOLUMEDOWN", 114}, {"VOLUMEUP", 115}, {"NEXTSONG", 163}, {"PLAYPAUSE", 164}, {"PREVIOUSSONG", 165}, {"STOPCD", 166},
        {"BRIGHTNESSDOWN", 224}, {"BRIGHTNESSUP", 225}, {"MICMUTE", 248}, {"F1", 59}, {"F2", 60}, {"F3", 61}, {"F4", 62}, {"F5", 63}, {"F6", 64},
        {"F7", 65}, {"F8", 66}, {"F9", 67}, {"F10", 68}, {"F11", 87}, {"F12", 88}};
    auto it = t.find(n);
    return it == t.end() ? -1 : it->second;
}

// The map used when there is no key map file: the volume keys and mute of the keyboard.
inline KeyMap defaultKeyMap() { KeyMap m; m.byCode[115] = "vol+"; m.byCode[114] = "vol-"; m.byCode[113] = "mute"; return m; }

// Parses a key map. Bad lines are skipped and described in errors (when given). A command is checked with parseMonitorCmd.
inline KeyMap parseKeyMap(const std::string& text, std::vector<std::string>* errors = nullptr) {
    KeyMap m; size_t pos = 0; int lineNo = 0;
    while (pos <= text.size()) {
        size_t e = text.find('\n', pos); if (e == std::string::npos) e = text.size();
        std::string line = text.substr(pos, e - pos); pos = e + 1; ++lineNo;
        const size_t h = line.find('#'); if (h != std::string::npos) line.erase(h);
        auto trim = [](std::string s) { size_t a = 0, b = s.size(); while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a; while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b; return s.substr(a, b - a); };
        line = trim(line); if (line.empty()) continue;
        const size_t eq = line.find('=');
        auto bad = [&](const char* why) { if (errors) errors->push_back("line " + std::to_string(lineNo) + ": " + why); };
        if (eq == std::string::npos) { bad("expected KEY = command"); continue; }
        const int code = keyCodeFromName(trim(line.substr(0, eq)));
        if (code < 0) { bad("unknown key"); continue; }
        const std::string cmd = trim(line.substr(eq + 1)); wm::mixer::ParsedMonitorCmd pc;
        if (!wm::mixer::parseMonitorCmd(cmd, pc)) { bad("unknown command"); continue; }
        m.byCode[code] = cmd;
    }
    return m;
}

// Where the key map file lives: $XDG_CONFIG_HOME/whiskermix/keys.conf, else $HOME/.config/whiskermix/keys.conf ("" when neither is set).
inline std::string keyMapPath() {
    const char* x = std::getenv("XDG_CONFIG_HOME"); const char* h = std::getenv("HOME");
    if (x && *x) return std::string(x) + "/whiskermix/keys.conf";
    if (h && *h) return std::string(h) + "/.config/whiskermix/keys.conf";
    return "";
}
// The key map from the file, or the default map when there is no file.
inline KeyMap loadKeyMap(const std::string& path = keyMapPath(), std::vector<std::string>* errors = nullptr) {
    std::ifstream f(path);
    if (path.empty() || !f) return defaultKeyMap();
    std::stringstream ss; ss << f.rdbuf();
    return parseKeyMap(ss.str(), errors);
}

// Modifier keys held right now, over all keyboards (after totalmix-volume-control: Shift + volume key = fine step, Ctrl or Alt + volume key =
// the system's own volume).
struct Mods {
    bool shiftL = false, shiftR = false, ctrlL = false, ctrlR = false, altL = false, altR = false;
    bool shift() const { return shiftL || shiftR; }
    bool ctrlOrAlt() const { return ctrlL || ctrlR || altL || altR; }
    // Follows one event; returns true when it was a modifier key. Codes from linux/input-event-codes.h.
    bool track(int type, int code, int value) {
        if (type != 1) return false;
        bool* k = code == 42 ? &shiftL : code == 54 ? &shiftR : code == 29 ? &ctrlL : code == 97 ? &ctrlR : code == 56 ? &altL : code == 100 ? &altR : nullptr;
        if (!k) return false;
        *k = value != 0; return true;
    }
};
inline bool isModifierCode(int code) { return code == 42 || code == 54 || code == 29 || code == 97 || code == 56 || code == 100; }

// Turns one input event into a command line, or "" when the key is not mapped or the event does not count. value: 1 = pressed, 2 = held (repeat),
// 0 = released. Only volume commands repeat while the key is held. With Ctrl or Alt held a mapped key does nothing (the combination is left to
// the desktop); with Shift held "vol+" / "vol-" without a step become "vol+ fine" / "vol- fine".
inline std::string commandForKey(const KeyMap& m, int type, int code, int value, const Mods& mods = {}) {
    if (type != 1 /*EV_KEY*/ || (value != 1 && value != 2)) return "";
    auto it = m.byCode.find(code);
    if (it == m.byCode.end()) return "";
    if (value == 2 && it->second.rfind("vol", 0) != 0) return "";
    if (mods.ctrlOrAlt()) return "";
    if (mods.shift() && (it->second == "vol+" || it->second == "vol-")) return it->second + " fine";
    return it->second;
}

class KeyListener {
public:
    explicit KeyListener(KeyMap m = defaultKeyMap(), std::string nameFilter = "") : map_(std::move(m)), filter_(std::move(nameFilter)) {}
    ~KeyListener() { closeAll(); }
    KeyListener(const KeyListener&) = delete;
    KeyListener& operator=(const KeyListener&) = delete;
    void setMap(KeyMap m) { map_ = std::move(m); }
    const KeyMap& map() const { return map_; }

    // Adds an already open file descriptor that delivers struct input_event records (used by tests and by openDevices). Takes ownership.
    bool addFd(int fd) { if (fd < 0) return false; fds_.push_back(fd); paths_.push_back(""); return true; }
    int deviceCount() const { return int(fds_.size()); }
    int denied() const { return denied_; }   // devices that could not be opened for lack of permission

#ifdef __linux__
    // Opens the keyboards under /dev/input that are not open yet and can send at least one mapped key (and whose name contains the filter, if one
    // is set). Call again now and then: a keyboard that reconnects (Bluetooth) appears as a new device.
    int openDevices() {
        denied_ = 0; int added = 0;
        DIR* d = opendir("/dev/input"); if (!d) return 0;
        while (const dirent* e = readdir(d)) {
            if (std::strncmp(e->d_name, "event", 5) != 0) continue;
            const std::string path = std::string("/dev/input/") + e->d_name;
            if (known_.count(path)) continue;
            const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) { if (errno == EACCES || errno == EPERM) ++denied_; continue; }
            char name[256] = {0}; ::ioctl(fd, EVIOCGNAME(sizeof name), name);
            unsigned char keys[KEY_MAX / 8 + 1] = {0}; ::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
            bool any = false; for (const auto& kv : map_.byCode) if (kv.first < KEY_MAX && (keys[kv.first / 8] & (1 << (kv.first % 8)))) any = true;
            for (int mc : {42, 54, 29, 97, 56, 100}) if (keys[mc / 8] & (1 << (mc % 8))) any = true;   // keyboards with Shift, Ctrl, Alt: the modifiers
                                                                                                        // can come from another device than the volume keys
            const bool nameOk = filter_.empty() || std::string(name).find(filter_) != std::string::npos;
            if (!any || !nameOk) { ::close(fd); known_.insert(path); continue; }   // not a device we want; do not look again
            known_.insert(path); fds_.push_back(fd); paths_.push_back(path); ++added;
        }
        closedir(d);
        return added;
    }
    // Command lines for the keys pressed since the last call (at most 64).
    std::vector<std::string> poll() {
        std::vector<std::string> out;
        for (size_t i = 0; i < fds_.size();) {
            bool dead = false;
            for (int round = 0; round < 16 && out.size() < 64; ++round) {
                struct input_event ev[32];
                const ssize_t n = ::read(fds_[i], ev, sizeof ev);
                if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
                if (n <= 0) { dead = true; break; }   // device removed
                for (size_t k = 0; k < size_t(n) / sizeof(struct input_event) && out.size() < 64; ++k) {
                    if (mods_.track(ev[k].type, ev[k].code, ev[k].value)) continue;
                    const std::string c = commandForKey(map_, ev[k].type, ev[k].code, ev[k].value, mods_);
                    if (!c.empty()) out.push_back(c);
                }
            }
            if (dead) {   // a removed device can come back under the same path: forget only that path, the others stay open once
                mods_ = Mods{};   // a key held on the removed device would otherwise stay "held"
                ::close(fds_[i]); known_.erase(paths_[i]); fds_.erase(fds_.begin() + long(i)); paths_.erase(paths_.begin() + long(i));
                for (auto it = known_.begin(); it != known_.end();) { bool open = false; for (const auto& pth : paths_) open = open || pth == *it; if (!open) it = known_.erase(it); else ++it; }   // devices skipped earlier are looked at again too
            } else ++i;
        }
        return out;
    }
    void closeAll() { for (int fd : fds_) ::close(fd); fds_.clear(); paths_.clear(); known_.clear(); }
#else
    int openDevices() { return 0; }
    std::vector<std::string> poll() { return {}; }
    void closeAll() {}
#endif

private:
    KeyMap map_; Mods mods_; std::string filter_; std::vector<int> fds_; std::vector<std::string> paths_; int denied_ = 0;   // paths_[i] = device path of fds_[i] ("" for addFd)
#ifdef __linux__
    std::set<std::string> known_;
#endif
};

}  // namespace wmkeys
