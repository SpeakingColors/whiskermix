# WhiskerMix: what is still missing

Checked on 2026-12-23 (v0.7.0) against the RME Digiface USB User's Guide (TotalMix FX, chapters 19 to 24), RME's online manual (MIDI Remote), the Ferrofish PULSE16 DX User's Guide (V2.0f and V2.2) and the approved mockups in `docs/mockups/`.

**Nothing in WhiskerMix has been run on the real Digiface USB, Pulse 16, TotalMix or a Mackie unit yet.** What is done is covered by tests, by simulated units and by looking at the real window.

## Done in 0.7.0
- **Windows and macOS: the Digiface through TotalMix** (Global OSC): faders, volumes, control room, Loopback and meters both ways.
- **Meter levels over OSC**, in RME's classic form and in Global OSC; remotes that speak Global OSC work WhiskerMix.
- **Phone remote:** a web page with a code, in place of the undocumented TotalMix Remote protocol.
- **One program per strip on Windows**, without a driver.
- **Matrix mono mode, post FX meters, reference track with loudness match, themes.**
- **Pulse 16:** measured rates and lock, firmware, meters, language, MIDI routing, BNC termination, MADI frames, delay compensation, parts of a preset; brightness and key click now show the unit's real values.

## Needs the real units
| What | Needed |
|---|---|
| Digiface on Linux: does the system let WhiskerMix take the mixer interface next to the audio driver | first run on Bazzite; the status box says connected, volumes only or dry run |
| Outputs other than Main and Main B in hardware, and how many routes the Digiface holds | first run (WhiskerMix says when some do not fit) |
| Mono hardware outputs | a capture of the INSERT fader |
| TotalMix link | TotalMix FX 2.1 or later with the Digiface, on Windows or macOS |
| One program per strip | a Windows PC |
| Pulse 16 options 07 to 0A and parts of a preset | one try each; WhiskerMix checks the answer |
| Pulse 16: dB value of each meter step | a test tone at known levels |
| Mackie Control, OSC and MIDI remotes | a controller |

## Not built
| What | Why |
|---|---|
| Own virtual sound cards on Windows and macOS | Windows needs a driver signed through a paid certificate and Microsoft; macOS needs a system audio plug-in signed with an Apple Developer ID. The program capture and the TotalMix link cover most uses without them |
| One program per strip on macOS | possible from macOS 14.4 (process taps); not started, needs a Mac to test on |
| Pulse 16 PIN lock | front panel only |
