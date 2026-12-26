<p align="center"><img src="assets/whiskermix-logo.svg" width="120" alt="WhiskerMix logo"></p>

# WhiskerMix

<p align="center"><a href="https://ko-fi.com/studio87"><img src="https://raw.githubusercontent.com/SpeakingColors/.github/main/assets/kofi-banner.svg" alt="Support Studio 87 on Ko-fi" width="440"></a></p>

A TotalMix-style mixer and studio hub for Linux, by Studio 87. Made for one setup: an **RME Digiface USB** with a **Ferrofish Pulse 16** behind it on ADAT (the Pulse 16 and Pulse 16 DX share one manual). Mixer, routing, MIDI hub, Pulse 16 control page, built-in FX. Free and open source. On Windows and macOS it controls the Digiface through TotalMix FX 2.1 or later.

<p align="center"><img src="docs/screenshot.png" alt="WhiskerMix editor" width="900"><br><sub>The real window, rendered from the app. It matches the approved mockup in docs/mockups.</sub></p>

**Manual:** [PDF, opens in the browser](https://github.com/SpeakingColors/whiskermix/blob/main/docs/whiskermix-manual.pdf)

## What to expect
- **Made only for the Digiface USB and the Pulse 16, and not yet run on them.** No promise it works with anything else. Other RME interfaces may work for the audio part and may or may not for the hardware mixer; you are free to try and to report what you see.
- **The mixer is a blend.** Everything between the Digiface's inputs, playbacks and outputs is mixed in the Digiface itself over USB (faders, sends, pan, width, mute, solo, cue, volumes, monitors A, B, C), with its own meters. Effects and software strips run on the computer; effects do not touch what the Digiface mixes by itself.
- **Like TotalMix FX, plus:** room EQ per monitor, subwoofer crossover, loudness and vector scope, 14 channel effects, more than two monitors, reference track, phone remote, themes, Mackie Control, OSC (classic and Global), MIDI hub. What is missing is in [docs/GAPS.md](docs/GAPS.md).
- **Pulse 16** is controlled over DIN MIDI SysEx through any class compliant MIDI interface. RemoteFish is not needed.
- Status: test builds. The hardware mixer code is built from captures and unit tests; the first run on real hardware is still ahead (see the roadmap).

## Download
Releases carry one zip with a folder per system (linux, windows, macos), each with an installer, INSTALL.txt and the manual. On Linux double click `WhiskerMix.flatpak`, or let the Studio 87 Gear Updater install it. Pre-releases are test builds.

## Docs
- [Manual](docs/MANUAL.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Digiface USB protocol notes](docs/DIGIFACE-PROTOCOL.md) and [Pulse 16 protocol notes](docs/PULSE16-PROTOCOL.md): what is decoded, what is still missing, and which captures would help
- [Routing, clock and sample rates for Digiface + Pulse on ADAT](docs/ROUTING.md)
- [Routing for the Digiface USB and Pulse 16](docs/ROUTING-RME-FERROFISH.md): channel counts, S/MUX, what is documented, assumed or untested, and what Linux can do
- [Interactive mockups](docs/README.md)
- [Roadmap](ROADMAP.md)

## Help fill in the protocol
If you own a Digiface USB and Windows, short USBPcap captures of the vendor mixer doing one thing at a time (a fader with another submix selected, a mono output fader) would complete the hardware part. The wish list is at the end of [docs/DIGIFACE-PROTOCOL.md](docs/DIGIFACE-PROTOCOL.md). Open an issue with the capture attached and a one-line note of what you did.

## Build
Core (no dependencies): `sh tests/run.sh`. App: CMake, JUCE 8 in `third_party/JUCE`, `-DWM_BUILD_APP=ON`; Linux needs `libpipewire-0.3-dev` and `libusb-1.0-0-dev`. Windows and macOS: add `-DWM_WINDOWS_TEST=ON` (JUCE audio, no USB).

## License
AGPL-3.0-or-later, see [LICENSE](LICENSE). The cat head logo is Studio 87's own artwork and not part of that licence.

The volume keys and the OSC fader curve follow [totalmix-volume-control](https://github.com/fgimian/totalmix-volume-control) by Fotis Gimian (MIT), see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Not affiliated with or endorsed by RME, Ferrofish or any other maker named here. All trademarks belong to their owners.

## Support

<p align="center">
  <a href="https://ko-fi.com/studio87"><img src="https://img.shields.io/badge/Support_Studio_87-on_Ko--fi-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white" alt="Support Studio 87 on Ko-fi"></a>
</p>

☕ Free and open source, made by one person. If it helps your music, a coffee on [Ko-fi](https://ko-fi.com/studio87) keeps it coming. 💜
