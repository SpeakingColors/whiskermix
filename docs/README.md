# Mockups

Interactive HTML mockups of WhiskerMix. Open any file in a browser, keep `support.js` next to it. Knobs, faders and buttons respond, but nothing makes sound or talks to hardware yet. Fonts load from Google Fonts when online.

- [WhiskerMix](mockups/WhiskerMix.dc.html)
- [WhiskerRouting](mockups/WhiskerRouting.dc.html)
- [WhiskerMIDI](mockups/WhiskerMIDI.dc.html)
- [WhiskerPulse](mockups/WhiskerPulse.dc.html)
- [WhiskerFX](mockups/WhiskerFX.dc.html)
- [WhiskerSettings](mockups/WhiskerSettings.dc.html)

Mixer, Routing and Settings follow the app (v0.9.16) control by control. MIDI hub, Pulse 16 and FX are the earlier design pages with the app's header. All pages are built by `python3 tools/mockup/build.py`; change the sources in `tools/mockup/`, not the built files.
