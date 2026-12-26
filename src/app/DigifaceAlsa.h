// Digiface USB clock and output format through the ALSA mixer controls the Linux kernel driver provides
// ("Sync Source": Internal, Input 1 to 4; "Output N Format": ADAT, S/PDIF; names and order from the kernel patch
// "ALSA: usb-audio: Add mixer quirk for RME Digiface USB", September 2024). Linux only; elsewhere it reports that.
// Not run on a real Digiface from this code yet.
#pragma once
#include <chrono>
#include <string>
#if defined(__linux__) && __has_include(<alsa/asoundlib.h>)
#include <alsa/asoundlib.h>
#include <cctype>
#define WM_HAVE_ALSA_CTL 1
#endif

namespace wmalsa {

#ifdef WM_HAVE_ALSA_CTL
// Number of the first sound card whose name contains "digiface" (any case); -1 when there is none.
inline int findDigifaceCard() {
    int card = -1;
    while (snd_card_next(&card) == 0 && card >= 0) {
        char* name = nullptr;
        if (snd_card_get_name(card, &name) != 0 || !name) continue;
        std::string n(name); free(name);
        for (auto& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (n.find("digiface") != std::string::npos) return card;
    }
    return -1;
}
// Sets an enumerated mixer control by name to the item with this index. Returns "" on success, else what went wrong.
inline std::string setEnumControl(int card, const char* controlName, unsigned item) {
    const std::string dev = "hw:" + std::to_string(card);
    snd_ctl_t* h = nullptr;
    if (snd_ctl_open(&h, dev.c_str(), 0) < 0 || !h) return "cannot open the sound card controls";
    snd_ctl_elem_id_t* id = nullptr; snd_ctl_elem_info_t* info = nullptr; snd_ctl_elem_value_t* val = nullptr;
    snd_ctl_elem_id_alloca(&id); snd_ctl_elem_info_alloca(&info); snd_ctl_elem_value_alloca(&val);
    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, controlName);
    snd_ctl_elem_info_set_id(info, id);
    std::string err;
    if (snd_ctl_elem_info(h, info) < 0) err = std::string("this kernel has no '") + controlName + "' control for the card";
    else if (snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_ENUMERATED || item >= snd_ctl_elem_info_get_items(info)) err = std::string("'") + controlName + "' does not have that choice";
    else {
        snd_ctl_elem_value_set_id(val, id);
        snd_ctl_elem_value_set_enumerated(val, 0, item);
        if (snd_ctl_elem_write(h, val) < 0) err = std::string("could not write '") + controlName + "'";
    }
    snd_ctl_close(h);
    return err;
}
// The chosen item of an enumerated control as text; "" when it is not there.
inline std::string enumText(snd_ctl_t* h, const char* controlName) {
    snd_ctl_elem_id_t* id = nullptr; snd_ctl_elem_info_t* info = nullptr; snd_ctl_elem_value_t* val = nullptr;
    snd_ctl_elem_id_alloca(&id); snd_ctl_elem_info_alloca(&info); snd_ctl_elem_value_alloca(&val);
    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER); snd_ctl_elem_id_set_name(id, controlName); snd_ctl_elem_info_set_id(info, id);
    if (snd_ctl_elem_info(h, info) < 0 || snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_ENUMERATED) return "";
    snd_ctl_elem_value_set_id(val, id); if (snd_ctl_elem_read(h, val) < 0) return "";
    snd_ctl_elem_info_set_item(info, snd_ctl_elem_value_get_enumerated(val, 0));
    return snd_ctl_elem_info(h, info) < 0 ? "" : snd_ctl_elem_info_get_item_name(info);
}
#endif

// The Digiface's "Sync Source" as the kernel names it; "" without a Digiface.
inline std::string digifaceSyncSource() {
#ifdef WM_HAVE_ALSA_CTL
    const int card = findDigifaceCard(); if (card < 0) return "";
    snd_ctl_t* h = nullptr; if (snd_ctl_open(&h, ("hw:" + std::to_string(card)).c_str(), 0) < 0 || !h) return "";
    const auto s = enumText(h, "Sync Source"); snd_ctl_close(h); return s;
#else
    return "";
#endif
}

// What the Digiface's clock does now, as the kernel driver reports it: "clock Internal; input 1 Sync, 2 No Lock ...". "" without a Digiface.
// Read at most every two seconds.
// fresh = false gives the last answer and leaves the interface in peace: it is only asked while somebody looks at the page that shows it.
inline std::string digifaceClockState(bool fresh = true) {
#ifdef WM_HAVE_ALSA_CTL
    static std::string last; static std::chrono::steady_clock::time_point at{}; if (!fresh && at.time_since_epoch().count()) return last;
    const auto now = std::chrono::steady_clock::now(); if (at.time_since_epoch().count() && now - at < std::chrono::seconds(2)) return last;
    at = now; last.clear(); const int card = findDigifaceCard(); if (card < 0) return last;
    snd_ctl_t* h = nullptr; if (snd_ctl_open(&h, ("hw:" + std::to_string(card)).c_str(), 0) < 0 || !h) return last;
    const auto src = enumText(h, "Sync Source"); if (!src.empty()) last = "clock " + src;
    for (int i = 1; i <= 4; ++i) { const auto s = enumText(h, ("Input " + std::to_string(i) + " Sync").c_str()); if (!s.empty()) last += (last.empty() ? "" : i == 1 ? "; input " : ", ") + std::to_string(i) + " " + s; }
    snd_ctl_close(h); return last;
#else
    return "";
#endif
}

// Sets the Digiface clock source: 0 = Internal, 1 to 4 = follow optical input 1 to 4. Returns a short result text.
inline std::string setDigifaceSyncSource(int syncSource) {
    if (syncSource < 0 || syncSource > 4) return "Digiface: bad clock source";
#ifdef WM_HAVE_ALSA_CTL
    const int card = findDigifaceCard();
    if (card < 0) return "Digiface: not found as a sound card (plugged in? kernel driver present?)";
    const std::string err = setEnumControl(card, "Sync Source", unsigned(syncSource));
    if (!err.empty()) return "Digiface: " + err;
    return syncSource == 0 ? "Digiface: clock set to Internal" : "Digiface: clock follows input " + std::to_string(syncSource);
#else
    return "Digiface clock: set it in the RME driver on this system";
#endif
}

}  // namespace wmalsa
