// Fader, mute and solo groups and the temporary fader group (Digiface USB User's Guide 19.3, 19.5.2).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../src/mixer/Groups.h"
#include "../src/mixer/StateJson.h"
using namespace wm::mixer;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main() {
    Mixer m(4, 2); RoutingMatrix rt(4, 2); auto& st = m.state();
    // temporary group {0, 2}: moving 0 by -3 dB moves 2 by -3 dB in the current submix (bus 0); 1 stays
    rt.set(0, 0, -6.0f); rt.set(1, 0, -6.0f); rt.set(2, 0, -10.0f);
    std::vector<int> temp{0, 2};
    CHECK(gangOf(st, 0, temp) == std::vector<int>{2} && gangOf(st, 1, temp).empty());
    moveGang(st, rt, 0, 0, temp, -3.0f); CHECK(rt.get(2, 0) == -13.0f && rt.get(1, 0) == -6.0f);
    // FREE mode (-1): channel faders; a member in Trim mode moves its channel fader too
    moveGang(st, rt, 0, -1, temp, 2.0f); CHECK(st.channels[2].gainDb == 2.0f);
    st.channels[2].gainDb = 0.0f; st.channels[2].trim = true; moveGang(st, rt, 0, 0, temp, 1.0f); CHECK(st.channels[2].gainDb == 1.0f && rt.get(2, 0) == -13.0f); st.channels[2].trim = false;
    // a member that is not routed stays at the bottom when the group goes down, and comes in from the bottom when it goes up
    temp = {0, 3}; moveGang(st, rt, 0, 0, temp, -2.0f); CHECK(!rt.routed(3, 0)); moveGang(st, rt, 0, 0, temp, 4.0f); CHECK(rt.routed(3, 0) && rt.get(3, 0) == -56.0f);
    // the top stops at +6
    rt.set(2, 0, 5.0f); temp = {0, 2}; moveGang(st, rt, 0, 0, temp, 3.0f); CHECK(rt.get(2, 0) == 6.0f);
    // stored fader group 1 = {1, 3}: only active when on
    storeGroup(st, kFaderGroup, 0, {3, 1, 1, 99}); CHECK((st.groups.members[0][0] == std::vector<int>{1, 3}));   // sorted, unique, valid only
    CHECK(gangOf(st, 1, {}).empty()); toggleGroup(st, kFaderGroup, 0); CHECK(gangOf(st, 1, {}) == std::vector<int>{3});
    // mute group 2 from the current mutes: on mutes them, off releases them
    st.channels[0].mute = true; st.channels[2].mute = true; storeGroup(st, kMuteGroup, 1, mutedNow(st));
    st.channels[0].mute = st.channels[2].mute = false;
    toggleGroup(st, kMuteGroup, 1); CHECK(st.channels[0].mute && st.channels[2].mute && !st.channels[1].mute);
    toggleGroup(st, kMuteGroup, 1); CHECK(!st.channels[0].mute && !st.channels[2].mute);
    st.channels[3].solo = true; storeGroup(st, kSoloGroup, 3, soloedNow(st)); st.channels[3].solo = false; toggleGroup(st, kSoloGroup, 3); CHECK(st.channels[3].solo);
    CHECK(!toggleGroup(st, 5, 0) && !toggleGroup(st, 0, 7));
    // saved with the mix
    { State back; CHECK(fromJson(toJson(st), back));
      CHECK((back.groups.members[0][0] == std::vector<int>{1, 3}) && back.groups.on[0][0] && (back.groups.members[1][1] == std::vector<int>{0, 2}) && back.groups.on[2][3]); }
    // garbage and members beyond the channel list are dropped
    groupsFromString(st, "0.0.1.1-2-77|9.9.1.1|x|2.1.0.3-"); CHECK((st.groups.members[0][0] == std::vector<int>{1, 2}) && st.groups.members[2][1] == std::vector<int>{3});
    groupsFromString(st, ""); CHECK(st.groups.members[0][0].empty());
    std::printf("groups: passed\n");
    return 0;
}
