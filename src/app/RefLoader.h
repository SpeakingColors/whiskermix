// Reads a song for the reference track (engine/RefPlayer.h): any format JUCE can decode here, at most 15 minutes, resampled to the engine's rate.
#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "../engine/RefPlayer.h"

namespace wmref {
// Returns an error text, or an empty string.
inline juce::String load(const juce::File& f, wm::engine::RefPlayer& player, double rate) {
    juce::AudioFormatManager fm; fm.registerBasicFormats();
#if JUCE_USE_MP3AUDIOFORMAT
    fm.registerFormat(new juce::MP3AudioFormat(), false);
#endif
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
    if (!r || r->lengthInSamples <= 0 || r->sampleRate <= 0 || r->numChannels == 0) return "This file could not be read. Try a WAV or FLAC file.";
    if (double(r->lengthInSamples) / r->sampleRate > 900.0) return "Please pick a song of at most 15 minutes.";
    const int n = int(r->lengthInSamples); juce::AudioBuffer<float> b(2, n + 64); b.clear();
    if (!r->read(&b, 0, n, 0, true, true)) return "This file could not be read completely.";
    if (r->numChannels == 1) b.copyFrom(1, 0, b, 0, 0, n);
    const double ratio = r->sampleRate / rate; const int m = int(double(n) / ratio); if (m < 4800) return "This file is too short.";
    std::vector<float> l(static_cast<size_t>(m)), q(static_cast<size_t>(m));
    if (std::fabs(ratio - 1.0) < 1e-9) { std::copy_n(b.getReadPointer(0), m, l.data()); std::copy_n(b.getReadPointer(1), m, q.data()); }
    else { juce::WindowedSincInterpolator a, c; a.process(ratio, b.getReadPointer(0), l.data(), m); c.process(ratio, b.getReadPointer(1), q.data(), m); }
    player.load(std::move(l), std::move(q), rate); return {};
}
}  // namespace wmref
