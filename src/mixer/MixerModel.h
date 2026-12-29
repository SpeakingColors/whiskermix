// Mixer model: channels, buses, snapshots. Pure C++, no hardware or UI calls.
#pragma once
#include <cmath>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>
#include <map>
#include "../backends/digiface/DigifaceCodec.h"
#include "../engine/Dsp.h"
#include "../engine/Reverb.h"
#include "../engine/Chain.h"
#include "RoutingMatrix.h"

namespace wm::mixer {

struct Channel {
    std::string name;
    float gainDb = 0.0f;
    float pan = 0.0f;        // -1 left .. +1 right
    bool mute = false;
    bool solo = false;
    bool phaseL = false;
    bool phaseR = false;
    bool stereoLinked = false;  // linked with the next channel
    int colour = 0;             // index into the 9 soda pop strip colours
    std::string emoji;          // shown next to the name; shared with the MIDI device card
    float width = 1.0f;         // stereo width 0..2 (1 = unchanged)
    bool midSide = false;       // M/S processing
    float fxSendDb = -60.0f;    // send to the FX bus; -60 = off
    bool cue = false;           // cue (headphone pre-listen)
    bool mainFeedOff = false;   // "Main fed by" unticked: this strip does not play on the monitor outputs (its routing is kept and comes back when ticked)
    bool trim = false;          // T button: the fader moves all routings (flag only; the Digiface submix mapping is not decoded yet)
    bool hidden = false;        // hidden in the mixer (Settings > Channel layout)
    bool narrow = false;        // narrow strip (TotalMix 19.3)
    int hwFirst = -1;           // Digiface hardware channel of this strip (0-based; stereo strips use hwFirst and hwFirst+1); -1 = not on the hardware
    bool playback = false;      // software playback strip (true) or hardware input (false)
    int surround = 0;           // 5.1 from games and films: 1 = front, 2 = centre (left side) and sub (right side), 3 = surround left and right; 0 = an ordinary strip
    wm::engine::FxParams fx;
    wm::engine::FxChainParams chain;   // Reverb, Echo, Chorus, Phaser, Flanger, M/S, MB Comp, Limiter, Purr Trio, Opto (each on/off + 4 knobs)
};

struct Bus {
    std::string name;
    float volumeDb = 0.0f;
    bool dim = false;
    float dimDb = -20.0f;       // how far Dim lowers the output (configurable); switching Dim off returns to the previous level
    bool mono = false;          // mono check: left and right summed (WhiskerMix's own output path)
    bool mute = false;
    float pan = 0.0f;           // output balance -1..+1 (WhiskerMix's own output path; the Digiface hardware write is not decoded yet)
    bool link = false;          // control room: moving one volume moves the linked ones by the same amount
    bool solo = false;          // control room: only this output plays (Speaker A/B switch); none set = the first one
    bool controlRoom = false;   // belongs to the control room (monitor outputs); the layout decides how many there are
    int crRole = 0;             // control room: 1 = Main out, 2 = Main out B (Speaker B), 3..6 = Phones 1-4, 7 = Cue/PFL to, 0 = other
    int hwFirst = -1;           // Digiface hardware output (0-based); -1 = software only
    bool stereo = true;
    bool fxReturn = false;      // the FX send of every strip plays into this bus (one bus at most; none flagged = the last bus, as before)
    // Monitor checks and speaker care (WhiskerMix's own output path, common studio monitor-controller functions):
    int check = 0;              // 0 = stereo, 1 = left on both speakers, 2 = right on both, 3 = side (L-R) only, 4 = left and right swapped
    bool polL = false, polR = false;   // polarity flip per side
    float trimDb = 0.0f;        // speaker calibration trim (-12..+12 dB), after the volume; Recall and linking leave it alone
    bool limiter = false;       // safety limiter at -0.3 dBFS after volume and trim (protection, not a mastering limiter)
    bool ownMix = false;        // monitors B, C, ...: false = they play the Main mix (as TotalMix's Speaker B does), true = a mix of their own
    int followOf = -1;          // 5.1 output: this bus is the FC/LFE or SL/SR pair of the 5.1 monitor whose front pair is bus N; it takes that bus's volume, mute, dim and monitor switching and carries its own signal
    bool talkTo = false;        // Talkback also reaches this output (TotalMix output settings, 19.3); the Phones outputs always get it
    bool noTrim = false;        // No Trim (19.3): the channel faders (Trim) do not change the mix of this output, only its own sends do
    bool loopback = false;      // TotalMix Loopback (19.3): this output can be recorded as an input. Done by TotalMix when WhiskerMix is linked to it
    int colour = 0; std::string emoji; bool hidden = false, narrow = false;   // how the strip looks in the mixer
    int meterView = 0;          // meter of this output's strip: 0 = stereo, 1 = mono, 2 = 5.1 (six bars, while the output plays six channels)
    bool roomEqOn = false; wm::engine::FxParams room;   // room EQ of this output (low cut, two shelves, one bell), left and right alike
    int subBus = -1;            // monitor output: the bus that plays the subwoofer (-1 = no sub); lows below subHz go there, the rest stays here
    bool subOn = true;          // Sub button: off = no crossover, this output plays the full range again
    float subHz = 80.0f, subDb = 0.0f;
    // Bus effects (use a dedicated bus as an FX return): reverb/shimmer reverb and shimmer delay.
    bool reverbOn = false, delayOn = false, chorusOn = false;
    wm::engine::StereoChorusParams chorus;
    wm::engine::ReverbSettings reverb;
    wm::engine::ShimmerDelayParams delay;
};

// Control room functions, as in TotalMix FX (RME Digiface USB User's Guide, 19.4 Section Control Room and 19.7.1 Mixer Page):
//  Talkback: the signals on the Phones outputs are lowered by talkDimDb and the talkback microphone (channel talkIn) is sent to the Phones;
//            the microphone level is that channel's own fader.
//  Listenback: the same for the monitor outputs (Main) with the listenback microphone (channel listenIn) and listenDimDb.
//  External input: the monitor outputs play the stereo input extIn at extGainDb instead of the mix.
//  Recall: a button that sets the playing monitor's volume to recallDb (see applyMonitorCmd).
//  Mute FX: the FX sends and the reverb/echo on the FX return are silent (WhiskerMix's own effects; the Digiface has no DSP).
struct MonitorFunctions {
    bool talkback = false, listenback = false, extInput = false, muteFx = false;
    int talkIn = -1, listenIn = -1, extIn = -1;                 // channel index, -1 = none
    float talkDimDb = -20.0f, listenDimDb = -20.0f, extGainDb = 0.0f, recallDb = -10.0f;
    int soloBus = -1;   // SUBMIX mode: solo works on this output only (and the outputs that follow it); -1 = solo works on every output
    int cueBus = -1;    // TotalMix Cue on an output strip: this output plays on the Cue/PFL destination (19.3); -1 = off
    float monitorCapDb = 6.0f;   // Settings, "Maximum monitor volume": the monitor outputs never play louder than this volume (not saved with the mix)
    bool dawMode = false;   // Operational mode "DAW mode" (chapter 23): every playback goes straight to the output with the same number, no input mix. Not saved with the mix
    bool pfl = false;   // Settings, Solo mode "PFL (live)": Solo becomes pre-fader listening on the Cue/PFL destination (19.7.1). Not saved with the
                        // mix: the app copies it from the settings.
};

// A snapshot is a full copy of the state, so recalling it is exact.
// Groups (TotalMix 19.5.2): 4 storage places each for fader (kind 0), mute (1) and solo (2) groups; members are channel indexes.
struct GroupSet {
    std::vector<int> members[3][4];
    bool on[3][4] = {};
};

struct State {
    std::vector<Channel> channels;
    std::vector<Bus> buses;
    MonitorFunctions fn;
    GroupSet groups;
};

class Mixer {
public:
    explicit Mixer(int channelCount = 2, int busCount = 1) {
        state_.channels.resize(size_t(channelCount));
        state_.buses.resize(size_t(busCount));
        for (int i = 0; i < channelCount; ++i) state_.channels[size_t(i)].name = "In " + std::to_string(i + 1);
        for (int i = 0; i < busCount; ++i) state_.buses[size_t(i)].name = "Bus " + std::to_string(i + 1);
    }
    State& state() { return state_; }
    void addBus(const std::string& name, int hwFirst, bool stereo, int followOf = -1) {
        // keep the FX return where it is: without a flag it is "the last bus", which a new bus would silently change
        bool flagged = false; for (const auto& x : state_.buses) flagged = flagged || x.fxReturn;
        if (!flagged && state_.buses.size() > 1) state_.buses.back().fxReturn = true;
        Bus b; b.name = name; b.hwFirst = hwFirst; b.stereo = stereo; b.followOf = followOf; state_.buses.push_back(b); }
    const State& state() const { return state_; }

