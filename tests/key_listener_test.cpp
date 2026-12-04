// Key map parsing and the key listener (events delivered through a pipe, like a real input device would).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <fcntl.h>
#include <linux/input.h>
#include "../src/app/KeyListener.h"
using namespace wmkeys;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

static void sendKey(int fd, int code, int value) {
    struct input_event e; std::memset(&e, 0, sizeof e); e.type = EV_KEY; e.code = static_cast<unsigned short>(code); e.value = value;
    CHECK(::write(fd, &e, sizeof e) == ssize_t(sizeof e));
    struct input_event s; std::memset(&s, 0, sizeof s); s.type = EV_SYN; CHECK(::write(fd, &s, sizeof s) == ssize_t(sizeof s));
}

int main() {
    CHECK(keyCodeFromName("KEY_VOLUMEUP") == KEY_VOLUMEUP && keyCodeFromName("volumedown") == KEY_VOLUMEDOWN && keyCodeFromName("MUTE") == KEY_MUTE);
    CHECK(keyCodeFromName("F1") == KEY_F1 && keyCodeFromName("f10") == KEY_F10 && keyCodeFromName("F11") == KEY_F11 && keyCodeFromName("KEY_F12") == KEY_F12);
    CHECK(keyCodeFromName("PLAYPAUSE") == KEY_PLAYPAUSE && keyCodeFromName("nextsong") == KEY_NEXTSONG && keyCodeFromName("previoussong") == KEY_PREVIOUSSONG);
    CHECK(keyCodeFromName("115") == 115 && keyCodeFromName("0") == -1 && keyCodeFromName("99999") == -1 && keyCodeFromName("nonsense") == -1 && keyCodeFromName("") == -1);
    std::vector<std::string> err;
    KeyMap m = parseKeyMap("# my keys\nKEY_VOLUMEUP = vol+ 1\nvolumedown = vol- 1\nF5 = link   # compare\n\nmute=dim\nF6 = explode\nbogus = mute\nno equals sign\n", &err);
    CHECK(m.byCode.size() == 4 && m.byCode[KEY_VOLUMEUP] == "vol+ 1" && m.byCode[KEY_VOLUMEDOWN] == "vol- 1" && m.byCode[KEY_F5] == "link" && m.byCode[KEY_MUTE] == "dim");
    CHECK(err.size() == 3);   // unknown command, unknown key, no equals sign
    CHECK(defaultKeyMap().byCode.size() == 3 && defaultKeyMap().byCode.at(KEY_VOLUMEUP) == "vol+");
    // event to command: presses count, releases do not, unmapped keys do not; only volume repeats
    CHECK(commandForKey(m, EV_KEY, KEY_VOLUMEUP, 1) == "vol+ 1" && commandForKey(m, EV_KEY, KEY_VOLUMEUP, 2) == "vol+ 1" && commandForKey(m, EV_KEY, KEY_VOLUMEUP, 0).empty());
    CHECK(commandForKey(m, EV_KEY, KEY_F5, 1) == "link" && commandForKey(m, EV_KEY, KEY_F5, 2).empty() && commandForKey(m, EV_KEY, KEY_A, 1).empty() && commandForKey(m, EV_SYN, KEY_VOLUMEUP, 1).empty());
    // listener over a pipe
    int p[2]; CHECK(::pipe(p) == 0); ::fcntl(p[0], F_SETFL, O_NONBLOCK);
    KeyListener l(m); CHECK(l.addFd(p[0]) && l.deviceCount() == 1 && !l.addFd(-1));
    CHECK(l.poll().empty());
    sendKey(p[1], KEY_A, 1); sendKey(p[1], KEY_A, 0); sendKey(p[1], KEY_VOLUMEUP, 1); sendKey(p[1], KEY_VOLUMEUP, 2); sendKey(p[1], KEY_VOLUMEUP, 0); sendKey(p[1], KEY_F5, 1); sendKey(p[1], KEY_F5, 0);
    auto c = l.poll(); CHECK(c.size() == 3 && c[0] == "vol+ 1" && c[1] == "vol+ 1" && c[2] == "link");
    ::close(p[1]);   // the device goes away: it is dropped without a crash
    CHECK(l.poll().empty() && l.deviceCount() == 0);
    // two devices: when one goes away the other keeps working and delivers each key once
    { int a[2], b[2]; CHECK(::pipe(a) == 0 && ::pipe(b) == 0); ::fcntl(a[0], F_SETFL, O_NONBLOCK); ::fcntl(b[0], F_SETFL, O_NONBLOCK);
      KeyListener two(m); two.addFd(a[0]); two.addFd(b[0]); ::close(a[1]); CHECK(two.poll().empty() && two.deviceCount() == 1);
      (void)two.openDevices(); sendKey(b[1], KEY_F5, 1); auto r = two.poll(); CHECK(r.size() == 1 && r[0] == "link"); ::close(b[1]); }
    // modifiers: Shift = fine step for plain vol+/vol-, Ctrl or Alt = left to the desktop (also across two devices)
    { KeyMap d = defaultKeyMap(); Mods md;
      CHECK(md.track(EV_KEY, KEY_LEFTSHIFT, 1) && md.shift() && commandForKey(d, EV_KEY, KEY_VOLUMEUP, 1, md) == "vol+ fine" && commandForKey(d, EV_KEY, KEY_MUTE, 1, md) == "mute");
      CHECK(commandForKey(m, EV_KEY, KEY_VOLUMEUP, 1, md) == "vol+ 1");   // a step from the key map stays
      md.track(EV_KEY, KEY_LEFTSHIFT, 0); md.track(EV_KEY, KEY_RIGHTCTRL, 1); CHECK(!md.shift() && commandForKey(d, EV_KEY, KEY_VOLUMEDOWN, 1, md).empty());
      md.track(EV_KEY, KEY_RIGHTCTRL, 0); md.track(EV_KEY, KEY_LEFTALT, 2); CHECK(commandForKey(d, EV_KEY, KEY_VOLUMEDOWN, 1, md).empty());
      md.track(EV_KEY, KEY_LEFTALT, 0); CHECK(commandForKey(d, EV_KEY, KEY_VOLUMEDOWN, 1, md) == "vol-" && !md.track(EV_KEY, KEY_A, 1) && !md.track(EV_SYN, KEY_LEFTSHIFT, 1));
      int a[2], b[2]; CHECK(::pipe(a) == 0 && ::pipe(b) == 0); ::fcntl(a[0], F_SETFL, O_NONBLOCK); ::fcntl(b[0], F_SETFL, O_NONBLOCK);
      KeyListener two(d); two.addFd(a[0]); two.addFd(b[0]);
      sendKey(a[1], KEY_LEFTSHIFT, 1); sendKey(b[1], KEY_VOLUMEUP, 1); sendKey(b[1], KEY_VOLUMEUP, 0); auto r = two.poll(); CHECK(r.size() == 1 && r[0] == "vol+ fine");
      sendKey(a[1], KEY_LEFTSHIFT, 0); sendKey(a[1], KEY_LEFTCTRL, 1); sendKey(b[1], KEY_VOLUMEUP, 1); r = two.poll(); CHECK(r.empty());
      ::close(a[1]); r = two.poll(); sendKey(b[1], KEY_VOLUMEUP, 1); r = two.poll(); CHECK(r.size() == 1 && r[0] == "vol+");   // Ctrl was on the removed keyboard: forgotten
      ::close(b[1]);
      wm::mixer::ParsedMonitorCmd pc; CHECK(wm::mixer::parseMonitorCmd("vol+ fine", pc) && pc.step == wm::mixer::ParsedMonitorCmd::Fine && pc.cmd == wm::mixer::MonitorCmd::VolumeUp); }
    // commands from the listener are valid monitor commands
    for (const auto& kv : m.byCode) { wm::mixer::ParsedMonitorCmd pc; CHECK(wm::mixer::parseMonitorCmd(kv.second, pc)); }
    // no keyboards in this environment: opening devices must be harmless
    { KeyListener none(defaultKeyMap()); (void)none.openDevices(); (void)none.poll(); }
    std::printf("key listener: passed\n");
    return 0;
}
