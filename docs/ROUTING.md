# Routing: one Digiface USB and one Pulse 16 DX on ADAT (Linux)

Status: design phase. Everything here is computed by `src/routing/AdatRouting.h` (unit tested, `sh tests/run.sh`) and has not been run against real hardware. Not built here: the JUCE app and the PipeWire adapter were not compiled for this change, only the pure C++ tests. RME TotalMix is not available on Linux; WhiskerMix replaces the parts it can (see `docs/DIGIFACE-PROTOCOL.md`).

Status words: DOCUMENTED = stated in a manufacturer document or kernel source (named below). ASSUMED = reasoned, not stated by a source. UNTESTED = not tried on the owner's hardware.

## Channel counts per sample rate
| Sample rate | Class | ADAT per optical port | ADAT channels per direction (4 ports) | Status |
| --- | --- | --- | --- | --- |
| 44.1 / 48 kHz | single | 8 | 32 | DOCUMENTED |
| 88.2 / 96 kHz | double, S/MUX | 4 | 16 | DOCUMENTED |
| 176.4 / 192 kHz | quad, S/MUX4 | 2 | 8 | DOCUMENTED |

- The Digiface USB has 4 optical inputs and 4 optical outputs (TOSLINK), "compatible with ADAT optical and SPDIF optical". The manual lists one setting, Output Format (ADAT or SPDIF), for the optical outputs, and says ADAT and SPDIF I/Os can be used simultaneously. Whether each port can be set separately is not stated; the earlier wording "S/PDIF uses up an ADAT port" is NOT in the manual. DOCUMENTED (RME User's Guide, chapters 4, 5.1 and the settings chapter). The Linux kernel driver has one "Output N Format" control per optical output (ADAT or S/PDIF), so each output can be set separately (`wm-digiface-clock format N adat|spdif`); that does answer the question above for the Linux driver.
- The only analog connection on the Digiface USB is the phones output (TRS). There are no analog inputs. The vendor mixer numbers it as output 33/34 (hardware index 32/33 in WhiskerMix, CONFIRMED from captures).
- Source (read directly on 2026-11-24): RME "Digiface USB User's Guide" (English, 68 pages, https://archiv.rme-audio.de/download/dface_usb_e.pdf), chapter 4 (characteristics: 16 channels at 96 kHz via S/MUX, 8 channels at 192 kHz via S/MUX4), chapters 8.3 and 15.3 (channel count under WDM and Core Audio) and chapter 25 (technical specifications: 4 x TOSLINK in and out, 32 channels up to 48 kHz, 16 at double speed, 8 at quad speed, clocks Internal, ADAT In, SPDIF In, supported rates 28 to 200 kHz, phones output 33/34). The counts in the table above match the manual. The manual has no Linux section.
- UNRESOLVED: which hardware channels stay active at 88.2/96 and 176.4/192 kHz. The code assumes the first 16 and the first 8 (`hwActive()`). The manual's Core Audio and WDM tables list, per 8-channel device, "ADAT (1-8)" becoming "ADAT (1-4)" at double speed and "ADAT (1+2)" at quad speed, which can mean the first half or quarter of each optical port's block instead of the first 16 contiguous channels. That naming is the Windows and macOS driver's; the Linux kernel quirk (`snd-usb-audio`, kernel 6.12 era patches by Asahi Lina, extra PID 0x3fa0 in a follow-up) may expose it differently. Nothing here settles it. Run `sh tools/wm-hw-routing.sh` on the owner's machine at each rate and set `hwActive()` from what ALSA reports.
- Pulse 16 DX (Ferrofish "PULSE16 DX User's Guide" V2.0f, English, 28 pages, https://www.ferrofish.com/public/downloads/products/pulse16/PULSE16_DX_UsersGuide_ENG_V2.0f_PDF.pdf, read on 2026-11-24): four ADAT in/out pairs; each interface carries 8 channels at SMUX/1 (32 to 48 kHz), 4 at SMUX/2 (64 to 96 kHz) and 2 at SMUX/4 (128 to 192 kHz), giving 32+32, 16+16 and 8+8 ADAT channels. DOCUMENTED. The manual does not say which channel of an ADAT cable lands on which analog channel at the S/MUX rates; it has an internal routing menu (inputs and outputs can be routed between analog, ADAT, MADI and Dante), so WhiskerMix still only maps Digiface channel k to Pulse ADAT channel k at the same port position, and above 48 kHz that mapping is UNKNOWN and UNTESTED.

## Digiface on Linux: what is class compliant
The Digiface USB is not a class compliant (UAC2) device; it needs the vendor quirk in `snd-usb-audio` (Linux kernel patches from September 2024, product id 0x3f8c, with 0x3fa0 added as an alternate id in December 2024; read from the mailing list posts only, whether and in which release 0x3fa0 was merged was not checked). Audio, rate and clock are handled by the kernel and PipeWire; the hardware mixer (gains, main volume, dim) is WhiskerMix's USB path (`docs/DIGIFACE-PROTOCOL.md`). Check your kernel with `sh tools/wm-hw-routing.sh`.

## Clock: one master only
`planClock()` in `AdatRouting.h`:
- **Digiface leads (default).** The audio system picks the rate (Settings, Devices, Sample rate); the Pulse is set to clock source ADAT (`01 01 01`, CONFIRMED command). The Pulse shows "no lock" until ADAT arrives (Pulse notes). Digiface side: `wm-digiface-clock internal` (ALSA control "Sync Source" = Internal).
- **Pulse leads.** Pulse clock source Master (`01 01 00`) and the master rate (`01 02 vv`, CONFIRMED, sent explicitly). Open the audio system at the same rate. The Digiface follows the optical input the Pulse is plugged into: `wm-digiface-clock input 1` (ALSA control "Sync Source" = Input 1; use the number of the port you cabled). The control names and their order (Internal, Input 1 to 4) come from the Linux kernel patch for the Digiface USB (September 2024); `wm-digiface-clock status` shows the control values and the lock state. Tested with a stub of amixer only, not on the real Digiface.
- Ferrofish manual (same V2.0f guide, Main Menu - CLOCK): the Pulse either generates wordclock itself (Master/Leader) and then the sample rate can be set there, or follows a source (ADAT+MADI, BNC or Dante, shown as one choice list with Master). The sample rate can only be chosen when the Pulse is Master. DOCUMENTED. The guide's rate list is 32, 44.1, 48 (SMUX/1), 64, 88.2, 96 (SMUX/2) and 128, 176.4, 192 kHz (SMUX/4); the RME manual says the Digiface supports 28 to 200 kHz. The plan below uses only 44.1, 48, 88.2, 96, 176.4 and 192 kHz: leaving out 32, 64 and 128 kHz is a design choice of this app, not a limit of either unit.
- Rates the plan accepts: 44.1, 48, 88.2, 96, 176.4, 192 kHz. 32, 64 and 128 kHz are refused by the plan (a choice of this app; both units list them). In Settings > Devices the Sample rate list now includes 176.4 and 192 and a Clock master choice; the choice is stored (`clkMaster`) but not yet sent to the units. The plan function is ready for that wiring.
- On changing rate, ADAT strips beyond the active channels are reported by `unavailableStrips()`; they are never deleted, so a workspace saved at 48 kHz comes back intact.

## PipeWire
- Use the Pro Audio profile for the Digiface so each channel is a separate port (`pw-cli ls Device`, then `pw-cli s <id> Profile '{ index: N, save: true }'`, per the PipeWire guides). Ports are then called like `playback_AUX0`. The exact node and port names for your system are not known here: read them with `pw-link -i` and `pw-link -o`.
- PipeWire documents that in Pro Audio mode the nodes of one device share a clock, so linking capture to playback of the same device needs no resampling (pipewire-devices(7)).
- `wm::routing::busLinkCommands()` turns the mixer buses into `pw-link` lines (Digiface hardware index n becomes `...playback_AUX<n>`, the 0-based ALSA channel; ASSUMED, check with the script). Phones are skipped because their ALSA position is not known.
- `wm::routing::channelNames()` gives names (ADAT 1 to ADAT n) for the WirePlumber rule in `src/names/NameSync.h`; channels beyond the ADAT count are named Ch n because the kernel's order for S/PDIF and phones is not known.
- Loopback or combine nodes (`libpipewire-module-loopback`, `capture.props` with `audio.position = [ AUX0 AUX1 ]`) can present a stereo pair of the Digiface to ordinary apps. Not set up by WhiskerMix.
- JACK names follow the PipeWire port names; not checked.

## Saved state
Strips keep their Digiface hardware channel in the workspace (`hw`, `pb`, tolerant of missing keys). The routing matrix is restored only when its size is sane (0 to 256 per side); a corrupt file is refused and the current routing stays. Rate and clock master are app settings (`rate`, `clkMaster`).

## Not done
- Sending the clock plan from the UI: the Pulse side exists in the app; the Digiface side is the script `tools/wm-digiface-clock` (not yet called from the Settings page), and following rate changes from PipeWire.
- Any Pulse 16 DX ADAT port to S/MUX channel mapping above 48 kHz.
- Real-hardware checks of every statement above.