    int addChannel() {
        state_.channels.emplace_back();
        state_.channels.back().name = "In " + std::to_string(state_.channels.size());
        return int(state_.channels.size()) - 1;
    }
    void removeLastChannel() { if (!state_.channels.empty()) state_.channels.pop_back(); }
    void rename(int ch, const std::string& n) { state_.channels.at(size_t(ch)).name = n; }

    // TotalMix "Stereo" button. Split: a stereo strip becomes two mono strips (same settings, hardware channels
    // hwFirst and hwFirst + 1, names "<name> 1" and "<name> 2"). Join: a mono strip and the next strip (its hardware
    // neighbour) become one stereo strip again. Returns true when something changed.
    bool splitStereo(int ch) {
        auto& c = state_.channels.at(size_t(ch));
        if (!c.stereoLinked) return false;
        Channel r = c;
        c.stereoLinked = false; r.stereoLinked = false; r.midSide = false; c.midSide = false;
        const std::string base = c.name;
        c.name = base + " 1"; r.name = base + " 2";
        if (r.hwFirst >= 0) r.hwFirst = c.hwFirst + 1;
        r.phaseL = c.phaseR; r.phaseR = c.phaseR; c.phaseR = c.phaseL;
        state_.channels.insert(state_.channels.begin() + ch + 1, r);
        return true;
    }
    bool canJoin(int ch) const {
        if (ch < 0 || ch + 1 >= int(state_.channels.size())) return false;
        const auto& a = state_.channels[size_t(ch)]; const auto& b = state_.channels[size_t(ch + 1)];
        if (a.stereoLinked || b.stereoLinked || a.playback != b.playback) return false;
        if (a.hwFirst >= 0 && (b.hwFirst != a.hwFirst + 1 || (a.hwFirst % 2) != 0)) return false;   // only hardware pairs 1-2, 3-4, ... like TotalMix
        return true;
    }
    bool joinStereo(int ch) {
        if (!canJoin(ch)) return false;
        auto& a = state_.channels[size_t(ch)]; const auto& b = state_.channels[size_t(ch + 1)];
        a.stereoLinked = true; a.phaseR = b.phaseL;
        auto strip = [](std::string n) { if (n.size() > 2 && (n.compare(n.size() - 2, 2, " 1") == 0 || n.compare(n.size() - 2, 2, " 2") == 0)) n.erase(n.size() - 2); return n; };
        a.name = strip(a.name);
        state_.channels.erase(state_.channels.begin() + ch + 1);
        return true;
    }

