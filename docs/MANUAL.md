# WhiskerMix manual

WhiskerMix is a mixer and studio hub by Studio 87 for an RME Digiface USB with a Ferrofish Pulse 16 behind it. It was made for that setup only and has not been run on that hardware yet. Other RME interfaces may work for the audio part and may not for the hardware mixer; you are welcome to try.

## How the mixer works
The mixer is a blend of two things:
- **Hardware mixer**: every input and playback of the Digiface to every output of it is mixed inside the interface, with no added latency: faders, sends, pan, width, M/S, phase, mute, solo, talkback, cue, mono, volumes, dim, monitor A / B / C. The levels come from the Digiface's own meters.
- **Audio on the computer**: strips and outputs without a Digiface channel (DISCORD, STREAM, CHAT MIC, HDMI) and all effects (EQ, dynamics, room EQ, reverb, delay, subwoofer crossover, limiter) run in WhiskerMix through PipeWire on Linux and the system audio on Windows and macOS. **Effects only change sound that passes through the computer**, not what the Digiface mixes by itself (it has no effects chip).
- Do not send a WhiskerMix output such as Main back into the playback pair with the same number on a Digiface: the interface would apply that fader and volume a second time. Use a free pair.
If no Digiface is found the app runs in dry run: every control works, the same messages are prepared, nothing is sent. The toolbar shows which mode you are in.

## Install
See INSTALL.txt in your system's folder.

**Linux:** double click `WhiskerMix.flatpak`, or install it from the Studio 87 Gear Updater. WhiskerMix connects itself to the Digiface, and while it is open the computer's sound arrives on the first Software playback strip (Settings, Devices: Interface, Computer sound plays through WhiskerMix). Other programs can also choose WhiskerMix 3/4 or WhiskerMix Chat as output, and WhiskerMix Stream or WhiskerMix Mic as microphone. Main starts very low: raise it slowly. Closing the window keeps the sound playing (as TotalMix does); start WhiskerMix again or click the cat head in the tray to get the window back, Ctrl + Q quits. It also starts with the computer; Settings, Preferences switches both off. **If the sound drops out every few seconds**, two units make a clock: connect the Pulse on its page, then click the one that should lead in Settings, Devices, Clock master. **Pulse 16** as master is confirmed to work with a Digiface USB on Linux; WhiskerMix sets it again after a restart. Only for **Mixing happens in: Digiface** (experimental) it needs access to the Digiface's own mixer, once: Settings, Devices, Permission, **Copy command**, paste it in a terminal, type your password, unplug the Digiface and plug it back in. With **Mixing happens in: Computer** (the default) nothing of this is needed. The Digiface is switched to the Pro Audio profile by itself, so every channel is its own port. The wm- tools named in this manual come with the script install (folder `without-flatpak`).

