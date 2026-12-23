# Ferrofish Pulse 16 DX: SysEx protocol (reverse engineered)

Learned from USB captures of RemoteFish 2.1 talking to a Pulse 16 DX (ADAT only, firmware v5.04) through a class compliant USB MIDI interface. Code: `src/backends/pulse16/`, tests: `tests/pulse16_test.cpp`. Not affiliated with or endorsed by Ferrofish.

Status words: CONFIRMED = matched the on-screen action in a clean capture. PROBABLE = seen once, not proven. UNKNOWN = not decoded.

## Frame
`F0 00 11 22 <id: 5 bytes> <cmd> <sub> <data...> F7`. The id bytes were identical in every capture from the one unit tested. They may differ per unit (UNVERIFIED), so WhiskerMix reads them from the probe answer and ignores frames carrying another id.

## Connect
1. Probe `F0 00 11 22 00 00 00 00 00 02 00 F7`, answer `<id> 03 00`.
2. `<id> 02 01` (sent with the id from the probe answer). The unit answers with its whole state: a 51 byte block (`03 00`), a 47 byte block (`01 00`), gains (`50 00`), routing (`51 00`), and two blocks `12 00` (140 bytes) and `13 00` (76 bytes) that are not decoded.
3. RemoteFish then sends `01 04 01`, which selects headphone source Analog Out. WhiskerMix does not.
4. Meter poll `02 04` about every 0.22 s. WhiskerMix does the same: the answers double as the keep-alive for its connection watchdog (3 s of silence means lost). Whether the unit needs the polling is UNVERIFIED.

## Meters (EXPERIMENTAL)
Answer to `02 04`: 46 bytes, `F0 00 11 22 <id> 04 00 <32 level bytes> 01 01 F7`. In all 2057 captured replies the level bytes were 0 to 3 (almost always 1 = no signal; 2 and 3 appeared on a few channels while a signal was present) and the two trailing bytes were always `01`. The scale and the channel order (assumed 16 inputs then 16 outputs) are UNVERIFIED because no capture has a real signal. WhiskerMix therefore only shows a light per channel (raw 2 or more) behind an experimental toggle. A capture with a steady tone on a known input at several levels would settle it.

Every command is echoed back unchanged.

## Commands (CONFIRMED unless noted)
| Command | Meaning |
| --- | --- |
| `10 <idx> <vv>` | idx 00..0F input gain 1..16, vv = 0..28 dB. idx 10..1F output 1..16, vv = 28 + dB (1C = 0 dB). |
| `11 <row> <col>` | routing: row = output block, col = source block, both 0-based in screen order. Col 0 ANALOG IN 1-8, 1 ANALOG IN 9-16, 2 ADAT IN 1-8, 3 ADAT IN 9-16, 4 ADAT IN 17-24, 5 ADAT IN 25-32, 6..13 MADI. |
| `01 01 vv` | clock source: 00 Master, 01 ADAT, 02 BNC. |
| `01 02 vv` | master sync frequency: 00 32k, 01 44.1k, 02 48k, 03 64k, 04 88.2k, 05 96k, 06 128k, 07 176.4k, 08 192k. |
| `01 03 vv` | headphone volume: dB = vv - 79, vv 0 = Off. |
| `01 04 vv` | headphone source: 00 Analog In, 01 Analog Out, 02 ADAT IN, 03 ADAT OUT, 04 MADI IN, 05 MADI OUT, 06 DANTE IN, 07 DANTE OUT. |
| `01 05 vv` | headphone channel (source Analog Out). Stereo: 0x40 + (first channel - 1) / 2. Mono: channel - 1. |
| `01 0e vv` | display brightness 00 brightest .. 0F darkest. |
| `01 0d vv` | key click 00 off, 01 on. |
| `01 07 vv` | MIDI routing: 00 both, 01 MADI, 02 MIDI (reading CONFIRMED, writing never tried). |
| `01 08 vv` | BNC termination 00 off, 01 on (same). |
| `01 09 vv`, `01 0a vv` | MADI 96k frame, MADI short frame, 00 off, 01 on (same). |
| `01 10 vv` | delay compensation: 00 single, 01 1 of 2, 02 2 of 2, 03..05 n of 3, 06..09 n of 4. |
| `01 00 vv` | language, 00 = English (PROBABLE). |
| `05 00 06 vv` | headphone mute (PROBABLE). |
| `02 07 <n-1>` | save preset n (1..6), ack `34`. Overwrites the slot. |
| `02 06 <n-1> 07` | load preset n (1..6), ack `35`, then the state blocks. The last byte is assumed to be 1 gains + 2 levels + 4 routing (the unit offers these parts in its own menu); only 07 was seen. |

Headphone volume is not part of a preset.

## State blocks
- `50 00` + 16 input gains (dB) + 16 output levels (28 + dB).
- `51 00` + 22 bytes: source column per output block row (same numbering as `11`). Rows 0..5 analog and ADAT outs, 6..13 MADI, 14..21 unidentified (probably Dante).

- `01 00` + 36 bytes: the settings. Byte n is the value of command `01 n` (language, clock, rate, headphone volume, source, channel, 06 MADI mode, 07 to 0A as above, 0D key click, 0E brightness, 10 delay compensation). CONFIRMED: every one of them matches what the unit's screen showed. Byte 34 = active preset 1..6.
- `03 00` + 40 bytes: the status, sent on connect and after each clock change. Byte 1 and 2 firmware (2 is doubled: 5, 8 = v5.04), 3 capabilities (1 ADAT, 2 MADI, 4 Dante), 0D BNC, 0E and 0F MADI 1 and 2, 10 to 13 ADAT 1 to 4, 14 Dante, 15 own clock: the measured rates, 0 = no signal, else rate number + 1. 16 = the rate the unit runs at (0 while it settles). 21 = 0 locked. CONFIRMED with a capture that steps through all nine rates.
- `04 00` + 32 bytes: levels of inputs 1 to 16 and outputs 1 to 16, 0 to 38 steps over a scale of -60 to 0 dBFS. The dB value of each step is not known.
- `05 00`: signal state of the digital inputs and outputs, 0 to 3 per channel.

## Warnings
- On the ADAT only DX, RemoteFish sent `01 02 <index>` (the sample rate command) for its MIDI routing, MADI 96k frame, MADI short frame and BNC termination controls. One stray command left a unit running at 44.1 kHz while the screen said 48 kHz. Do not map those controls to `01 02`; their real commands are UNKNOWN.
- The unit's screen can show a rate it is not running, and RemoteFish sends nothing when you re-pick the value it shows. Send the rate explicitly.
- Clock: only one device may be master. With nothing on the BNC input and the clock set to BNC or ADAT, the Pulse shows "no lock".
- WhiskerMix reads the settings back after changing an option and puts the sample rate back if that moved instead.
- Not known: the dB value of each meter step, `12 00`, `13 00`, Dante specifics.