    bool anySolo() const {
        for (const auto& c : state_.channels) if (c.solo) return true;
        return false;
    }
    // Effective gain after mute and solo (mute and solo are software, so they become gain 0).
    float effectiveGainDb(int ch) const {
        const auto& c = state_.channels.at(size_t(ch));
        if (c.mute || (anySolo() && !c.solo)) return -120.0f;
        return c.gainDb;
    }

    // Snapshots
    void store(const std::string& n) { snaps_[n] = state_; snapRt_.erase(n); }
    // A snapshot of the whole mix: the state and the routing (in SUBMIX mode the faders are the routing).
    void store(const std::string& n, const RoutingMatrix& rt) { snaps_[n] = state_; snapRt_[n] = rt; }
    bool recall(const std::string& n, RoutingMatrix& rt) {   // a snapshot stored without routing (older files) leaves the routing alone
        if (!recall(n)) return false;
        auto it = snapRt_.find(n); if (it != snapRt_.end()) rt = it->second;
        rt.resize(int(state_.channels.size()), int(state_.buses.size()));
        return true;
    }
    bool eraseSnapshot(const std::string& n) { snapRt_.erase(n); return snaps_.erase(n) > 0; }
    bool renameSnapshot(const std::string& a, const std::string& b) {
        if (a == b || b.empty() || !snaps_.count(a) || snaps_.count(b)) return false;
        snaps_[b] = snaps_[a]; if (snapRt_.count(a)) snapRt_[b] = snapRt_[a];
        return eraseSnapshot(a);
    }
    bool recall(const std::string& n) {
        auto it = snaps_.find(n);
        if (it == snaps_.end()) return false;
        state_ = it->second;
        return true;
    }
    std::vector<std::string> snapshotNames() const {
        std::vector<std::string> v;
        for (const auto& kv : snaps_) v.push_back(kv.first);
        return v;
    }

