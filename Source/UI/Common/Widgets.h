// FMLUME's controls on the CheebowAudioKit series UI (stage 6E-2, docs/DECISIONS.md D-071). The Kit's ValueSlider,
// Knob, PerformanceWheel and keyboard-focus rules were extracted from this file (through SONOVEIL); FMLUME keeps here
// what is its own:
//   - its rule for typed values (LEGACY-004, below), on every value box,
//   - the knobs bound to its host parameters (HostKnob: the value with its unit, "(host automatable)") and to its
//     model (ModelKnob: edits go through the PatchController; ratio snapping),
//   - its layout helpers (layoutKnobRow, styleLabel, styleCombo).
#pragma once
#include "UI/Common/Ctx.h"
#include "UI/Common/Theme.h"

#include <cheebow/audio/ui/Controls.h>
#include <cheebow/audio/ui/Focus.h>
#include <cheebow/audio/ui/Popups.h>
#include <cheebow/audio/ui/Widgets.h>

namespace ui
{
// Sliders follow the series' interaction rules (the Kit's ValueSlider): Shift = fine, Option/Alt-click = default,
// double-click = type a value, right-click = context menu. Keys belong to the host.
using kit::ValueSlider;

// FMLUME's rule for typed values (the value box). The whole text must be one number, optionally followed by the
// unit: anything else leaves the slider exactly where it is, without a change notification or an automation
// gesture (LEGACY-004). JUCE's default reads "abc" as 0 and "12abc" as 12. The unit is `unit`, or the slider's text
// value suffix when that is empty. `toValue` converts the typed number to the slider's own scale (default: the
// number itself). Call again to change the unit (ModelKnob::setCode).
void setTypedValueRule (ValueSlider& slider, const juce::String& unit = {}, std::function<double (double)> toValue = {});

// Rotary knob with caption above and editable value below (the Kit's Knob, with FMLUME's typed-value rule).
class Knob : public kit::Knob
{
public:
    explicit Knob (const juce::String& caption = {});
    void setAccent (juce::Colour c) { slider.setColour (juce::Slider::rotarySliderFillColourId, c); }
};

// Knob attached to a host (APVTS) parameter.
class HostKnob final : public Knob
{
public:
    HostKnob (FmlumeAudioProcessor& p, const juce::String& paramId, const juce::String& caption);

private:
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};

// Knob bound to one canonical-model parameter code (edits go through the PatchController).
class ModelKnob final : public Knob
{
public:
    ModelKnob (Ctx& c, int paramCode, const juce::String& caption = {});
    void setCode (int paramCode);
    int getCode() const { return code; }
    void refresh();

private:
    Ctx& ctx;
    int code = -1;
    bool updating = false;
};

// Toggle attached to a host bool parameter.
class HostToggle final : public juce::ToggleButton
{
public:
    HostToggle (FmlumeAudioProcessor& p, const juce::String& paramId, const juce::String& text);

private:
    std::unique_ptr<juce::ButtonParameterAttachment> attachment;
};

// Wheel next to the on-screen keyboard (the series' control, as in POLYBRISK). Pitch bend is centred and springs
// back on release; modulation starts at the bottom and stays where it is left. Not a parameter: values are reported
// through onChange (bend -1..1, modulation 0..1).
using kit::PerformanceWheel;

// Lays `items` out side by side in equal cells of `row`; each is centred in its cell and at most
// `maxSize` wide and high (and `pad` narrower than the cell).
void layoutKnobRow (juce::Rectangle<int> row, const std::vector<juce::Component*>& items, int maxSize, int pad = 4);

// ---- Leaving the keyboard to the host (the series' rules, docs/DECISIONS.md D-043, D-049) -------------------------
// Only text fields may hold the keyboard. When anything else receives focus, the editor moves it at once to a "sink"
// that handles no keys, so the keys reach the host (kit::KeyboardFocusGuard).
using kit::isFocusSink;
using kit::markAsFocusSink;
using kit::mayHoldKeyboardFocus;
using kit::releaseKeysAfterTextEntry;

// Model strings are UTF-8 std::strings.
inline juce::String utf8 (const std::string& s) { return juce::String (juce::CharPointer_UTF8 (s.c_str())); }
inline juce::String joinTags (const std::vector<std::string>& tags)
{
    juce::String t;
    for (size_t i = 0; i < tags.size(); ++i) t << (i ? " / " : "") << utf8 (tags[i]);
    return t;
}

// Sets a host parameter (normalised 0..1) as one complete automation gesture.
inline void setHostParam (juce::RangedAudioParameter& p, float normalised) { kit::setParameterAsGesture (p, normalised); }

void styleCombo (juce::ComboBox& c, const juce::StringArray& items, const juce::String& tooltip = {});
void styleLabel (juce::Label& l, float size = 12.0f, juce::Colour colour = col::textDim, juce::Justification j = juce::Justification::centredLeft);
} // namespace ui
