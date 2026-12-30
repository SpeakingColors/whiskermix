# Third-party notices

## IBM Plex Sans and IBM Plex Mono

Copyright (c) 2017 IBM Corp. with Reserved Font Name "Plex". SIL Open Font License 1.1, full text in `assets/fonts/LICENSE.txt`. The unmodified font files are built into the app.

## Noto Emoji

Copyright 2013 Google LLC. SIL Open Font License 1.1, full text in `assets/fonts/LICENSE-NotoEmoji.txt`. A fixed weight (600) made from the variable font; built into the app for the icons. Two icons (studio monitor, desk monitors) were added by this project, `tools/add_icons.py`.

## totalmix-volume-control

https://github.com/fgimian/totalmix-volume-control (commit 761e96c).

What WhiskerMix uses from it:
- the OSC fader value to dB curve and its inverse (`src/mixer/RemoteOsc.h`, `oscFaderToDb`, `dbToOscFader`), from `VolumeManager.cs`;
- the volume key behaviour (Shift fine step, Ctrl/Alt left to the system, snapping to whole dB steps, Mute as Dim, the volume pop-up), rewritten in C++.

```
MIT License

Copyright (c) 2021 Fotis Gimian

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## companion-module-rme-totalmix

https://github.com/bitfocus/companion-module-rme-totalmix (MIT, Copyright (c) 2026 Daniel Jocher). WhiskerMix uses its Global OSC address names and value ranges as documentation (`src/mixer/GlobalOsc.h`); no code was copied.

## Not covered by the licence

The Studio 87 cat head logo is Studio 87's own artwork and trademark. It is shown in this program but is not free to reuse; replace it in your own versions.