## Pages
### Mixer
**POST** (View options, Level meters) shows the input and playback meters after the channel's own effects.
- Four rows like TotalMix: hardware inputs, software playback, hardware outputs, control room (the monitor outputs, phones and cue).
- Fader: drag, mouse wheel, double-click resets to 0 dB. The dB value is under every fader.
- M mutes (red), S solos (yellow). Pan knob above the fader.
- Double-click a channel name to rename it. Names, icons and colours show everywhere (mixer, routing, MIDI hub).
- The wrench opens that channel's settings: stereo link, width, M/S, phase L/R, EQ, dynamics, FX send. The x closes only the panel.
- Main: volume, Dim (-20 dB), Mono, The monitor button cycles through the monitor outputs A, B, C, ... (see Monitor outputs below). Snapshots store the whole mixer under a name; workspaces 1 to 5 are quick slots; Save/Load write .wmix files.
- Undo and redo cover every change.
- **Meters** (as in TotalMix): the bar is the RMS level, the yellow line the peak, the white line the held peak (Settings, peak hold time). Red on top and OVR in the number mean an over: a number of samples in a row at 0 dBFS or above (Settings, 1 to 10). The number above the fader shows the held peak, or the RMS level when View options, RMS is on; it updates twice per second. RMS +3 dB (Settings) makes a full scale sine read 0 dBFS on both.
- **Loudness** (sidebar, under the snapshots, when the window is tall enough): the monitor that is playing, before its volume. M = momentary (0.4 s), S = short term (3 s), I = integrated since the last reset (ITU-R BS.1770-4 gating), TP = highest true peak (turns red above -1 dBTP). The bar is the correlation: right = mono, left (red) = out of phase. Click the panel to reset I and TP. The true peak filter is WhiskerMix's own, so it can read a few tenths of a dB apart from other meters.
- **Master M and S** (sidebar, top): lit while any channel is muted / soloed. Click to switch them all off; click again to switch the same ones back on.
- **Exclusive solo** (Settings, Mixer): only one solo at a time. **Solo mode PFL (live)**: S plays that channel before its fader on the Cue/PFL output and leaves the other outputs alone.
- **C (Cue)** on an output strip: that output's mix plays on the Cue/PFL output (Assign, Cue/PFL to; the playing monitor when none is set). One output at a time; click again to stop.
- **Output right-click menu, speaker care:** Listen check (left on both speakers, right on both, side only, swap), polarity left / right, speaker trim (-12 to +12 dB, after the volume; Recall and link leave it alone) and a safety limiter (-0.3 dBFS, instant attack, protection only). The strip shows what is on (L ONLY, SIDE, POL, T-3, LIM) in orange. These, Cue and PFL run in WhiskerMix's audio path; the Digiface's own hardware mix does not get them (those writes are not decoded).
- **Maximum monitor volume** (Settings, Mixer): the monitor outputs A, B, C never play louder than this, whatever the fader, keys, MIDI or OSC ask.
- **Groups** (sidebar, Groups): Shift-click faders to put them in the temporary fader group (yellow outline); they move together by the same number of dB. Groups, Clear the temporary fader group empties it. Four stored groups each for faders, mutes and solos: store takes what is set now (the temporary group, the channels muted now, the channels soloed now); switching a group on gangs its faders, or mutes / solos its members, and off releases them. Groups are saved with the mix. Unlike TotalMix, a mute group mutes the channel on every output, not only in the current submix.
- **Routing mode SUBMIX** (View options, the default, as in TotalMix): click an output's name to make it the current mix; it gets an orange outline. The input and playback faders then set how much of each channel goes to that output, and a fader at the bottom removes the route. Solo only acts on the current mix. Right-click an output for: use as current mix, copy to, mirror to (copy plus volume and mute), clear. With **TRIM** on, the faders move the channel level for every output instead.
- **Routing mode FREE**: the faders are plain channel faders for every output; per-output levels are set on the Routing page. Solo acts on every output.
- On the Digiface every output has its own hardware mix. Speakers B, C, D ... play the Main mix, as TotalMix's Speaker B does; right-click one, Own mix, to give it its own.
- **Narrow strips**: the small arrow at the bottom right of a strip; the arrow on the narrow strip opens it again. Right-click a strip for the whole row.
- **Right-click an input or playback**: copy, paste or clear its sends, narrow, hide, colour, icon.
- **Right-click an output**: Speaker (see Speakers A, B, C, D ...), Level meter (stereo, mono, or 5.1 with six bars on an output that plays 5.1; stereo shows the louder of front, centre, sub and rear on each side), Talkback reaches this output, No Trim (channel faders do not change this mix), Room EQ, Subwoofer output, colour, icon, narrow, hide.
- **2 ROW** (View options): inputs and playbacks side by side. **2-row inputs** (Settings, Mixer views): the inputs wrap onto a second line.
- **Layout presets** (sidebar): six stored layouts (hidden and narrow strips, closed rows, 2 ROW), all strips, and the Sub view that shows only the strips of the current mix.
- **Snapshots** hold the whole mix, routing included, and are kept on disk. Click loads one (Undo brings back the mix you had). The small disk next to a snapshot overwrites it with the current mix: click it once, it asks "Overwrite?", click again. Right-click renames, deletes or overwrites. Store always makes a new one. Settings: Snapshots keep the monitor volumes. Snapshots made before 0.6 have no routing in them: store them again once.
- **Lock the mixer** (gear menu): strips cannot be moved by accident; the control room, snapshots and remotes still work.
- **Subwoofer** (right-click a monitor): choose the output that feeds the sub, the crossover (40 to 150 Hz, 24 dB per octave) and the level. The sub follows that monitor's volume, dim and mute. Runs on the computer.
- **Vector scope**: the small button in the corner of the loudness panel. Upright line = mono, wide cloud = wide stereo, flat line = out of phase.
- **DAW mode** (gear menu, Operational mode): every playback goes to the output with the same number at 0 dB and the inputs are not mixed. Your mix is kept and comes back in Full mode.

### Routing
Inputs and playbacks on the rows, outputs on the columns. Tap a square to route, drag up or down for the level. Right-click a square to mute that route or invert its phase (M and the phase sign show it). Right-click a name for its whole row (copy, paste, clear) or column (copy to, clear, every playback at 0 dB). A pale square means that monitor plays the Main mix; editing it gives the monitor its own mix. The Cables view shows the active routes.

