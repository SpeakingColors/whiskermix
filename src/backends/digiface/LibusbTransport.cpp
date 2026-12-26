#include "LibusbTransport.h"
#include <libusb-1.0/libusb.h>

namespace wm::digiface {
namespace {
// 0x3F8C: the id the Linux kernel quirk matches (kernel patch, Sept 2024). 0x3FA0: the id in the owner's captures.
// Which one a given unit shows is not explained by any document: both are tried (untested on hardware).
constexpr uint16_t kVendor = 0x2A39, kProducts[] = {0x3F8C, 0x3FA0};
constexpr uint8_t kBulkOutEp = 0x0B, kMeterEp = 0x84;
constexpr uint8_t kRequestTypeVendorOut = 0x40;
constexpr uint8_t kRequestMixer = 0x15;
constexpr unsigned kTimeoutMs = 500;
}  // namespace

LibusbTransport::~LibusbTransport() { close(); }

bool LibusbTransport::open(std::string* error) {
    close();
    auto fail = [&](const std::string& m) {
        lastError_ = m;
        if (error) *error = m;
        close();
        return false;
    };
    if (libusb_init(&ctx_) != 0) return fail("libusb init failed");
    handle_ = nullptr;
    for (uint16_t pid : kProducts) { handle_ = libusb_open_device_with_vid_pid(ctx_, kVendor, pid); if (handle_) break; }
    if (!handle_) {   // plugged in but closed to this user, or not there at all: two different things to fix
        libusb_device** list = nullptr; bool seen = false; const ssize_t n = libusb_get_device_list(ctx_, &list);
        for (ssize_t i = 0; i < n; ++i) {
            libusb_device_descriptor d{};
            if (libusb_get_device_descriptor(list[i], &d) == 0 && d.idVendor == kVendor) for (uint16_t pid : kProducts) if (d.idProduct == pid) seen = true;
        }
        if (n >= 0) libusb_free_device_list(list, 1);
        return fail(seen ? "found, needs permission once: Settings, Devices" : "Digiface USB not found");
    }

    // Find the interface that owns the bulk OUT endpoint.
    libusb_config_descriptor* cfg = nullptr;
    if (libusb_get_active_config_descriptor(libusb_get_device(handle_), &cfg) == 0) {
        for (int i = 0; i < cfg->bNumInterfaces; ++i)
            for (int a = 0; a < cfg->interface[i].num_altsetting; ++a) {
                const auto& alt = cfg->interface[i].altsetting[a];
                for (int e = 0; e < alt.bNumEndpoints; ++e) {
                    if (alt.endpoint[e].bEndpointAddress == kBulkOutEp && bulkInterface_ < 0) bulkInterface_ = alt.bInterfaceNumber;
                    if (alt.endpoint[e].bEndpointAddress == kMeterEp && meterInterface_ < 0) meterInterface_ = alt.bInterfaceNumber;
                }
            }
        libusb_free_config_descriptor(cfg);
    }
    if (bulkInterface_ >= 0) {
        const int rc = libusb_claim_interface(handle_, bulkInterface_);
        bulkClaimed_ = (rc == 0);
        if (!bulkClaimed_)
            lastError_ = std::string("bulk interface not claimed: ") + libusb_error_name(rc) +
                         " (control writes still work: main volume, dim, speaker switch)";
    } else {
        lastError_ = "bulk endpoint 0x0B not found in the active configuration";
    }
    meterReady_ = meterInterface_ >= 0 && (meterInterface_ == bulkInterface_ ? bulkClaimed_ : libusb_claim_interface(handle_, meterInterface_) == 0);
    return true;  // control writes work without claiming anything
}

void LibusbTransport::close() {
    if (handle_) {
        if (meterReady_ && meterInterface_ != bulkInterface_) libusb_release_interface(handle_, meterInterface_);
        if (bulkClaimed_) libusb_release_interface(handle_, bulkInterface_);
        libusb_close(handle_);
    }
    if (ctx_) libusb_exit(ctx_);
    handle_ = nullptr;
    ctx_ = nullptr;
    bulkInterface_ = meterInterface_ = -1;
    meterReady_ = false;
    bulkClaimed_ = false;
}

bool LibusbTransport::bulkOut(const std::vector<uint8_t>& bytes) {
    if (!handle_ || !bulkClaimed_) return false;
    int sent = 0;
    std::vector<uint8_t> copy = bytes;
    const int rc = libusb_bulk_transfer(handle_, kBulkOutEp, copy.data(), int(copy.size()), &sent, kTimeoutMs);
    if (rc != 0) lastError_ = std::string("bulk write failed: ") + libusb_error_name(rc);
    return rc == 0 && sent == int(copy.size());
}

bool LibusbTransport::bulkIn(uint8_t* block, int size) {
    if (!handle_ || !meterReady_) return false;
    int got = 0;
    // the device answers in well under a millisecond in the captures; a short timeout keeps a silent device from holding up the window
    return libusb_bulk_transfer(handle_, kMeterEp, block, size, &got, 5) == 0 && got == size;
}

bool LibusbTransport::controlOut(const ControlWrite& w) {
    if (!handle_) return false;
    const int rc = libusb_control_transfer(handle_, kRequestTypeVendorOut, kRequestMixer, w.value, w.index,
                                           nullptr, 0, kTimeoutMs);
    if (rc < 0) lastError_ = std::string("control write failed: ") + libusb_error_name(rc);
    return rc >= 0;
}

}  // namespace wm::digiface
