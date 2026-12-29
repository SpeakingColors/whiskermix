// The four themes of the mockup (Settings, Operation, Theme): Dark (the standard look), Darker, Light and High contrast. Only the greys change; the
// neon accents, the wood and the logo stay. Every grey of the window goes through tc(), so one table decides the whole look. Pure colour maths.
#pragma once
#include <juce_graphics/juce_graphics.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace wmui {
enum class Theme { Dark, Darker, Light, HighContrast };
namespace mock {
inline Theme& theme() { static Theme t = Theme::Dark; return t; }
inline juce::Colour themed(juce::uint32 argb, Theme t) {
    const juce::Colour c(argb); if (t == Theme::Dark) return c;
    if (t == Theme::Darker) return argb == 0xff2a2c31 ? juce::Colour(0xff0f1012) : c;   // only the background goes darker: cards, text, buttons and knobs keep their brightness
    if (argb == 0xff1e1f23 || argb == 0xffe9e9ee || argb == 0xffcfcdc7 || argb == 0xfff4efe6 || argb == 0xff0e0d0c) return c;   // text on accents, fader caps, logo
    if (t == Theme::Light && (argb == 0xffffd100)) return juce::Colour(0xff7d5a00);                                                    // yellow numbers on a light ground
    const int r = c.getRed(), g = c.getGreen(), b = c.getBlue(), hi = std::max({r, g, b}), lo = std::min({r, g, b});
    if (hi - lo > 26) return c;                                                                                                       // an accent colour
    const float v = float(hi) / 255.0f; float w = v;
    if (t == Theme::HighContrast) w = v < 0.2f ? 0.0f : v < 0.30f ? 0.13f : v < 0.5f ? 0.72f : 1.0f;
    else {
        static const float x[14] = {0, .05f, .145f, .19f, .243f, .265f, .272f, .285f, .34f, .39f, .48f, .72f, .92f, 1}, y[14] = {.70f, .76f, .84f, .92f, .97f, .97f, .90f, .87f, .66f, .62f, .47f, .33f, .10f, 0};
        for (int i = 0; i < 13; ++i) if (v <= x[i + 1]) { w = y[i] + (y[i + 1] - y[i]) * (v - x[i]) / (x[i + 1] - x[i]); break; }
    }
    const float k = hi > 0 ? w * 255.0f / float(hi) : 0.0f;
    auto q = [&](int ch) { return juce::uint8(juce::jlimit(0, 255, int(std::lround(t == Theme::HighContrast ? w * 255.0f : w * 255.0f + (float(ch) * k - w * 255.0f) * (t == Theme::Light ? 0.25f : 1.0f))))); };
    return juce::Colour(q(r), q(g), q(b)).withAlpha(c.getAlpha());
}
inline juce::Colour tc(juce::uint32 argb) { return themed(argb, theme()); }
// The named colours of the window. They follow the theme when setTheme() is called, which happens before a window is built.
struct NamedColour { juce::Colour* target; juce::uint32 argb; };
inline std::vector<NamedColour>& namedList() { static std::vector<NamedColour> v; return v; }
// Use: inline juce::Colour ink = named(ink, 0xffeceae4);
inline juce::Colour named(juce::Colour& c, juce::uint32 argb) { namedList().push_back({&c, argb}); return juce::Colour(argb); }
inline void setTheme(Theme t) { theme() = t; for (auto& n : namedList()) *n.target = themed(n.argb, t); }
// Text size (Settings, Operation): 0 normal, 1 large (default), 2 larger. Small text grows most and headings stay, so the layout holds.
inline int& textSize() { static int t = 1; return t; }
inline float fs(float h) { const float k = textSize() == 0 ? 0.0f : textSize() == 1 ? 0.3f : 0.55f; return h < 13.0f ? h + (13.0f - h) * k : h; }
// Every text of the window: IBM Plex, and Noto Emoji for the icons (both come with the app). Colour emoji fonts of the system cannot be drawn here and left empty places.
inline juce::Font font(float h, int style = juce::Font::plain) { juce::Font f(juce::FontOptions(h, style)); f.setPreferredFallbackFamilies({"Noto Emoji"}); return f; }
}  // namespace mock
}  // namespace wmui
