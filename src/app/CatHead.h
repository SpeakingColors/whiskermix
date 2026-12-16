// The Studio 87 cat head (the owner's own drawing), from assets/studio87-cat-head.svg (viewBox -232 -22 464 440).
#pragma once
#include <cmath>
#include <juce_graphics/juce_graphics.h>

namespace wmlogo {
inline juce::Path headPath() {
    juce::Path p;
    p.startNewSubPath(-210, 0); p.lineTo(-81, 74); p.quadraticTo(0, 40, 81, 74); p.lineTo(210, 0); p.lineTo(208, 185);
    p.cubicTo(200, 300, 105, 365, 0, 395); p.cubicTo(-105, 365, -200, 300, -208, 185); p.closeSubPath();
    return p;
}
inline juce::Path eyesPath() {
    juce::Path p;
    p.startNewSubPath(153, 164); p.cubicTo(105, 153, 50, 193, 33, 243); p.cubicTo(88, 255, 144, 223, 153, 164); p.closeSubPath();
    p.startNewSubPath(-153, 164); p.cubicTo(-105, 153, -50, 193, -33, 243); p.cubicTo(-88, 255, -144, 223, -153, 164); p.closeSubPath();
    return p;
}
// Draws the head centred in area, aspect kept: black head, cream contour and eyes (the "on dark" version).
inline void draw(juce::Graphics& g, juce::Rectangle<float> area,
                 juce::Colour head = juce::Colour(0xff0e0d0c), juce::Colour cream = juce::Colour(0xfff4efe6), float strokeUnits = 16.0f) {
    const auto view = juce::Rectangle<float>(-232.0f, -22.0f, 464.0f, 440.0f);
    const auto t = juce::RectanglePlacement(juce::RectanglePlacement::centred).getTransformToFit(view, area);
    const float scale = std::sqrt(std::abs(t.getDeterminant()));
    auto h = headPath(); h.applyTransform(t);
    auto e = eyesPath(); e.applyTransform(t);
    g.setColour(head); g.fillPath(h);
    g.setColour(cream); g.strokePath(h, juce::PathStrokeType(strokeUnits * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillPath(e);
}
}
