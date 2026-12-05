#include "UI/Common/Theme.h"

// The series drawing is the Kit's (cheebow::audio::ui::LookAndFeel). Here: FMLUME's tokens and logo mark (Theme.h).

namespace ui
{
namespace
{
// The logo's wave: two clean sine periods. All three layers use it (see tools/branding/make_assets.py).
float logoWave (int, float x) { return std::sin (juce::MathConstants<float>::twoPi * 2.0f * x); }

juce::Path logoPath (int kind, juce::Rectangle<float> box, float amplitude)
{
    juce::Path p;
    const int n = 160;
    for (int i = 0; i <= n; ++i)
    {
        const float x = (float) i / (float) n;
        const juce::Point<float> pt (box.getX() + x * box.getWidth(), box.getCentreY() - logoWave (kind, x) * amplitude);
        if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
    }
    return p;
}
} // namespace

void drawLogoMark (juce::Graphics& g, juce::Rectangle<float> area)
{
    const float size = juce::jmin (area.getWidth(), area.getHeight());
    const auto box = area.withSizeKeepingCentre (size, size);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2d4a), box.getX(), box.getY(), col::bg, box.getRight(), box.getBottom(), false));
    g.fillRoundedRectangle (box, size * 0.22f);
    const auto wave = box.reduced (size * 0.17f, 0.0f);
    const auto round = [] (float w) { return juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
    const float amp = size * 0.2f, dx = size * 0.045f, dy = size * 0.085f;
    g.setColour (col::accentB.withAlpha (0.55f));
    g.strokePath (logoPath (0, wave.translated (-dx, -dy), amp), round (size * 0.042f));
    g.setColour (col::hot.withAlpha (0.5f));
    g.strokePath (logoPath (0, wave.translated (dx, dy), amp), round (size * 0.042f));
    juce::ColourGradient hero (col::accent, wave.getX(), 0.0f, col::hot.interpolatedWith (col::violet, 0.35f), wave.getRight(), 0.0f, false);
    hero.addColour (0.55, col::violet);
    g.setGradientFill (hero);
    g.strokePath (logoPath (0, wave, amp), round (size * 0.062f));
}

const kit::Theme& fmlumeTheme()
{
    static const kit::Theme theme = [] {
        auto t = kit::Theme::series ("FMLUME", col::accent, col::violet); // cyan -> violet (assets/branding)
        t.gradientPairs.push_back ({ col::accentB, col::hot });            // knobs in the secondary emphasis: orange -> pink
        return t;
    }();
    return theme;
}
} // namespace ui