    // Main volume writes with dim applied (dim is -20 dB).
    std::vector<digiface::ControlWrite> mainWrites(int bus, int bank) const {
        const auto& b = state_.buses.at(size_t(bus));
        return digiface::mainVolume(bank, b.mute ? -120.0f : b.volumeDb + (b.dim ? b.dimDb : 0.0f));
    }

private:
    State state_;
    std::map<std::string, State> snaps_;
    std::map<std::string, RoutingMatrix> snapRt_;
};

// Control room roles: 1 Main out, 2 Main out B, 3..6 Phones 1-4, 7 Cue/PFL to. Main out and Main out B play one at a time; the others are always on.
// Main out and Main out B (index into buses, -1 = none). Without explicit roles the first two control room buses are used.
template <class S> inline int crMainIndex(const S& st) {
    for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].controlRoom && st.buses[i].crRole == 1) return int(i);
    for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].controlRoom && st.buses[i].crRole == 0) return int(i);
    return -1;
}
template <class S> inline int crAltIndex(const S& st) {
    for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].controlRoom && st.buses[i].crRole == 2) return int(i);
    const int m = crMainIndex(st);
    for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].controlRoom && st.buses[i].crRole == 0 && int(i) != m) return int(i);
    return -1;
}

// The bus the FX sends play into: the flagged one, else the last bus (only when there are at least two buses); -1 = none.
template <class S> inline int fxReturnIndex(const S& st) {
    for (size_t i = st.buses.size(); i-- > 0;) if (st.buses[i].fxReturn) return int(i);
    return st.buses.size() > 1 ? int(st.buses.size()) - 1 : -1;
}

// True when the hardware output pair hw, hw+1 can get a new stereo bus: no existing bus already uses either channel (a mono bus on one of
// them, or a stereo bus that overlaps). Two buses on one hardware channel would overwrite each other's level forever.
template <class S> inline bool hwPairFree(const S& st, int hw) {
    for (const auto& b : st.buses) {
        if (b.hwFirst < 0) continue;
        const int lo = b.hwFirst, hi = b.hwFirst + (b.stereo ? 1 : 0);
        if (lo <= hw + 1 && hi >= hw) return false;
    }
    return true;
}

