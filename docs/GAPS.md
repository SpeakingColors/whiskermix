# WhiskerMix: what is still missing

Checked on 2026-12-26 (v0.9.13, additions since then below) against the RME Digiface USB User's Guide (TotalMix FX, chapters 19 to 24), RME's online manual (MIDI Remote), the Ferrofish PULSE16 DX User's Guide (V2.0f and V2.2) and the approved mockups in `docs/mockups/`.

**Run on real hardware so far:** the Pulse 16 page on Windows (a Pulse 16 with firmware 5.04 over a UM-ONE: found, state read, gains, routing, presets, lock and rates shown). The Digiface on Bazzite: found, level meters read; its volume and route writes had no effect yet. Not yet: TotalMix and Mackie units. The rest is covered by tests, by simulated units and by looking at the real window.

## Done in 0.9.16
- No empty bands beside the mixer: a window wider or taller than the mixer gives every page more room (more strips, a larger matrix). Only a window too narrow for its height is corrected. Before, a size set by the desktop (a tile) left grey bands.

## Done in 0.9.15
- Two more icons for speakers: studio monitor and desk monitors.
- Overwriting a snapshot: a disk button on every row, asks once.

## Done in 0.9.14
- **Any number of speakers, one to eight, on any output**, chosen by right-click; letters, the Main mix and the volume follow safely; a speaker can be one mono box. Checked by `tests/speakers_test.cpp` and with real clicks and measured sockets in `tests/speakers_clicks.sh`.
- **Level meter per output**: stereo (default, also on HDMI in 5.1), mono, 5.1. There is no 7.1 yet: WhiskerMix sends six channels at most.
- **Every icon shows**: Noto Emoji comes with the app. Linux drew empty places for colour emoji.
- **A mono output no longer passes sound to another mono output** when nothing is connected to its second channel.
- Not there: two speakers on two different sound outputs of the computer (one HDMI or other output, the rest on the interface).

## Done in 0.9.13
- **No black strip after resizing (Linux).** 0.9.10 to 0.9.12 asked for a size in the middle of a drag; KDE turns that down, and JUCE then ignored every later size report. The proportions are now part of every size hint, WhiskerMix does not resize itself during a drag, and the drawing takes over the size the window really has. Checked with KWin on X11 (drags with pauses, `tests/window_drag.sh`) and on Wayland with 150% scaling (sizes set by the desktop, maximised, half screen).

## Done in 0.9.12
- **Speaker C on Bazzite's Dolby Digital output (TV_AC3)**, automatic, with reconnecting; the HDMI card profile stays off while it is there. Checked with a stand-in: each channel alone, volume, mute, dim, going away and coming back with sound playing (`tests/tv_ac3.sh`, `tv_ac3_late.sh`).
- **Stereo and 5.1 programs are told apart** by the number of channels they really send, so a system that copies stereo to the rear speakers does not make A and B louder.
- Not tried: the real TV_AC3 and its encoder, a real game or film player, Bitwig and Live themselves.

## Done in 0.9.11
- **Speaker C plays on the right HDMI output.** With more than one it took the first in the list; now the one the system used before, else the highest ranked, or your choice in Settings, Devices.
- **5.1 on speaker C** for games and films, folded down on A and B. Checked channel by channel with stand-in outputs (`tests/daw_abc.sh`, `daw_abc_51.sh`); switching a real graphics card to its 5.1 profile was not tried yet.
- **WhiskerMix DAW**, an output and input device for DAWs. A program that keeps putting its direct connection back is asked to use it, and tried again later instead of being given up. Checked on speakers A, B and C with stand-in DAWs over PipeWire and JACK; Bitwig, Live and Fender Studio Pro themselves were not run.
- **Sound report** to copy.

## Done in 0.9.10
- **The window keeps its shape on Linux.** Resizing or snapping could stretch it, with empty space above and below the mixer, and since 0.9.7 the stretched size was remembered. KDE is now told the shape, a stretched size is put right, also a remembered one. Checked with KDE's window manager: `tests/window_shape.sh`.

## Done in 0.9.9
- **A second copy of the mix**, the settings and the snapshots, outside the Flatpak's own folder; used when the first is missing or cannot be read (that file is kept as autosave-damaged.wmix). `start.log` in the data folder says what each start found. The release check now updates over a running copy and also removes the app folder.
- **Menus** File, Edit, View, Mixer, Help in KDE's Global Menu and the Mac menu bar (`src/app/AppMenu.h`, `GlobalMenu.h`, test `tests/menu_host.py`).
- Open: a user reported levels lost at every start with 0.9.8 or older on Bazzite; not reproduced here.

