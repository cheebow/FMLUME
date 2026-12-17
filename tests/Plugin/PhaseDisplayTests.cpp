// The Phase of an operator only applies with Key sync (SPEC: a new note starts at Phase). Without Key sync the phase
// runs free, so the wave picture (Advanced > Operators) must not shift with Phase.
#include "TestFramework.h"
#include "UI/Advanced/OperatorGraphs.h"

using namespace fmlume;

namespace
{
juce::Image pictureOf (bool keySync, float phase)
{
    ui::WaveView view;
    view.setSize (240, 80);
    view.state.enabled = true;
    view.state.waveform = Waveform::Saw;
    view.state.keySync = keySync;
    view.state.phaseOffset = phase;
    return view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);
}

bool samePixels (const juce::Image& a, const juce::Image& b)
{
    if (a.getBounds() != b.getBounds()) return false;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt (x, y) != b.getPixelAt (x, y)) return false;
    return true;
}
} // namespace

FM_TEST ("ui", "The wave picture shifts with Phase only when Key sync is on")
{
    const auto still = pictureOf (true, 0.0f);
    CHECK (! samePixels (pictureOf (true, 0.25f), still));     // Key sync: a new note starts at Phase
    CHECK (samePixels (pictureOf (false, 0.25f), still));      // free run: Phase is not used
    CHECK (samePixels (pictureOf (false, 0.0f), still));
}