**Mono** splits every square into four: the top row is the left side of the channel, the bottom row the right side; the left column is the left side of the output, the right column the right side. Tap a quarter to switch that one connection.

### MIDI hub
Every MIDI device in one place: name, colour, icon, channel, in and out port, clock, filters (PC, CC, transport, SysEx). Snapshots recall a whole MIDI setup. **Clock:** set the clock master to Send; its clock, start and stop go to every device set to Receive. The live log shows the last 10 minutes; filters narrow it. The debug report is anonymised and nothing is sent anywhere by itself.

### Pulse 16
Controls a Ferrofish Pulse 16 over DIN MIDI (SysEx) through any class compliant MIDI interface; RemoteFish is not needed and must be closed because it holds the port.
1. Connect the Pulse MIDI in and out to your interface (OUT of the interface to IN of the Pulse, and back).
2. Press Find Pulse (or pick the ports and press Connect). The page shows what the unit reports: gains, levels, routing, clock, rate, headphones, active preset. The unit ID contains the serial number, so it stays hidden until you click it; the log shows -- in its place.
3. Clock: one master only. With the Pulse on Master, set the Digiface to follow its ADAT input. Never set both to follow each other.
4. The Pulse screen can show a rate it is not running: Resend sends it again.
5. Routing: rows are output blocks, columns are input blocks, one source per row.
6. Presets 1 to 6 live in the unit. Save overwrites the slot and asks twice. Headphone volume is not part of a preset.
7. Backup now writes the whole setup as text (Text shows it), To file saves it; Restore or From file sends a saved backup back to the unit. SysEx log opens over the lower cards.
8. The line under the header shows what the unit measures: firmware, lock, the rate it runs at and the rate on BNC and each ADAT input. "no signal" on an ADAT input means nothing arrives there.
9. Load offers the whole preset or only the gains, the levels or the routing. If the unit changes more than you asked for, WhiskerMix puts the rest back and says so.
10. Unit settings (MIDI routing, BNC termination, MADI frames, delay compensation, language, key click, brightness) show what the unit reports. After a change WhiskerMix asks the unit again and tells you whether it took.
11. Level meters beside the faders are the unit's own, -60 to 0 dBFS; the steps in between are a guide.

### FX
Per channel, click the FX button on the strip: the FX panel opens beside the channel. Fourteen FX: EQ (low cut, low, mid, high), Dynamics (compressor with gain reduction meter), Reverb, Echo, Chorus, Phaser, Flanger, M/S (on a linked pair), MB Comp (3 bands), Limiter, Purr Trio (Drive, Transistor, Fuzz) Opto (LA-2A style), Expander (a gate at high ratio and range) and Auto level (a slow gain rider). Each has its own On/Off, four knobs and IN/OUT meters; lit buttons in the chain row are on. Off means bypassed: the FX is not run, the sound passes untouched and its meters go idle. Channel settings (wrench) start closed. FX bus: reverb, delay and pitch shift with sends from every strip. All of it runs on the computer; the Digiface has no DSP.

The FX page shows the EQ (four bands and low cut, with presets) and the compressor of the selected channel, or the **room EQ** of any output: pick it in the list. Every monitor has its own room EQ, so it follows the A / B / C switch. The top line shows the delay the channel's FX add (only the limiter's lookahead does) and how much of the processor the mixer uses. Reverb, Echo and Chorus sit on the output marked FX return, where every FX SEND knob goes.

### Settings
Channel layout (names, icons, colours, stereo, hide), mixer preferences, theme (Dark, Darker, Light, High contrast), devices, remote control (Mackie, OSC), text size, tray and start at login, tooltips on or off, autosave. MIDI filters are on by default.

## Window
- **Size:** drag any edge or corner (a wider window shows more channels), use the % button at the top (60 to 200%, or Fit the screen), or press Ctrl with plus, minus or 0. Size and place are remembered. Click a wood cheek for 100%.
- **Text size** (Settings, Preferences): Normal, Large (the standard) or Larger. It makes the small text bigger and leaves the layout as it is.
- **Keyboard:** Ctrl + Z undo, Ctrl + Shift + Z or Ctrl + Y redo, Ctrl + S save, Ctrl + O open, Ctrl + 1 to 6 the pages, F10 to F12 speakers A, B, C. The gear menu shows the list. On a Mac use Cmd.
- **Keep running when the window is closed** (Settings, Preferences): the sound and the links go on and WhiskerMix sits in the system tray. If your desktop shows no tray icon, start WhiskerMix again and the window comes back.
- **Start with the computer** (Settings, Preferences): opens WhiskerMix at login, hidden in the tray when the option above is on. The Flatpak cannot set this by itself: add WhiskerMix to your desktop's own autostart list.
- Only one copy runs at a time; a second start brings the first window to the front.