// ---- Monitor outputs (speaker sets A, B, C, ...) ----------------------------------------------------------
// Any number of control room buses can be monitor outputs, and which bus is which is the user's choice (Assign menu).
// Roles: 1 = Main out (A), 2 = Main out B (B), 8 and up = C, D, E, ... Phones are 3..6 and Cue is 7, never monitors.
// Exactly one monitor plays at a time. A monitor can be a Digiface hardware output pair (hwFirst >= 0) or a software
// output such as the HDMI sink of the graphics card (hwFirst < 0). Old states without explicit roles keep working:
// A is crMainIndex(), B is crAltIndex(), and any further control room bus with role 0 follows.
inline bool isMonitorRole(int r) { return r == 1 || r == 2 || r >= 8; }
inline int monitorRoleForRank(int rank) { return rank == 0 ? 1 : rank == 1 ? 2 : rank + 6; }
inline char monitorLetter(int rank) { return char('A' + (rank < 0 ? 0 : rank > 25 ? 25 : rank)); }

// Monitor buses in order A, B, C, ... written into out[0..cap) (indices into st.buses); returns how many. Does not allocate,
// so the audio thread can use it.
template <class S> inline int monitorBusList(const S& st, int* out, int cap) {
    int n = 0;
    auto push = [&](int i) { if (i < 0 || n >= cap) return; for (int k = 0; k < n; ++k) if (out[k] == i) return; out[n++] = i; };
    push(crMainIndex(st)); push(crAltIndex(st));
    for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].controlRoom && st.buses[i].crRole == 0) push(int(i));
    int lastRole = 7, lastIdx = -1;   // then C, D, ... by role, ties by bus index
    for (;;) {
        int best = -1;
        for (size_t i = 0; i < st.buses.size(); ++i) {
            const auto& bu = st.buses[i];
            if (!bu.controlRoom || bu.crRole < 8) continue;
            if (bu.crRole < lastRole || (bu.crRole == lastRole && int(i) <= lastIdx)) continue;
            if (best < 0 || bu.crRole < st.buses[size_t(best)].crRole) best = int(i);
        }
        if (best < 0) break;
        lastRole = st.buses[size_t(best)].crRole; lastIdx = best; push(best);
    }
    return n;
}
template <class S> inline std::vector<int> monitorBuses(const S& st) {
    int tmp[32]; const int n = monitorBusList(st, tmp, 32);
    return std::vector<int>(tmp, tmp + n);
}
// Position (0 = A, 1 = B, ...) in monitorBuses() of the monitor that plays: the one with solo set, else the first.
template <class S> inline int monitorSelected(const S& st) {
    int v[32]; const int n = monitorBusList(st, v, 32);
    for (int k = 0; k < n; ++k) if (st.buses[size_t(v[k])].solo) return k;
    return n > 0 ? 0 : -1;
}
// Make the k-th monitor (0 = A) the one that plays. Returns false when there is no such monitor.
template <class S> inline bool selectMonitor(S& st, int k) {
    const auto v = monitorBuses(st);
    if (k < 0 || k >= int(v.size())) return false;
    for (int i : v) st.buses[size_t(i)].solo = false;
    st.buses[size_t(v[size_t(k)])].solo = true;
    return true;
}
// Next (dir = +1) or previous (dir = -1) monitor, wrapping around. Returns the new position, or -1 when there is nothing to switch.
template <class S> inline int stepMonitor(S& st, int dir) {
    const auto v = monitorBuses(st);
    if (v.size() < 2) return -1;
    const int n = int(v.size()), k = ((monitorSelected(st) + (dir < 0 ? -1 : 1)) % n + n) % n;
    selectMonitor(st, k);
    return k;
}
// Commands for the selected monitor, meant for keyboard media keys and other controllers.
constexpr float kNewOutputDb = -40.0f;  // an output created from the Assign menu starts quiet, never at 0 dB
constexpr float kMonitorMaxDb = 6.0f;   // same top as the monitor faders
enum class MonitorCmd { Next, Prev, SelectA, SelectB, SelectC, SelectD, VolumeUp, VolumeDown, MuteToggle, DimToggle, LinkToggle, Recall, TalkbackToggle, ListenbackToggle, ExtInputToggle, MuteFxToggle };
// The next volume for a volume key. snap: land on whole steps (-13.3 dB up by 2 gives -12, not -11.3), the way totalmix-volume-control does in
// its dB mode (github.com/fgimian/totalmix-volume-control, MIT). The division is rounded to 0.1 first so -11.9999 counts as -12. Going up never
// passes capDb (the "Maximum monitor volume" setting) and never lowers a volume that is already above it.
inline float volumeKeyStep(float cur, float step, bool up, bool snap, float capDb) {
    if (!(step > 0.0f)) return cur;
    float nv;
    if (snap) { const float q = std::round(cur / step * 10.0f) / 10.0f; nv = up ? std::floor(q) * step + step : std::ceil(q) * step - step; }
    else nv = up ? cur + step : cur - step;
    nv = std::min(kMonitorMaxDb, std::max(-120.0f, nv));
    if (up) nv = std::max(cur, std::min(nv, capDb));
    return nv;
}
// Applies one command. volumeStepDb is used by VolumeUp/VolumeDown. Volume stays between -120 and +6 dB (the fader range); a volume key never
// goes above st.fn.monitorCapDb. snap: see volumeKeyStep. Returns true when something changed.
template <class S> inline bool applyMonitorCmd(S& st, MonitorCmd c, float volumeStepDb = 2.0f, bool snap = false) {
    const auto v = monitorBuses(st);
    if (v.empty()) return false;
    auto& sel = st.buses[size_t(v[size_t(monitorSelected(st))])];
    switch (c) {
        case MonitorCmd::Next: return stepMonitor(st, 1) >= 0;
        case MonitorCmd::Prev: return stepMonitor(st, -1) >= 0;
        case MonitorCmd::SelectA: return selectMonitor(st, 0);
        case MonitorCmd::SelectB: return selectMonitor(st, 1);
        case MonitorCmd::SelectC: return selectMonitor(st, 2);
        case MonitorCmd::SelectD: return selectMonitor(st, 3);
        case MonitorCmd::VolumeUp: case MonitorCmd::VolumeDown: {
            const float nv = volumeKeyStep(sel.volumeDb, volumeStepDb, c == MonitorCmd::VolumeUp, snap, st.fn.monitorCapDb), d = nv - sel.volumeDb;   // linked monitors move by what really changed
            if (nv == sel.volumeDb) return false;
            const int selIdx = v[size_t(monitorSelected(st))];
            sel.volumeDb = nv;
            if (sel.link) for (int i : v) if (i != selIdx && st.buses[size_t(i)].link) st.buses[size_t(i)].volumeDb = std::min(kMonitorMaxDb, std::max(-120.0f, st.buses[size_t(i)].volumeDb + d));
            return true;
        }
        case MonitorCmd::MuteToggle: sel.mute = !sel.mute; return true;
        case MonitorCmd::DimToggle: sel.dim = !sel.dim; return true;
        case MonitorCmd::Recall: {   // TotalMix Recall: the playing monitor goes to the stored listening volume; linked monitors keep their offsets
            const float target = std::min(kMonitorMaxDb, std::max(-120.0f, st.fn.recallDb)), d = target - sel.volumeDb;
            const int selIdx = v[size_t(monitorSelected(st))];
            sel.volumeDb = target; sel.dim = false;
            if (sel.link) for (int i : v) if (i != selIdx && st.buses[size_t(i)].link) st.buses[size_t(i)].volumeDb = std::min(kMonitorMaxDb, std::max(-120.0f, st.buses[size_t(i)].volumeDb + d));
            return true;
        }
        case MonitorCmd::TalkbackToggle: st.fn.talkback = !st.fn.talkback; return true;
        case MonitorCmd::ListenbackToggle: st.fn.listenback = !st.fn.listenback; return true;
        case MonitorCmd::ExtInputToggle: st.fn.extInput = !st.fn.extInput; return true;
        case MonitorCmd::MuteFxToggle: st.fn.muteFx = !st.fn.muteFx; return true;
        case MonitorCmd::LinkToggle: { bool all = true; for (int i : v) all = all && st.buses[size_t(i)].link; for (int i : v) st.buses[size_t(i)].link = !all; return true; }
    }
    return false;
}

