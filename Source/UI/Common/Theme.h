// FMLUME look: the CheebowAudioKit series UI (CheebowAudioKit::juce_ui, namespace cheebow::audio::ui) with FMLUME's
// tokens (stage 6E-2, docs/DECISIONS.md D-071). The Kit's Theme, LookAndFeel and paintPanel were extracted from this
// file (through SONOVEIL); FMLUME keeps here only what is its own:
//   - the hero colour cyan -> violet, and orange -> pink for knobs in the secondary emphasis colour (assets/branding),
//   - the logo mark (three stacked sine waves).
// The chassis (background, panels, knob / switch / tab shapes, section headers) is the series' (POLYBRISK, SONOVEIL).
// The names the pages use (col::, font, paintPanel, panelContent, kPanelHeader, LumeLookAndFeel) stay, so the pages
// are unchanged; they now refer to the Kit.
#pragma once
#include <cheebow/audio/ui/Theme.h>

#include <juce_gui_basics/juce_gui_basics.h>

namespace ui
{
namespace kit = cheebow::audio::ui;

namespace col
{
// Series chassis = the Kit theme's defaults (tests/Plugin/UiKitTests.cpp checks that they stay the same).
const juce::Colour bg { 0xff12131c };
const juce::Colour panel { 0xff1b1d2b };
const juce::Colour panelHi { 0xff262940 };
const juce::Colour outline { 0xff34385a };
const juce::Colour text { 0xffe8e9f3 };
const juce::Colour textDim { 0xff9a9db8 };
const juce::Colour accent { 0xff3cd6ff };  // cyan: FMLUME hero colour
const juce::Colour violet { 0xff8a6bff };  // gradient partner of the hero colour
const juce::Colour accentB { 0xffff6a3c }; // orange: secondary emphasis (also the series' DEV tag)
const juce::Colour hot { 0xffff3c8e };     // pink: gradient partner of the orange
const juce::Colour warm { 0xffffd23c };    // yellow
const juce::Colour good { 0xff5fe0a0 };
const juce::Colour bad { 0xffff5470 };
const juce::Colour onAccent { 0xff0d0e17 }; // text on an accent-filled button
} // namespace col

// FMLUME's tokens: the series theme with cyan -> violet, the orange -> pink knobs and the series' meter colours.
const kit::Theme& fmlumeTheme();

using kit::font;

// Logo mark: three stacked sine waves on the series' rounded tile.
void drawLogoMark (juce::Graphics& g, juce::Rectangle<float> area);

// The Kit's series LookAndFeel with FMLUME's tokens (each editor has its own).
class LumeLookAndFeel final : public kit::LookAndFeel
{
public:
    LumeLookAndFeel() : kit::LookAndFeel (fmlumeTheme()) {}
};

// Rounded panel with the series' section header (accent bar + bold caps title).
inline void paintPanel (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title = {}) { kit::paintPanel (g, area, fmlumeTheme(), title); }
constexpr int kPanelHeader = kit::panelHeaderHeight; // space a titled panel reserves above its content
using kit::panelContent;                             // content rectangle of a titled panel
} // namespace ui