## Updates
The Settings page has a button that opens the GitHub page where new versions are listed.

## Support
Free and open source (AGPL-3.0). Issues and pull requests on GitHub. If it helps your music, a coffee on Ko-fi (studio87) keeps it coming.


## Monitor outputs (A, B, C, ...)
Design phase. Everything here is covered by the core tests; the app screens were edited but not built or run, and nothing was tried on real hardware.

- **Speakers A, B, C, D ...** You choose how many there are, from one to eight, and which output is which. Right-click any output, Speaker:
  - "Speaker D" makes it the next speaker. "instead of" replaces the speaker that has the letter, "swap with" trades letters between two speakers.
  - "Not a speaker" takes it out; the letters close up, so without B, C becomes B. One speaker has to stay.
  - "One mono speaker" plays left and right together on a single socket, to check a mix on real mono hardware. The other socket is free for another output.
  - The Main mix always belongs to A and moves along when another output becomes A. An output that stops being a speaker starts silent, with an empty mix. A new speaker is never louder than the one that plays. Undo brings everything back.
  - Assign in the side bar does the same from a list, and sets the phones and the cue.
- Speakers can be on any socket of the interface; one of them can be on HDMI (TV, receiver) or another sound output of the computer.
- Each monitor is either a Digiface output pair or a software "System out" (for example the HDMI output of the graphics card going to an AV receiver). A System out shows up as WhiskerMix output ports in PipeWire; link those ports to the HDMI sink with your patchbay or `pw-link` (the exact port names are not checked here, read them with `pw-link -o` and `pw-link -i`).
- Exactly one monitor plays at a time. The monitor button in the sidebar steps A, B, C and back to A. On the Digiface hardware, the selected monitor keeps its volume and the other hardware monitor outputs are written as 0; when a software monitor (such as the HDMI one) is selected, both hardware monitors are silent.
- Volume, mute and dim act on the selected monitor. The dim amount is shared. Linked monitors move by the same amount.
- **Link volumes** (sidebar button): moves every monitor by the same number of dB, so the differences you set between them stay. Set each monitor to the same loudness once (for example with a pink-noise level), switch link on, and from then on one volume key or fader changes all of them together while you compare a mix across A, B and C.
- **Keyboard control.** WhiskerMix reads text commands from a pipe (`$XDG_RUNTIME_DIR/whiskermix/control`) and `tools/wm-monitor` writes to it: `wm-monitor vol+`, `vol- 0.5` (optional step in dB, 0.1 to 12; without one, the step from Settings, Volume keys), `vol+ fine` (the fine step), `mute`, `dim`, `link`, `next`, `prev`, `a`, `b`, `c`, `d`. Bind keys to these commands in your desktop: in KDE, System Settings, Shortcuts, Add Command, enter the full path of `wm-monitor` with the argument, then record the key. The media keys of a keyboard (volume up and down, mute) already have a default action in KDE; remove or replace that shortcut or the system volume changes too.
- **Key listener (works in the desktop and in Steam Gaming Mode).** WhiskerMix also reads the keyboard's input events directly, so mapped keys work without a desktop shortcut system (Gaming Mode has no documented way to bind global hotkeys). By default the volume keys and mute change the selected monitor (`vol+`, `vol-`, `mute`). To change what a key does, make `~/.config/whiskermix/keys.conf` with one rule per line, for example `KEY_VOLUMEUP = vol+ 1`, `F5 = link`, `KEY_F7 = a`, `KEY_F8 = b`, `KEY_F9 = c`. Keys can be KEY_ names, F1 to F12 or numbers; lines starting with `#` are comments. Holding a volume key repeats it. Needs read access to `/dev/input/event*` for your user (usually the `input` group; see the Bazzite documentation page about adding a user to a group). The keys also still reach the system, so the system volume may change at the same time; use the keyboard's own Fn behaviour to choose which keys are media keys. The listener was tested with simulated events only.
- **Volume keys like totalmix-volume-control.** These follow the Windows tool [totalmix-volume-control](https://github.com/fgimian/totalmix-volume-control) by Fotis Gimian (MIT licence, see THIRD_PARTY_NOTICES.md). Settings, Volume keys:
  - **Volume key step** (2 dB) and **Fine step** (1 dB): hold Shift with a volume key for the fine step.
  - **Ctrl or Alt + a volume key** is always left to the desktop, so it can keep the Linux volume (see the KDE steps below).
  - **Snap to whole steps** (on): -13.3 dB up by 2 gives -12, then -10.
  - **Mute key**: Mute or Dim (the Windows tool uses Dim).
  - **Volume pop-up** (on): the monitor's volume in the top-left corner of the screen for 2 seconds, orange while dimmed, also when WhiskerMix is behind other windows. It may not show over a game in Steam Gaming Mode.
  - Going up never passes the Maximum monitor volume.
- **KDE: plain volume keys for WhiskerMix, Ctrl + volume keys for Linux** (the Windows tool's layout). Steps, not yet tried on Bazzite, so the names may differ slightly:
  1. System Settings, Keyboard, Shortcuts.
  2. Search "volume". Under Audio Volume, open Increase Volume.
  3. Remove the Volume Up shortcut and record Ctrl + Volume Up instead.
  4. Do the same for Decrease Volume (Ctrl + Volume Down) and Mute (Ctrl + Mute).
  5. If there are Increase / Decrease Volume by 1% entries on Shift + volume keys, clear them too, so Shift stays WhiskerMix's fine step.
  6. Apply. Plain keys now move only the WhiskerMix monitor; Ctrl + key the Linux volume.
- **Matching loudness (noise button).** The sidebar noise button plays pink noise (-20 dBFS RMS before the monitor volume) on the monitor that is playing, through that monitor's own volume, for at most five minutes. Switch between A, B and C and set each monitor's volume until a sound level meter reads the same; then switch link on. Start with the volume low.
- **The HDMI speaker and 5.1 (Linux).** It is speaker C at the start. Settings, Devices, "HDMI speaker plays on" picks the output; Automatic takes a Dolby Digital output such as Bazzite's TV_AC3 when it is there, else the HDMI output your system used before, else the one it ranks first. It reconnects by itself when an output goes or comes back. While TV_AC3 is there WhiskerMix never touches the graphics card's HDMI profile.
- **How 5.1 gets in.** As soon as it has six channels, the system's sound output is "WhiskerMix Computer 5.1" (node name `whiskermix-surround`), so games and films find six channels. They arrive on three strips: front, centre with sub, surround. Stereo programs are led to the stereo "WhiskerMix Computer" (ADAT 1/2) by themselves, also when the system copies stereo to six channels. "HDMI speaker in 5.1" can be Off, or "HDMI card" for a receiver that takes six plain channels.
- **How 5.1 gets out.** On C each speaker gets its own channel, and volume, mute and dim act on all six; the C strip shows six thin meters (front left, front right, centre, sub, rear left, rear right). "Stereo on C also from the rear speakers" plays stereo 3 dB lower from the rear; 5.1 is not touched. A and B get 5.1 folded down: centre and rear 3 dB lower, no sub, and the safety limiter stands by so it never clips. Film players decode Dolby and DTS themselves; passing the coded sound on goes around every mixer.
- **Check the speakers through WhiskerMix.** Select C, then in a terminal: `export PIPEWIRE_NODE=whiskermix-surround; speaker-test -D pipewire -c 6 -t wav -l 1; speaker-test -D pipewire -c 6 -t sine -f 50 -s 6; unset PIPEWIRE_NODE`

- **A second 5.1 output by hand.** In Assign, a speaker offers "System out 5.1 (HDMI surround)": three stereo outputs, FL/FR, FC/LFE and SL/SR, that follow one monitor's volume, mute, dim and switching. Run `tools/wm-hdmi` with WhiskerMix open: it lists your HDMI sinks from `pw-link -i` and prints the `pw-link` commands for the stereo or 5.1 output (add `--apply` to create the links). Stereo material on FL/FR is played by the receiver with its own surround mode (your Sony does this by itself); anything you route to the FC/LFE or SL/SR strips plays on those speakers. Games that already send 5.1 straight to the HDMI sink do not pass through WhiskerMix; selecting monitor C only silences the Digiface outputs. The 5.1 output, the stereo System out and `wm-hdmi` were tested without a real PipeWire (the script against a stub of `pw-link`); the real port names depend on your card profile.
- **Digiface clock.** Settings, Devices: "Clock master" and "Pulse on Digiface input". Changing them sets the Digiface clock source through the kernel driver (Internal, or follow the chosen optical input) and, when the Pulse is connected on its page, the Pulse clock source and rate; the new master is always set first. The result is shown in the Clock note. `tools/wm-digiface-clock` does the same from a terminal (`internal`, `input N`, `format N adat|spdif`, `status`). See docs/ROUTING.md.
- **Check and repair.** `wm-doctor` checks the USB rule, access to the Digiface, the kernel driver, the clock, PipeWire and its PulseAudio and JACK interfaces, and key access, and says what is wrong; `wm-doctor --fix` installs the USB rule again and switches the Digiface to the Pro Audio profile. Tested against a stand-in system only.
- **Logitech MX Keys:** which key sends which media key name, and whether a key needs Fn, depends on the keyboard's Fn lock. To make the top row act as media keys by default and the F1 to F12 numbers only with Fn held, use the Fn lock of the keyboard (on many Logitech keyboards a key combination toggles it; check the keyboard's own guide) or the Solaar program, which has a "Swap Fx function" setting for supported Logitech keyboards. Whether your exact MX Keys model is supported by Solaar was not checked. Use the KDE shortcut recorder to see which key name each key sends before you bind it.
- The command pipe works on Linux and macOS only. Nothing here was run on real hardware or in a built app yet (the screens were edited but not built in the test environment); the parser, the pipe, the volume link and `wm-monitor` were tested.
- Level matching between the outputs (the AV receiver path usually plays at a different loudness than the studio monitors) is not done: each monitor has its own volume.

## Streaming, calls and Bluetooth
Design phase. The pieces below were tested with stand-in commands and in the test build; none of it has run on a real system with PipeWire and the hardware yet.

- **Virtual devices.** The installer can add four devices that other apps see as normal audio devices: "WhiskerMix Stream" and "WhiskerMix Mic" (inputs an app can record) and "WhiskerMix Computer" and "WhiskerMix Chat" (outputs an app can play to). They come from `~/.config/pipewire/pipewire.conf.d/20-whiskermix-devices.conf`.
- **Strips and outputs for them.** The default layout has a DISCORD playback strip and two software outputs, STREAM and CHAT MIC. Nothing is routed to STREAM or CHAT MIC at first: on the Routing page send to each one exactly what should go there.
- **Loopback for streaming.** Route everything the stream should hear to STREAM (music, your microphone, the DISCORD strip if viewers should hear the call). In OBS or any other app choose "WhiskerMix Stream" as the audio input.
- **Calls (Discord and others).** In Discord set the input device to "WhiskerMix Mic" and the output device to "WhiskerMix Chat". Route your microphone strip (for example ART VC) to CHAT MIC. The other people arrive on the DISCORD strip, which plays to Main like any strip. Do not route DISCORD to CHAT MIC, or the others hear themselves.
- **Bluetooth headsets and microphones.** They are ordinary PipeWire devices. Add a rule to `~/.config/whiskermix/links.conf`, for example `bus:PH 33/34 -> node:bluez_output` (headset hears the PH output) or `node:bluez_input -> strip:IN ADAT 16` (headset microphone into a strip); `wm-links list` shows the names while the device is connected. A headset microphone usually switches the headset to its low-quality call mode; that is how Bluetooth works, not something WhiskerMix changes.
- **Links that come back.** `wm-links apply` makes every link in the rules file; the `whiskermix-links` user service (installed with the virtual devices) repeats that every few seconds, so devices that connect later are wired up by themselves. `wm-links init` writes the default rules.
- **System audio.** Apps play into the mixer when their output device is "WhiskerMix Computer" (it feeds the first playback strip, ADAT 1/2). For games and films in 5.1 see "The HDMI speaker and 5.1".
- **Your mix is kept twice.** Every change is saved within a second, with a second copy in ~/.config/WhiskerMix-safe-copy (Flatpak) or in the safe-copy folder beside your settings. Settings, General, "Your mix" says when. To start from nothing, delete that folder and the app data.
- **Menus in the top bar.** On KDE add the Global Menu widget to a panel to see File, Edit, View, Mixer and Help there; on a Mac they are in the menu bar.
- **A DAW on the interface.** A DAW that plays straight to the Digiface (Bitwig with the Digiface as its device) goes through WhiskerMix too: channels 1 and 2 arrive on the first playback strip, so Main and the volume keys work on them, and its other channels stay direct. Switch: Settings, Devices, "A DAW on the Digiface goes through WhiskerMix too". When WhiskerMix closes, the DAW is silent until it opens its sound device again, so the speakers never jump to full level.
- **WhiskerMix DAW.** A device for DAWs, as output and as input: it has the channels of your interface. Channels 1 and 2 go through the mixer (A, B, C, Main, volume keys), 3 and up go straight out, and every input of the interface comes in on its own number. Pick it as output and as input. A DAW that does not list it can stay on the Digiface: the switch above does the same for channels 1 and 2.
- **Sound report** (Settings, Devices): Copy puts a text on the clipboard that says what plays where. Useful when something is silent. Serial numbers are left out and nothing is sent.

## MIDI remote control
Works like TotalMix FX MIDI control (Digiface USB User's Guide, chapter 22.5). Pick the ports in the gear menu, **MIDI remote 1 to 4** (input, and output for lights and motors); that also turns MIDI control on.

| Message (MIDI channel) | Does |
|---|---|
| CC 7 (ch 1) | Volume of the monitor that is playing (linked monitors follow) |
| Note 93 (ch 1) | Dim |
| Note 42 (ch 1) | Mono |
| Note 94 (ch 1) | Talkback |
| Note 95 (ch 1) | Recall |
| Note 50 (ch 1) | Speaker B: next monitor (A, B, C, ...) |
| Notes 54 to 61 (ch 1) | Load snapshot 1 to 8 (the snapshot list, in order) |
| Note 62 / 63 to 66 (ch 1) | Cue Main Out / Cue Phones 1 to 4, again = off |
| Note 45 (ch 1) | Trim Gains on/off (all channels) |
| Note 44 / 43 (ch 1) | Master Mute / Master Solo: all off, press again for the same ones on |
| CC 102 to 117 (ch 1 to 4) | Hardware input faders 1 to 64 (16 per channel) |
| CC 102 to 117 (ch 5 to 8) | Playback faders |
| CC 102 to 117 (ch 9 to 12) | Output faders |
| CC 102 (ch 13) | Trim Gains on/off |
| CC 104 + n (ch 13) | Make output channel n + 1 the current submix (104/105 = 1/2) |

- Notes act on Note On; a release (Note Off or velocity 0) does nothing.
- Input and playback faders always set the send to the current submix, as in TotalMix; a channel with Trim on moves its channel fader.
- Fader numbers count the strips of a row in order; a stereo strip takes two numbers.
- Values: 0 = off, 104 = 0 dB, 127 = +6 dB (from the manual's examples). In between WhiskerMix uses its own curve, linear in dB (1 = -60 dB). TotalMix's exact curve is not documented.
- The manual's rule (16 faders per MIDI channel) and one of its examples ("B1 6A 0 = input 5") disagree; WhiskerMix follows the rule.
- Tested with the unit tests only, not with a MIDI controller yet.

### Mackie Control
On by default for the MIDI remotes (Settings, Remote control). The unit must be in Mackie Control mode. Elements as RME documents them for TotalMix FX:

| Element | Does |
|---|---|
| Faders 1 to 8, master | Volume in the current submix, Main Out |
| V-Pots, press | Pan, centre |
| MUTE, SOLO, SELECT 1 to 8 | The same on the strip (SOLO on the output row = cue) |
| REC 1 to 8 | Choose the submix |
| BANK / arrows left, right; CHANNEL or REWIND / FAST FORWARD | Move the eight faders by 8 or by 1 |
| ARROW up, down | Row: inputs, playbacks, outputs |
| STOP, PLAY, RECORD, PAN, FLIP | Dim, Talkback, Recall, Mono, Speaker B |
| EQ, PLUG-INS, DYN | Master Mute, Master Solo, Trim Gains |
| F1 to F8, F9 to F12 | Snapshots 1 to 8, Cue Main Out and Phones 1 to 3 |

Lights, motor faders, pan rings, meters and the display follow the mixer when an output port is chosen. Built from the documentation; not tried with a real unit yet.

## Phone remote
Settings, Remote control, Phone remote. Open the address shown there on any phone or tablet in your network and type the six digit code. You get the monitors (volume, A / B / C, dim, mono, talkback, recall), every mix with its faders, mute, solo and meters, and the snapshots. Nothing to install; off by default. The connection is not encrypted, so use it on your own network only. If the page does not open, the computer's firewall blocks the port (8087).

## Windows and macOS: control the Digiface through TotalMix
RME's driver holds the hardware there, so WhiskerMix works it through TotalMix FX 2.1 or later. Your TotalMix mix is read first and taken over: nothing changes when you switch it on. The mix WhiskerMix had is kept as the snapshot "Before TotalMix".
1. TotalMix: Options, Settings, OSC. Pick a free Remote Controller and tick In Use.
2. Address 127.0.0.1, port incoming 7002, port outgoing 9002, Mode: Global OSC.
3. Details: tick Send changes, Send status and Send Level Messages.
4. Options menu: tick Enable OSC Control.
   Also switch "Follow Submix" off for this remote, as RME advises for Global OSC.
5. WhiskerMix: Settings, TotalMix link, Control the hardware through TotalMix. The state line should say "linked".

Faders, volumes, mutes, solo, pan, phase, dim, mono, talkback, Speaker B, Link, recall volume, stereo width, M/S, Loopback and the meters then go both ways. **TM 1 to TM 8** in the sidebar load TotalMix's own snapshots, the lit one is active. Settings, TotalMix link, can also take the channel names from TotalMix. If a channel is stereo on one side and mono on the other, the state line says which. Dim level and external input gain are read from TotalMix and set there. While linked, TotalMix does the mixing: WhiskerMix's own effects, room EQ and reference track are not heard. Tested here against a simulated TotalMix, not yet a real one.

## One program per strip (Windows 10 2004 and later)
Right-click a playback strip, Sound of a program, and pick a program that is playing. Its sound feeds that strip. The program also keeps playing to its own output, so give it an output nobody hears (Windows settings, Volume mixer). On Linux, PipeWire does this without a trick (see Streaming, calls and Bluetooth).

## Reference track
**REF** in the control room plays a finished song on the monitors instead of the mix, at the same loudness. The first click asks for a file (WAV, AIFF, FLAC, OGG, MP3); then each click switches between mix and song. Right-click: loudness match, trim, jump, remove. The match uses the I (integrated) loudness of your mix: click the loudness panel to measure anew, and play a loud part first.

## OSC remote control
Turn it on in the gear menu (Enable OSC control) or Settings, Remote control; Settings also has the UDP port (7001 by default, as in TotalMix). WhiskerMix follows RME's OSC table for TotalMix FX (OscTableTotalMix_121020, from RME's download archive) and sends page 1 back (OSC feedback, on by default): the bank's fader positions with their dB text, names, pan, mute and solo, the submix name, the monitor volume and the monitor buttons. Feedback goes to the device that last sent OSC, on "OSC port out" (9001 by default, as in TotalMix); set that as the remote's incoming port. Meter levels are not sent (RME's table does not describe their scale), nor pages 2 and 3. The dB text follows what TotalMix was seen sending ("-12.1 dB", "-oo" for off); above 0 dB WhiskerMix writes "+3.0 dB", which was not seen from TotalMix. While OSC is on, any device on your network that reaches the port can control the mixer.

| Address | Does |
|---|---|
| /1/busInput, /1/busPlayback, /1/busOutput | Choose the row the faders control |
| /1/bank+ /1/bank- /1/track+ /1/track- | Move the bank by 8 strips or by 1 |
| /1/volume1 to /1/volume8 | Fader of strip 1 to 8 of the bank (send to the current submix; volume on outputs) |
| /1/pan1 to /1/pan8 | Pan, 0 to 1 (0.5 = centre) |
| /1/mute/1/1 to 8, /1/solo/1/1 to 8 | Mute, solo (on outputs: Cue), value 0 or 1 |
| /1/mastervolume | Volume of the playing monitor |
| /1/mainDim, mainMono, mainTalkback, mainRecall, mainSpeakerB, mainMuteFx, mainExtIn | Control room buttons (value 1) |
| /1/globalMute, /1/globalSolo, /1/trim | Master mute / solo, Trim Gains (value 1) |
| /2/volume, pan, mute, solo, phase, phaseRight, cue | The first strip of the bank |
| /3/reverbEnable, /3/echoEnable, /3/undo, /3/redo | Reverb / echo on the FX bus, undo, redo |
| /setSubmix n, /setBankStart n | Current submix, first strip of the bank (single-channel numbering from 0) |

- The fader curve is not in RME's table. WhiskerMix uses TotalMix's curve as measured by the totalmix-volume-control project (MIT): 1 = +6 dB, 0.634 = -6 dB (linear in dB between), a curve below that down to -65 dB near 0; 0.817 = 0 dB. Its tests pair these values with the dB text TotalMix sends back (0.1996 = -38.2 dB). A value of 0 is off.
- **Meter levels** (Settings, OSC meter levels): /1/level1Left to /1/level8Right, 0 = -60 dBFS to 1 = 0 dBFS, evenly in dB, and the same with "Val" as text ("-6.5 dBFS"). RME does not describe its own 0 to 1 scale, so use the text where you can.
- **Global OSC** (the addressing of TotalMix FX 2.1, used by newer Stream Deck and Companion modules) works on the same ports: /mix/in/0/0/faderlin, /output/0/volume, /input/2/mute, /controlroom/dim, /level/in/0 in dBFS. WhiskerMix answers in the form the remote uses.
- Not handled: select, names, gain, phantom, loopback, stereo, width, sends, reverb and echo parameters.
- Checked here with test packets sent to the running app (and the feedback read back); not yet with TouchOSC.