// ---- 5.1 outputs ------------------------------------------------------------------------------------------------
// A 5.1 monitor (for example the HDMI output going to an AV receiver) is three stereo buses: front FL/FR (the monitor itself), centre and LFE
// FC/LFE, surround SL/SR. The last two follow the first. Anything routed to them plays on those speakers; with nothing routed they are silent.
inline const char* const kSurroundNames[3] = {"System out 5.1 FL/FR", "System out 5.1 FC/LFE", "System out 5.1 SL/SR"};
// The bus whose volume, mute, dim and monitor state apply to bus i: its primary for a 5.1 companion, else i itself.
template <class S> inline int busReference(const S& st, int i) {
    if (i < 0 || i >= int(st.buses.size())) return i;   // not a bus: nothing to follow
    const int f = st.buses[size_t(i)].followOf;
    return (f >= 0 && f < int(st.buses.size()) && f != i && st.buses[size_t(f)].followOf < 0) ? f : i;
}
// Companions of bus i (the FC/LFE and SL/SR pairs), in bus order.
template <class S> inline std::vector<int> surroundCompanions(const S& st, int i) {
    std::vector<int> v;
    for (size_t k = 0; k < st.buses.size(); ++k) if (int(k) != i && busReference(st, int(k)) == i) v.push_back(int(k));
    return v;
}
// Makes followOf values safe after loading: out of range, self-references and chains are cleared.
template <class S> inline void sanitizeBusGroups(S& st) {
    for (size_t i = 0; i < st.buses.size(); ++i) {
        int f = st.buses[i].followOf;
        if (f < 0 || f >= int(st.buses.size()) || f == int(i) || st.buses[size_t(f)].followOf >= 0) st.buses[i].followOf = -1;
    }
    for (size_t i = 0; i < st.buses.size(); ++i) if (st.buses[i].followOf >= 0) { st.buses[i].controlRoom = false; st.buses[i].crRole = 0; st.buses[i].solo = false; }
}
// Which pair of a 5.1 monitor bus b is: 0 = the front, 1 = centre and sub, 2 = surround, -1 = not part of one. Does not allocate.
template <class S> inline int surroundPart(const S& st, int b) {
    const int f = busReference(st, b); int k = 0, part = b == f ? 0 : -1;
    for (int i = 0; i < int(st.buses.size()); ++i) if (i != f && busReference(st, i) == f) { ++k; if (i == b) part = k; }
    return k >= 2 && part <= 2 ? part : -1;
}
// pw-link commands that connect the three pairs of a 5.1 monitor to the six ports of a sink. sinkPorts = the sink's ports in the order
// FL, FR, FC, LFE, surround left, surround right, as full port names (read them with `pw-link -i`); they are not guessed here.
inline std::vector<std::string> surroundLinkCommands(const std::vector<std::string>& busNames, const std::vector<std::string>& sinkPorts, const std::string& node = "whiskermix") {
    std::vector<std::string> v;
    if (busNames.size() != 3 || sinkPorts.size() != 6) return v;
    for (size_t k = 0; k < 6; ++k) v.push_back("pw-link \"" + node + ":" + busNames[k / 2] + (k % 2 ? " R" : " L") + "\" \"" + sinkPorts[k] + "\"");
    return v;
}
// Routing that sends playback strips straight to the three pairs of a 5.1 monitor (strip firstStrip to FL/FR, +1 to FC/LFE, +2 to SL/SR) at 0 dB,
// for 5.1 material that arrives as three stereo playback strips. Returns the (strip, bus) pairs to set; the caller applies them.
inline std::vector<std::pair<int, int>> surroundPassthrough(int firstStrip, int frontBus, const std::vector<int>& companions) {
    std::vector<std::pair<int, int>> v;
    if (companions.size() != 2) return v;
    v.emplace_back(firstStrip, frontBus); v.emplace_back(firstStrip + 1, companions[0]); v.emplace_back(firstStrip + 2, companions[1]);
    return v;
}

