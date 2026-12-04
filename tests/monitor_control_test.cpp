#include <cmath>
// Monitor text commands and the control pipe.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "../src/mixer/MonitorControl.h"
#include "../src/app/ControlFifo.h"
using namespace wm::mixer;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main() {
    ParsedMonitorCmd p;
    CHECK(parseMonitorCmd("vol+", p) && p.cmd == MonitorCmd::VolumeUp && p.stepDb == 2.0f);
    CHECK(p.step == ParsedMonitorCmd::Default && parseMonitorCmd("vol- FINE", p) && p.cmd == MonitorCmd::VolumeDown && p.step == ParsedMonitorCmd::Fine && p.stepDb == 1.0f);
    CHECK(parseMonitorCmd("vol+ 3", p) && p.step == ParsedMonitorCmd::Given && !parseMonitorCmd("mute fine", p) && !parseMonitorCmd("vol+ finer", p));
    // volume key steps: snap to whole steps like totalmix-volume-control's dB mode, stop at the cap, never lower a volume above the cap
    CHECK(volumeKeyStep(-13.3f, 2, true, true, 6) == -12.0f && volumeKeyStep(-13.3f, 2, false, true, 6) == -14.0f);
    CHECK(volumeKeyStep(-12.0f, 2, true, true, 6) == -10.0f && volumeKeyStep(-12.0f, 2, false, true, 6) == -14.0f && volumeKeyStep(-11.99999f, 2, true, true, 6) == -10.0f);
    CHECK(volumeKeyStep(-13.3f, 2, true, false, 6) == -11.3f && std::fabs(volumeKeyStep(-0.25f, 0.5f, true, true, 6) - 0.0f) < 1e-6f);
    CHECK(volumeKeyStep(-1.0f, 2, true, true, -6) == -1.0f && volumeKeyStep(-7.0f, 2, true, true, -6) == -6.0f && volumeKeyStep(-1.0f, 2, false, true, -6) == -2.0f);
    CHECK(volumeKeyStep(5.0f, 2, true, true, 6) == 6.0f && volumeKeyStep(-119.0f, 2, false, true, 6) == -120.0f && volumeKeyStep(-3.0f, 0, true, true, 6) == -3.0f);
    { State s; s.buses.resize(2); s.buses[0].controlRoom = s.buses[1].controlRoom = true; s.buses[0].crRole = 1; s.buses[1].crRole = 2; s.buses[0].link = s.buses[1].link = true;
      s.buses[0].volumeDb = -13.3f; s.buses[1].volumeDb = -23.3f; s.fn.monitorCapDb = -10.0f;
      CHECK(applyMonitorCmd(s, MonitorCmd::VolumeUp, 2.0f, true) && s.buses[0].volumeDb == -12.0f && std::fabs(s.buses[1].volumeDb + 22.0f) < 1e-4f);   // the linked one moves by the same 1.3 dB
      CHECK(applyMonitorCmd(s, MonitorCmd::VolumeUp, 2.0f, true) && s.buses[0].volumeDb == -10.0f && !applyMonitorCmd(s, MonitorCmd::VolumeUp, 2.0f, true)); }
    CHECK(parseMonitorCmd("  VOL- 0.5 ", p) && p.cmd == MonitorCmd::VolumeDown && p.stepDb == 0.5f);
    CHECK(parseMonitorCmd("vol+ 12", p) && p.stepDb == 12.0f);
    CHECK(!parseMonitorCmd("vol+ 0", p) && !parseMonitorCmd("vol+ 13", p) && !parseMonitorCmd("vol+ x", p) && !parseMonitorCmd("vol+ 1 2", p) && !parseMonitorCmd("vol+ nan", p));
    CHECK(parseMonitorCmd("next", p) && p.cmd == MonitorCmd::Next && parseMonitorCmd("prev", p) && p.cmd == MonitorCmd::Prev);
    CHECK(parseMonitorCmd("a", p) && p.cmd == MonitorCmd::SelectA && parseMonitorCmd("B", p) && p.cmd == MonitorCmd::SelectB && parseMonitorCmd("c", p) && p.cmd == MonitorCmd::SelectC && parseMonitorCmd("d", p) && p.cmd == MonitorCmd::SelectD);
    CHECK(parseMonitorCmd("mute", p) && p.cmd == MonitorCmd::MuteToggle && parseMonitorCmd("dim", p) && p.cmd == MonitorCmd::DimToggle && parseMonitorCmd("link", p) && p.cmd == MonitorCmd::LinkToggle);
    CHECK(!parseMonitorCmd("", p) && !parseMonitorCmd("   ", p) && !parseMonitorCmd("reboot", p) && !parseMonitorCmd("mute now", p) && !parseMonitorCmd("a b", p));
    // link toggle sets and clears the link on every monitor
    { State s; s.buses.resize(3); for (int i = 0; i < 3; ++i) { s.buses[size_t(i)].controlRoom = true; s.buses[size_t(i)].crRole = i == 0 ? 1 : i == 1 ? 2 : 8; }
      CHECK(applyMonitorCmd(s, MonitorCmd::LinkToggle) && s.buses[0].link && s.buses[1].link && s.buses[2].link);
      s.buses[0].volumeDb = -20; s.buses[1].volumeDb = -12; s.buses[2].volumeDb = -30;
      CHECK(applyMonitorCmd(s, MonitorCmd::VolumeUp, 1.0f) && s.buses[0].volumeDb == -19 && s.buses[1].volumeDb == -11 && s.buses[2].volumeDb == -29);   // offsets kept
      CHECK(applyMonitorCmd(s, MonitorCmd::LinkToggle) && !s.buses[0].link && !s.buses[1].link && !s.buses[2].link); }
    // the pipe: lines arrive whole, a partial line waits, junk and long lines are dropped, the file is removed on exit
    char tmpl[] = "/tmp/wmctl_testXXXXXX"; CHECK(mkdtemp(tmpl) != nullptr);
    const std::string path = std::string(tmpl) + "/ctl";
    {
        wmctl::ControlFifo f(path); CHECK(f.active());
        CHECK(f.poll().empty());
        int w = ::open(path.c_str(), O_WRONLY | O_NONBLOCK); CHECK(w >= 0);
        const std::string a = "vol+\nmute\nnex"; CHECK(::write(w, a.data(), a.size()) == ssize_t(a.size()));
        auto l = f.poll(); CHECK(l.size() == 2 && l[0] == "vol+" && l[1] == "mute");
        const std::string b = "t\n"; CHECK(::write(w, b.data(), b.size()) == 2);
        l = f.poll(); CHECK(l.size() == 1 && l[0] == "next");
        const std::string longLine(1000, 'x'); const std::string c = longLine + "\ndim\n"; CHECK(::write(w, c.data(), c.size()) == ssize_t(c.size()));
        l = f.poll(); CHECK(l.size() == 1 && l[0] == "dim");
        ::close(w);
        { wmctl::ControlFifo second(path); CHECK(second.active()); }   // a second instance must not remove the first one's pipe
        CHECK(::access(path.c_str(), F_OK) == 0);
    }
    CHECK(::access(path.c_str(), F_OK) != 0);   // removed when the first instance ends
    // the pipe's folder is made when missing (owner only), and a folder others can write to is refused
    { const std::string sub = std::string(tmpl) + "/newdir/ctl"; { wmctl::ControlFifo f(sub); CHECK(f.active()); struct stat ds {}; CHECK(::stat((std::string(tmpl) + "/newdir").c_str(), &ds) == 0 && (ds.st_mode & 077) == 0); }
      ::chmod((std::string(tmpl) + "/newdir").c_str(), 0777); { wmctl::ControlFifo f(sub); CHECK(!f.active()); } ::rmdir((std::string(tmpl) + "/newdir").c_str()); }
    // a pipe that other users could write to is not used
    { CHECK(::mkfifo(path.c_str(), 0666) == 0); ::chmod(path.c_str(), 0666); { wmctl::ControlFifo f(path); CHECK(!f.active()); } CHECK(::access(path.c_str(), F_OK) == 0); ::unlink(path.c_str()); }
    // a regular file at the path is left alone
    { FILE* x = std::fopen(path.c_str(), "w"); CHECK(x); std::fclose(x); { wmctl::ControlFifo f(path); CHECK(!f.active()); } CHECK(::access(path.c_str(), F_OK) == 0); ::unlink(path.c_str()); }
    ::rmdir(tmpl);
    std::printf("monitor control: passed\n");
    return 0;
}
