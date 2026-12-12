#include "UI/Common/Header.h"

#include <CheebowBuildInfo.h> // the build kind (Release / Trial / Dev), written by CMake
#include <cheebow/audio/ui/UpdateCheck.h>

namespace ui
{
using namespace fmlume;

namespace
{
// A trial build carries the release's name and ids: it is marked TRIAL beside the wordmark (as the development
// plug-in is marked DEV), so that it is never mistaken for the release.
bool isTrialBuild() { return ! FmlumeAudioProcessor::kDevBuild && kit::buildKindFromString (CHEEBOW_BUILD_KIND) == kit::BuildKind::trial; }

kit::Header::Options fmlumeHeaderOptions()
{
    kit::Header::Options o;
    o.devBuild = FmlumeAudioProcessor::kDevBuild;
    o.showPresets = true;
    o.showSave = true;
    o.compactLogoOnly = true;                                       // below 1100 px the logo mark only
    o.logoAreaWidth = FmlumeAudioProcessor::kDevBuild ? 190 : (isTrialBuild() ? 198 : 152); // FMLUME's wordmark has a fixed place (room for the DEV / TRIAL tag)
    return o;
}

// FMLUME's wordmark: the hero gradient from cyan to violet with a touch of pink over the first 104 px; the DEV tag at
// a fixed place after it (marks the development plug-in so it is never mistaken for the release).
void drawWordmark (juce::Graphics& g, juce::Rectangle<int> logo, const kit::Theme& theme, bool devBuild)
{
    g.setGradientFill (juce::ColourGradient (col::accent, (float) logo.getX(), 0.0f, col::violet.interpolatedWith (col::hot, 0.25f), (float) logo.getX() + 104.0f, 0.0f, false));
    g.setFont (theme.font (23.0f, true));
    g.drawText (theme.productName, logo, juce::Justification::centredLeft);
    const bool trial = ! devBuild && isTrialBuild();
    if (devBuild || trial)
    {
        const juce::Rectangle<float> tag ((float) logo.getX() + 106.0f, (float) logo.getCentreY() - 8.0f, trial ? 40.0f : 32.0f, 16.0f);
        g.setColour (theme.devTag);
        g.fillRoundedRectangle (tag, 4.0f);
        g.setColour (juce::Colours::white);
        g.setFont (theme.font (10.5f, true));
        g.drawText (trial ? "TRIAL" : "DEV", tag, juce::Justification::centred);
    }
}
} // namespace

Header::Header (Ctx& c) : ctx (c), bar (fmlumeHeaderOptions())
{
    bar.drawLogo = [] (juce::Graphics& g, juce::Rectangle<float> area, const kit::Theme&) { drawLogoMark (g, area); };
    bar.drawWordmark = drawWordmark;
    bar.onStep = [this] (int step) { ctx.proc.stepPreset (step); };
    bar.onNameClicked = [this] { if (onBrowse) onBrowse(); };
    bar.onSave = [this] { if (onSave) onSave(); };
    bar.presetNameButton().setTooltip ({}); // as before: the name has no tooltip of its own

    // SIMPLE / ADVANCED as in the series: two joined buttons with every corner rounded, 90 : 108 wide (76 : 92 below 1100 px)
    viewSwitch.setRoundedInnerCorners (true);
    viewSwitch.widthProportions = { 90.0f, 108.0f };
    viewSwitch.setSelectedIndex (0);
    viewSwitch.button (0).setTooltip ("Simple view: macros, effects and variations");
    viewSwitch.button (1).setTooltip ("Advanced view: operators and routing, filter and modulation, effects, rhythm, performance");
    bar.setExtraComponent (&viewSwitch, 90 + 108, 76 + 92);

    // OUT: Master Gain, shown and typed in FMLUME's way
    bar.attachOutput (ctx.proc.apvts, "master.gainDb");
    if (auto* out = bar.outputSlider())
    {
        auto* p = ctx.proc.apvts.getParameter ("master.gainDb");
        kit::setBipolar (*out); // fill from the 0 dB centre
        out->setNumDecimalPlacesToDisplay (1);
        out->textFromValueFunction = [] (double v) { return juce::String (std::abs (v) < 0.05 ? 0.0 : v, 1) + " dB"; }; // never "-0.0"
        setTypedValueRule (*out, "dB");
        // As in POLYBRISK: a double-click returns the output level to 0 dB.
        if (p != nullptr) out->onDoubleClick = [p] { setHostParam (*p, p->convertTo0to1 (0.0f)); };
        out->updateText();
        out->setTooltip ("Output level (Master Gain, host automatable). Double-click the slider = 0 dB, click the number to type a value. The line below shows the output meter.");
    }
    addAndMakeVisible (bar);
}

void Header::resized() { bar.setBounds (getLocalBounds()); }

void Header::refresh (const Preset& p)
{
    bar.setPresetName (utf8 (p.meta.displayName));
    bar.setDirty (ctx.proc.isPresetDirty());
}

void Header::tick()
{
    bar.setMeter (ctx.proc.getPeak (0), ctx.proc.getPeak (1));
    // Macros and the other host parameters do not bump the model version: poll the edited mark.
    bar.setDirty (ctx.proc.isPresetDirty());
}
} // namespace ui
