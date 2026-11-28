// A named pipe (FIFO) the app reads text commands from, so keyboard shortcuts of the desktop can control it
// (tools/wm-monitor writes to it). Linux and macOS only; on other systems it does nothing. No JUCE.
// The pipe is opened for reading and writing by the app itself, so a writer never blocks while the app runs.
#pragma once
#include <string>
#include <vector>
#ifndef _WIN32
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace wmctl {

// Default location: $XDG_RUNTIME_DIR/whiskermix/control, else /tmp/whiskermix-<uid>/control. The folder is made with mode 0700.
inline std::string defaultFifoPath() {
#ifndef _WIN32
    const char* d = std::getenv("XDG_RUNTIME_DIR");
    if (d && *d) return std::string(d) + "/whiskermix/control";   // own folder, so a Flatpak can share just this folder with the host
    return "/tmp/whiskermix-" + std::to_string(unsigned(getuid())) + "/control";
#else
    return "";
#endif
}

class ControlFifo {
public:
    explicit ControlFifo(const std::string& path = defaultFifoPath()) : path_(path) {
#ifndef _WIN32
        if (path_.empty()) return;
        {   // the folder: make it (owner only) when missing; refuse a folder that is not ours or that others can write to
            const size_t slash = path_.rfind('/');
            if (slash != std::string::npos && slash > 0) {
                const std::string dir = path_.substr(0, slash);
                struct stat ds {};
                if (lstat(dir.c_str(), &ds) != 0) { if (mkdir(dir.c_str(), 0700) != 0) return; if (lstat(dir.c_str(), &ds) != 0) return; }
                if (!S_ISDIR(ds.st_mode) || ds.st_uid != getuid() || (ds.st_mode & 022) != 0) return;
            }
        }
        struct stat st {};
        if (lstat(path_.c_str(), &st) == 0) {                      // something is there already
            if (!S_ISFIFO(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077) != 0) return;   // not ours, or open to other users: leave it alone, do nothing
        } else if (mkfifo(path_.c_str(), 0600) == 0) created_ = true;
        else return;
        fd_ = ::open(path_.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
#endif
    }
    ~ControlFifo() {
#ifndef _WIN32
        if (fd_ >= 0) { ::close(fd_); if (created_) ::unlink(path_.c_str()); }   // only remove a pipe this instance made
#endif
    }
    ControlFifo(const ControlFifo&) = delete;
    ControlFifo& operator=(const ControlFifo&) = delete;
    bool active() const { return fd_ >= 0; }
    const std::string& path() const { return path_; }

    // Complete lines received since the last call (at most 64 per call; a partial line waits for its end; lines over 256 bytes are dropped).
    std::vector<std::string> poll() {
        std::vector<std::string> out;
#ifndef _WIN32
        if (fd_ < 0) return out;
        char buf[512];
        for (int rounds = 0; rounds < 8; ++rounds) {
            const ssize_t n = ::read(fd_, buf, sizeof buf);
            if (n <= 0) break;
            for (ssize_t i = 0; i < n; ++i) {
                if (buf[i] == '\n') { if (!overflow_ && !pending_.empty() && out.size() < 64) out.push_back(pending_); pending_.clear(); overflow_ = false; }
                else if (pending_.size() < 256) pending_ += buf[i];
                else overflow_ = true;
            }
        }
#endif
        return out;
    }

private:
    std::string path_, pending_;
    bool overflow_ = false, created_ = false;
    int fd_ = -1;   // -1 = not open (always on Windows)
};

}  // namespace wmctl
