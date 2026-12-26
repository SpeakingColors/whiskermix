// Linux: only one WhiskerMix at a time, also when each start runs in its own Flatpak sandbox (JUCE's own check cannot see across those, and
// on Linux it cannot tell the running copy anything). A lock file in the user's runtime folder says who runs; a second start asks the first
// one, through its command pipe, to show its window. After an update the older copy is asked to stop and this one takes over.
#pragma once
#include <string>
#ifdef __linux__
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include "ControlFifo.h"
#endif

namespace wmctl {
class OneCopy {
public:
    // true = this is the only copy (or that cannot be told).
    bool first(const std::string& version) {
#ifdef __linux__
        const std::string pipe = defaultFifoPath(), dir = pipe.substr(0, pipe.rfind('/'));
        mkdir(dir.c_str(), 0700);
        fd_ = ::open((dir + "/running").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd_ < 0) return true;
        auto mine = [&] { if (::flock(fd_, LOCK_EX | LOCK_NB) != 0) return false; if (ftruncate(fd_, 0) == 0) { const ssize_t n = ::pwrite(fd_, version.data(), version.size(), 0); (void)n; } return true; };
        if (mine()) return true;
        char buf[32] = {}; const ssize_t got = ::pread(fd_, buf, sizeof buf - 1, 0);
        if (got > 0 && version != buf) { tell(pipe, "quit\n"); for (int k = 0; k < 80; ++k) { usleep(100000); if (mine()) return true; } }
        ::close(fd_); fd_ = -1; tell(pipe, "show\n");
        return false;
#else
        return true;
#endif
    }
    ~OneCopy() {
#ifdef __linux__
        if (fd_ >= 0) ::close(fd_);
#endif
    }
private:
#ifdef __linux__
    static void tell(const std::string& pipe, const char* line) {
        const int p = ::open(pipe.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW); if (p < 0) return;
        struct stat s {}; if (fstat(p, &s) == 0 && S_ISFIFO(s.st_mode) && s.st_uid == getuid()) { const ssize_t n = ::write(p, line, std::char_traits<char>::length(line)); (void)n; }
        ::close(p);
    }
#endif
    int fd_ = -1;
};
}  // namespace wmctl
