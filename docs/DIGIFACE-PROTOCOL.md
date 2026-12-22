# RME Digiface USB: hardware mixer protocol (reverse engineered)

Learned from USB captures of the vendor mixer (TotalMix FX) talking to a Digiface USB (2a39:3fa0) on Windows, one action per capture. Code: `src/backends/digiface/`, tests: `tests/digiface_codec_test.cpp`, `tests/digiface_sync_test.cpp`. Not affiliated with or endorsed by RME.

Status words: CONFIRMED = matched the on-screen action in a labeled capture. EXTRAPOLATED = follows the confirmed pattern but no capture shows it. UNKNOWN = not decoded.

## What the Linux kernel already does
Audio, clock and sample rate (the kernel quirk added in 2024). Not the matrix mixer, output gains or meters. WhiskerMix talks to the device for those with libusb, without detaching the kernel audio driver: audio keeps running. `packaging/udev/70-whiskermix-digiface.rules` gives the user access without root.

## Gain value (CONFIRMED)
16 bits, linear amplitude in two ranges:
- value < 0x8000: amplitude = value / 32768. 0 = off (-inf).
- value >= 0x8000: amplitude = (value - 0x8000) / 4096. 0x9000 = 0 dB, 0xA000 = +6.02 dB (fader top), 0x8800 = -6 dB.
- The vendor mixer truncates: a typed -3 dB is written as 0x8B53. `encodeGain()` does the same.
- Both ranges are signed (15-bit two's complement): 0xF000 = -1.0 (phase inverted), 0x4000 = -0.5.

## Two write paths
### 1. Mixer routes: bulk OUT endpoint 0x0B (CONFIRMED by replaying the "all faders" capture, 2026-12-22)
32-bit little-endian words: value (16 bits), handle byte, flag byte. Writes every 20 ms while a fader moves.
- **One handle is one live route**: one input or playback channel to one output channel, with its own gain. Flag 0x40 binds a handle to a route, flag 0x00 sets its gain. Gain 0 ends the route and frees the handle; a new route takes the lowest free handle, from 0x40 up.
- How the capture shows it: COMPUTER (playback 1+2) got handles 40 41 44 45 because BROWSER still held 42 43 46 47; once BROWSER was down, every later strip got 40 to 43. The inputs before that got 48 to 4B because both playbacks were up.
- Bind value = (output << 9) | (playback << 8) | channel, all 0-based. Inputs ADAT 1..16 = 0..15, playbacks 1..16 = 0..15, phones pair = 32/33. Examples: SYNTH (inputs 1+2) 0x0400 0x0601 0x0000 0x0201; COMPUTER 0x0500 0x0701 0x0100 0x0301.
- Outputs 0/1 (Main) and 2/3 (Main B, linked to it) are the ones in the captures; both always got the same routes. Higher outputs (another submix) following the same rule is EXTRAPOLATED until a capture with another submix is read.
- Handles 0x40 to 0x4F were seen in use at the same time (Main mono, 16 routes). How many the device has is UNKNOWN. WhiskerMix goes up to 0xFF, gives the monitor that plays the lowest ones, and reports routes that do not fit.
- Earlier versions of this document and of WhiskerMix (up to 0.5.6) took the handles for a scratch slot per strip. That was wrong: strips would have replaced each other on the device.
- Mono strip in the centre: -3 dB on both sides (the fader top reads 1.414, not 2.0). Stereo strips: balance without pan law. Panning right lowers the left side down to 0, panning left the right side.
- Phase, M/S, stereo link and Main mono are plain routes with signed gains: phase inverted = -1.0 (0xF000), M/S = both inputs to both outputs at -6 dB with the side negative on the right (0x4000 = -0.5), Main mono = straight and crossed routes at -6 dB (0x8800). `tests/digiface_sync_test.cpp` rebuilds the captured mono burst from the mixer state.
- Mute, solo, width: no message of their own. Mute is gain 0. WhiskerMix works width out as crossed routes (its own use of the table).

### 2. Hardware output volume: vendor control OUT (CONFIRMED)
bmRequestType 0x40, bRequest 0x15, wValue = gain value, wIndex = 0x0100 + hardware output channel (0-based). A stereo strip writes both channels with the same value: ADAT 5/6 = 0x0104/0x0105, ADAT 9/10 = 0x0108/0x0109, phones 33/34 = 0x0120/0x0121, Main (ADAT 1/2) = 0x0100/0x0101, Speaker B (ADAT 3/4) = 0x0102/0x0103.
- Dim: Main = level x 0.1 (exactly -20 dB); off writes the old value back.
- Speaker B on: Main pair = 0, Speaker B pair = its level. Off: Speaker B pair = 0, Main pair = old level back. With the two linked and Speaker B off, moving Speaker B's fader writes Main.
- The two mono outputs (INSERT = ADAT 15, PREAMP = ADAT 16) wrote only zeros on 0x010E / 0x010F during their fader sweep: UNKNOWN why (mono outputs may use another path).

### 3. Meters: bulk IN endpoint 0x84 (CONFIRMED, 2026-12-22)
The vendor mixer asks for six blocks of 512 bytes every 20 ms: for inputs, playbacks and outputs in turn, one block of averages and one of peaks.
- Averages: 64-bit little-endian words, one per channel, the mean square. Peaks: 32-bit words, the 24-bit sample value shifted left by 4. 0 dBFS = 2^27 for both. Phones outputs = words 32 and 33.
- Words 72 to 127 of a peak block read FFFFFFF0, FFFFFFF1 or FFFFFFF2: inputs, playbacks, outputs. A reader can join at any point and stay in step.
- Check inside the capture: output level / input level / fader gain = 0.0068 to 0.0069 while the Main volume written was 0.0068. Check of the scale: the input levels agree with the vendor mixer's own readout of the same setup within a few dB (idle noise, another moment).
- No playback played in the capture, so the playback group is placed by its mark and order only.

## How WhiskerMix uses it
`Sync` (`DigifaceSync.h`) works out every route the mix needs (faders, sends, pan, width, M/S, phase, mute, solo, talkback, listenback, external input, cue, PFL, DAW mode, mono, listen checks, polarity), compares it with what is live and sends the differences every 20 ms. The first sync ends every route first, because what the table holds is unknown. `MeterReader` (`DigifaceMeters.h`) reads the levels. If another driver holds the bulk interface, only the output volumes are written and the status says so. Everything runs the same without a device (dry run, tests, Windows/macOS builds). None of this has run on a real unit yet.

## Still unknown: captures that would help
One action per capture, named clearly, with a one-line note of what was done (Wireshark filter: `usb.device_address == 6 && usb.transfer_type != 0x00`):
- The same input fader after choosing another submix (Phones): confirms the output number in the bind value above 3.
- Many faders up at the same time (more than eight stereo strips): how many handles the device has.
- A mono hardware output fader alone (INSERT or PREAMP): what carries its level.
- Start the capture before opening the vendor mixer: what it writes at startup.
- A song playing for 10 s: the playback meters.
