# WhiskerMix: what is still missing

Checked on 2026-12-22 (v0.6.0) against the RME Digiface USB User's Guide (TotalMix FX, chapters 19 to 24), RME's online manual (MIDI Remote), the Ferrofish PULSE16 DX User's Guide V2.0f and the approved mockups in `docs/mockups/`.

**Nothing in WhiskerMix has been run on the real Digiface USB, Pulse 16 or a Mackie unit yet.** Everything below "Done" is covered by tests and by looking at the real window.

## Done in 0.6.0
- **Digiface hardware mixer rewritten:** every output has its own hardware mix, routes no longer replace each other, signed gains; width, M/S, mono, phase, cue, PFL and talkback in hardware. **Hardware meters** for inputs, playbacks and outputs.
- **Mixer:** narrow strips, 2 ROW, 2-row inputs, layout presets, Sub view, input menu (copy, paste, clear sends), output menu (Talkback, No Trim, colour, icon, narrow, hide), lock, DAW mode, mute groups in the current submix, monitors B to E play the Main mix.
- **Snapshots:** include the routing, stored on disk from the sidebar too, overwrite, rename, delete, option to keep the monitor volumes.
- **Matrix:** mute and phase per route, row and column menus.
- **Remote:** Mackie Control with feedback, four MIDI remotes, cue notes 62 to 66.
- **Sound:** 4-band EQ with presets, room EQ per output, subwoofer crossover, expander, auto level, chorus on the FX bus, limiter lookahead, vector scope, FX delay and processor readout.
- **MIDI hub:** clock from one master to the others.

## Needs the real units
| What | Needed |
|---|---|
| First run on the Digiface USB: does Linux let WhiskerMix take the mixer interface next to the audio driver | the unit on Bazzite |
| Outputs other than Main and Main B in hardware | follows the decoded rule; one capture with another submix, or the first run, confirms it |
| How many routes the Digiface holds | first run (WhiskerMix says when some do not fit) |
| Mono hardware outputs | a capture of the INSERT fader |
| Pulse 16: MIDI routing, BNC termination, MADI frames, delay compensation | candidate commands exist, never tried: to be tested one at a time on the unit |
| Pulse 16: external rate and lock, active preset, MIDI indicator, partial preset load, meter scale | captures, see `docs/PULSE16-PROTOCOL.md` |
| Mackie Control, OSC and MIDI remotes on real controllers | a controller |

## Not built
| What | Why |
|---|---|
| Per-app virtual channels on Windows and macOS | needs its own signed audio driver; Windows captures one output instead, Linux has it through PipeWire |
| Digiface hardware control on Windows and macOS | RME's driver holds the unit there |
| Loopback button per output | on Linux every output is a port other apps can record; elsewhere it needs the driver above |
| OSC meter levels | RME's table does not describe the scale |
| TotalMix Remote app protocol | not documented |
| Matrix mono mode | split a strip (ST) to route its two sides apart |
| Post FX meters | the Digiface has no effects either |
| Themes | one look, the approved mockup |
| Reference track A/B with level matching | not started; External input with its gain does the job for a player |
| Pulse page: language, PIN lock | front panel only |
