# WhiskerMix: what is still missing

Checked on 2026-12-03 against:
- RME Digiface USB User's Guide, TotalMix FX chapters 19 to 24 (printed pages 32 to 61);
- Ferrofish PULSE16 DX User's Guide V2.0f (same manual for the plain Pulse 16, per the owner);
- the approved mockups in `docs/mockups/`.

Status words: **missing** (not there), **partial** (only a button or a stored setting that changes nothing, or only the model).

Nothing in WhiskerMix has been run on the real Digiface USB or Pulse 16 yet.

## Done since the first list
- **Control room:** Recall, Talkback, Listenback, Ext. input, Mute FX, Main fed by (engine, hardware Main mix and buttons), with the Settings, Mixer card driving them.
- **FX tab:** Channel FX and Reverb / Echo.
- **Monitors:** A, B, C and more, with link, the noise level helper, 5.1 HDMI output and key control.
- **Names:** a fresh install starts with I/O names (ADAT 1/2 and so on).
- **Meters:** RMS bar, peak line, held peak, OVR after N full scale samples, the right side of stereo strips, peak or RMS readout twice per second, RMS +3 dB (19.3, 19.6).
- **Loudness:** momentary, short term and integrated LUFS (ITU-R BS.1770-4, EBU Tech 3341 tests 1 and 3 pass), true peak (4x oversampling), correlation, on the playing monitor.
- **MIDI control:** the 22.5 notes and CCs (main volume, Dim, Mono, Talkback, Recall, Speaker B, snapshots, Trim Gains, master mute/solo, faders of all three rows, submix select).
- **Solo and cue:** master mute / solo switch off and back on, exclusive solo, Cue on output strips, Cue/PFL to (Assign), PFL live mode (19.3, 19.5, 19.7.1).
- **Speaker care:** listen checks (L, R, side, swap), polarity, speaker trim, safety limiter per output (software path).
- **Groups:** temporary fader group (Shift-click), 4 stored fader, mute and solo groups (19.3, 19.5.2).
- **Pulse page:** Link pairs and All +20 on the levels (confirmed gain command only).
- **OSC control:** the TotalMix OSC table commands that map to WhiskerMix (pages 1 to 3, setSubmix, setBankStart), with page 1 feedback (faders, dB text, names, mute, solo, monitor buttons; no meter levels).
- **Volume cap:** Settings, Maximum monitor volume (monitor outputs never play louder). A MIDI knob on CC 7 or OSC /1/mastervolume sets the monitor volume.
- **Volume keys (after totalmix-volume-control):** Shift = fine step, Ctrl / Alt left to the desktop, snap to whole steps, Mute key as Dim, a volume pop-up, steps from Settings; OSC faders use TotalMix's measured curve.
- **Submix mode:** faders send to the selected output, Trim, solo in the current mix only, copy / mirror / clear a mix (19.3, 21.2 to 21.4).

## TotalMix FX features still missing or partial
| Area | Feature | Manual | Status |
|---|---|---|---|
| Channels | Narrow strips | 19.3 | missing |
| Channels | Context menu on an input: copy, paste, clear that input's sends | 21.5 | missing |
| Outputs | Output settings: Talkback, No Trim, Loopback per output | 19.3 | missing |
| Control strip | Post FX meters (not on the Digiface either), 2 Row | 19.5.1 | partial: 2 Row is a button only |
| Control strip | Mute groups only in the current submix | 19.5.2 | partial: WhiskerMix mute groups mute on every output |
| Control strip | Layout presets, Sub view, scroll markers | 19.5.3 to 19.5.4 | missing |
| Preferences | FX send follows highest submix / Main Out | 19.6 | missing: WhiskerMix has one FX return bus; option removed |
| Preferences | Lock UI, theme, snapshot "do not load Main volume" | 19.6 | missing (the stored-only switches were removed from Settings) |
| Settings | 2-row inputs | 19.7.1 | partial: stored only |
| Settings | MIDI page (up to 4 remotes, Mackie) and OSC page | 19.7.2 to 19.7.3 | partial: one MIDI input, one OSC remote with page 1 feedback (no meter levels); no Mackie |
| Matrix | Mute and phase shown per cell, mono mode, label menus | 20 | missing |
| Tips | Loopback recording of a submix | 21.6 | partial: through PipeWire ports and the STREAM output, no per-output button |
| Remote | Mackie Control | 22.2 to 22.4 | missing |
| Remote | Cue notes 62 to 64 | 22.5 | missing (cue is not built yet) |
| Remote | OSC feedback (names, faders, meters), TotalMix Remote app | 22.7, 24 | partial: page 1 feedback without meter levels; no TotalMix Remote app protocol |
| DAW mode | DAW mode | 23 | partial: stored only |
| Hardware | Digiface submixes other than Main (Phones and cue in hardware), hardware meters | protocol doc | missing: not decoded yet |

## RemoteFish / Pulse 16 still missing or partial
| Feature | Status |
|---|---|
| Measured external rate and lock state per port (status bar) | missing: state messages not decoded |
| Active preset and MIDI indicator | missing |
| Headphone mute in the app | partial: command probable, no button |
| Partial preset load (only gains, levels or routing) | missing: bit meaning unclear |
| BNC termination, MIDI control source | missing: commands unknown |
| Level meters | partial: experimental, scale and order unchecked |
| Channel names on gains and levels | missing (which mixer name belongs to which Pulse input depends on the routing) |
| PIN lock, power | missing: front panel only in the manual |

Clock source, sample rate, gains, levels, routing matrix, headphone settings, six presets, keyclick and brightness, and backup/restore to a file are already in the app (Pulse 16 page).

## In the mockups, not in the app
- **FX page:** EQ with 4 bands and presets, drive, auto level, expander; chorus on the FX bus; room EQ A/B/C that follows the speaker switch; FX latency and CPU readout.
- **Routing page:** audio device aggregation settings (stored only).
- **Pulse page:** status header (firmware, clock lock, ADAT rates); levels with names; MIDI routing, language and delay compensation.
- **MIDI hub:** clock send and receive (stored only), port sharing.

## Common studio monitor-controller features not covered yet
- **Bass:** sub on/off and bass management.
- **Meters:** goniometer (vector scope).
- **References:** reference track A/B with level matching.