// DAW mode: does channel c play straight on bus b? Playbacks go to the output with the same hardware number; playbacks without hardware
// (computer programs, DISCORD) go to the Main output; hardware inputs are not mixed.
// Returns 0 = not here, 1 = left side, 2 = right side, 3 = both sides.
template <class S> inline int dawRoute(const S& st, int c, int b) {
    const auto& ch = st.channels[size_t(c)]; const auto& bu = st.buses[size_t(b)];
    if (!ch.playback) return 0;
    if (ch.hwFirst < 0) return b == crMainIndex(st) ? 3 : 0;
    if (bu.hwFirst < 0) return 0;
    if (ch.stereoLinked) return bu.hwFirst == ch.hwFirst ? 3 : 0;
    return bu.hwFirst == ch.hwFirst ? 1 : (bu.stereo && bu.hwFirst + 1 == ch.hwFirst) ? 2 : 0;
}
// ---- Control room functions applied to one channel-to-output send ----------------------------------------------------------
inline bool isPhonesRole(int r) { return r >= 3 && r <= 6; }
// True when bus b (or the 5.1 front pair it follows) is one of the monitor outputs (A, B, C, ...). Does not allocate.
template <class S> inline bool isMonitorBus(const S& st, int b) {
    const int ref = busReference(st, b);
    int v[32]; const int n = monitorBusList(st, v, 32);
    for (int k = 0; k < n; ++k) if (v[k] == ref) return true;
    return false;
}
// The output whose mix (row of sends) bus b plays: monitors B, C, ... play the Main mix unless they have a mix of their own.
template <class S> inline int mixSource(const S& st, int b) {
    if (st.buses[size_t(b)].ownMix || st.buses[size_t(b)].followOf >= 0 || !isMonitorBus(st, b)) return b;
    int v[32]; return monitorBusList(st, v, 32) > 0 ? v[0] : b;
}
template <class S> inline bool isPhonesBus(const S& st, int b) { const auto& x = st.buses[size_t(busReference(st, b))]; return x.controlRoom && isPhonesRole(x.crRole); }
// The send level in dB from channel c to bus b once the control room functions are applied. routed/db = the routing matrix cell.
// Returns -120 (silent) when nothing should play. Used by the audio engine; the Digiface's own Main mix uses mainMixGainDb.
template <class S> inline float monitorSendDb(const S& st, int c, int b, bool routed, float db) {
    const auto& f = st.fn;
    const bool mon = isMonitorBus(st, b);
    if (mon && f.extInput) return c == f.extIn ? f.extGainDb : -120.0f;                // External input replaces the mix
    if (mon && f.listenback) { if (c == f.listenIn) return 0.0f; return routed && !st.channels[size_t(c)].mainFeedOff ? db + f.listenDimDb : -120.0f; }
    if (f.talkback && (isPhonesBus(st, b) || st.buses[size_t(b)].talkTo)) { if (c == f.talkIn) return 0.0f; return routed ? db + f.talkDimDb : -120.0f; }
    if (mon && st.channels[size_t(c)].mainFeedOff) return -120.0f;                     // "Main fed by" unticked
    return routed ? db : -120.0f;
}
// The level of channel c in the Digiface's own Main mix (the hardware mixer, which WhiskerMix writes one fader per strip into) with
// the control room functions applied. fader = the channel's effective fader (mute and solo already applied).
template <class S> inline float mainMixGainDb(const S& st, int c, float fader) {
    const auto& f = st.fn;
    if (f.extInput) return c == f.extIn ? f.extGainDb : -120.0f;
    if (f.listenback) { if (c == f.listenIn) return 0.0f; return st.channels[size_t(c)].mainFeedOff ? -120.0f : fader + f.listenDimDb; }
    if (st.channels[size_t(c)].mainFeedOff) return -120.0f;
    return fader;
}

}  // namespace wm::mixer