## Done in 0.9.8
- **A DAW on the Digiface goes through WhiskerMix too (Linux).** A program that plays straight to channels 1 and 2 of the interface is led through the first Software playback strip; its other channels stay direct. Checked by `tests/catch_direct.sh` on a real PipeWire with a stand-in Digiface and DAW (session manager 0.4.17), not yet with Bitwig.
- **Stay on top** is a button in the header, and no longer makes the window anew on Linux.
- Enter confirms a rename, Esc cancels.

## Done in 0.9.7
- **The Linux Flatpak keeps everything after quitting:** faders, monitors A, B and C, clock choice, settings, snapshots. 0.9.2 to 0.9.6 wrote them to a folder that Flatpak empties when the app quits. The release check now moves a fader, restarts the installed app and looks for it.

## Done in 0.9.6
- **Clock master stays set.** After a restart or a replug WhiskerMix gives the Digiface the clock source you chose, so two clocks cannot come back by themselves.
- Starting with the computer is now checked inside the real Flatpak; its start entry had Windows line ends, which could keep it from starting.
- **System tray on Linux:** the real cat head, a tooltip and a menu (Open, Quit). It was a dark square.
- The first click on Clock master after the start counts too (it was ignored before).
- **Confirmed on real hardware (Bazzite):** with the Digiface on its own clock and the Pulse on Master the sound dropped out for about a second every few seconds; with Clock master on Pulse 16 it plays.

## Done in 0.9.5
- **Your mix is kept.** Every change is saved within a second and again when WhiskerMix closes. Before, it was saved once a minute and not on closing, so the last changes were lost.
- **Sound gaps in the computer** (Settings, Devices) counts every time the sound came too late. If you hear a cut and the number stays, the cause is behind the computer: interface, cable, converter.
- The Digiface's clock is only read while that page is open.
- Logging out or shutting down closes WhiskerMix in order.

## Done in 0.9.4
- **Linux: closing the window keeps the sound playing**, and WhiskerMix starts with the computer, hidden in the tray. Both can be switched off in Settings, Preferences. Starting it again brings the window back; Ctrl + Q quits.
- **Clock warning:** when the Digiface and the Pulse both make a clock (or both follow), WhiskerMix says so and one click on Clock master sets both.

## Done in 0.9.3
- **Linux: sound connects by itself.** WhiskerMix finds the Digiface (or the interface you choose), connects every output and input, and while it is open the computer's sound plays into the first Software playback strip. Closing it puts your own output back.
- **Speaker C on HDMI** is there from the start on Linux when the computer has an HDMI sound output.
- **The computer mixes** by default on Linux, so faders, A / B / C and every effect work without the Digiface's own mixer, which is no longer touched. **Mixing happens in: Digiface** is experimental: on the first real unit the levels came back, but volume changes did nothing.
- Settings, Devices shows what the Digiface's clock does (source and lock of each input).
- Changing the theme or text size keeps you on the same Settings page. The level numbers above the faders no longer run into each other.

## Done in 0.9.2
- **Linux installs with a double click:** `WhiskerMix.flatpak`. Every release build is installed and opened on a clean machine first. The Studio 87 Gear Updater can install it by itself.
- **Fixed:** the Linux files in the zip had lost their "may run" mark, so install.sh gave "command not found" and the installed app did not start.
- **Digiface permission:** Settings, Devices says when the Digiface is found but closed to you, and copies the one command that opens it.
- Start with the computer works from the Flatpak too.

## Done in 0.9.1
- **Settings text is bigger**, and small text everywhere starts at Large.
- **Darker** only darkens the background: cards, text, buttons and knobs keep their brightness.
- **Mockup:** every page has the same width, scale, header and colours as the app, and taller pages scroll. Settings tabs and Inputs / Playbacks / Outputs can be clicked.

## Done in 0.9.0
- **The mockup's own fonts** (IBM Plex Sans and Mono) come with the app, so text fits the same on every system.
- **Text size** Normal, Large, Larger. **Window size** menu and shortcuts, remembered size and place.
- **Settings tabs** show only their own cards, the MIDI hub page fits the window, the routing matrix uses the free height: no scrolling there in the normal case.
- **System tray, start with the computer, one copy at a time, keyboard shortcuts.**

## Done in 0.8.0
- **TotalMix link checked against RME's own Global OSC table** (21.07.2026): same addresses, numbering and fader curve. New: TotalMix snapshots 1 to 8 from the sidebar, channel names, stereo width, M/S, speaker link, recall volume, a note when stereo pairs differ, and a level that stays put is no longer shown as silence.
- **dB scale** beside every fader sits at the true fader and meter heights. **No black bars** at any window shape, no scrollbar on the Pulse 16 page.
- **The Pulse 16 unit ID is hidden** on screen and in the SysEx log until you click it.
- **Icons** on the app, the installers, the uninstallers and the plugins.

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
| Pulse 16 PIN lock | left out on purpose |
| TotalMix fader, mute and solo groups over the link | the table can switch them, but not say who is in them; WhiskerMix has its own groups |
