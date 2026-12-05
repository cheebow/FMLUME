#include "UI/Common/Widgets.h"
#include "Core/NumberText.h"

namespace ui
{
bool Ctx::run (const std::function<bool (fmlume::PatchController&)>& command, const juce::String& errorPrefix)
{
    juce::String error;
    const bool ok = proc.withModel ([&] (fmlume::PatchController& c) {
        const bool r = command (c);
        if (! r) error = c.lastError();
        return r;
    });
    if (! ok) say (errorPrefix + error, true);
    return ok;
}

bool Ctx::edit (const std::function<void (fmlume::Preset&)>& fn, bool forceNew)
{
    return run ([&] (fmlume::PatchController& c) { return c.edit (fn, forceNew); });
}

// --------------------------------------------------------------------------------- typed values
void setTypedValueRule (ValueSlider& slider, const juce::String& unit, std::function<double (double)> toValue)
{
    auto* s = &slider;
    // The whole text as typed (Kit: before JUCE trims it or removes the suffix); nothing = the value stays (LEGACY-004)
    slider.parseTypedText = [s, unit, convert = std::move (toValue)] (const juce::String& text) -> std::optional<double> {
        const juce::String u = unit.isNotEmpty() ? unit : s->getTextValueSuffix();
        const auto typed = fmlume::text::parseValueText (text.toStdString(), u.toStdString());
        if (! typed.has_value()) return std::nullopt; // not a number: nothing changes
        return convert ? convert (*typed) : *typed;
    };
}

// --------------------------------------------------------------------------------- Knob
Knob::Knob (const juce::String& text) : kit::Knob (text)
{
    setTypedValueRule (slider);
}

// --------------------------------------------------------------------------------- HostKnob
HostKnob::HostKnob (FmlumeAudioProcessor& p, const juce::String& paramId, const juce::String& text) : Knob (text)
{
    param = p.apvts.getParameter (paramId);
    jassert (param != nullptr);
    if (param == nullptr) return;
    attachment = std::make_unique<juce::SliderParameterAttachment> (*param, slider);
    slider.textFromValueFunction = [this] (double v) { return param->getText (param->convertTo0to1 ((float) v), 16) + (param->getLabel().isNotEmpty() ? " " + param->getLabel() : juce::String()); };
    slider.updateText();
    setTypedValueRule (slider, param->getLabel(), [this] (double v) {
        return (double) param->convertFrom0to1 (param->getValueForText (juce::String (v, 9))); // the parameter's own rule (percent, range)
    });
    slider.onReset = [this] { setHostParam (*param, param->getDefaultValue()); };
    slider.setTooltip (param->getName (64) + " (host automatable)");
}

// --------------------------------------------------------------------------------- ModelKnob
ModelKnob::ModelKnob (Ctx& c, int paramCode, const juce::String& text) : Knob (text), ctx (c)
{
    // The slider works in the normalised 0..1 domain; text is shown in physical units.
    slider.setRange (0.0, 1.0, 0.0);
    slider.textFromValueFunction = [this] (double v) {
        return code < 0 ? juce::String() : juce::String (fmlume::formatParamValue (code, fmlume::fromNorm (fmlume::paramDesc (code), (float) v)));
    };
    slider.onValueChange = [this] {
        if (updating || code < 0) return;
        const auto& d = fmlume::paramDesc (code);
        float v = fmlume::fromNorm (d, (float) slider.getValue());
        // Snap applies to dragging only, so a typed value is taken as typed.
        if (slider.isMouseButtonDown() && ctx.snapRatios && fmlume::pc::isOp (code) && code % fmlume::kOpFieldCount == fmlume::kOpRatio)
            v = v < 1.0f ? std::round (v * 8.0f) / 8.0f : std::round (v * 2.0f) / 2.0f; // 0.5 steps (finer below 1)
        if (! ctx.set (code, v)) refresh();
    };
    slider.onDragEnd = [this] {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ModelKnob> (this)] { if (safe != nullptr) safe->refresh(); }); // show the stored (snapped) value
    };
    slider.onReset = [this] {
        if (code < 0) return;
        ctx.set (code, fmlume::paramDesc (code).def);
        refresh();
    };
    setCode (paramCode);
}

void ModelKnob::setCode (int paramCode)
{
    code = paramCode;
    if (code >= 0)
    {
        const auto& d = fmlume::paramDesc (code);
        kit::setBipolar (slider, d.min < 0.0f);
        setTypedValueRule (slider, d.unit, [this] (double v) {
            if (code < 0) return slider.getValue();
            const auto& pd = fmlume::paramDesc (code);
            return (double) fmlume::toNorm (pd, (float) juce::jlimit ((double) pd.min, (double) pd.max, v)); // limited as a double: 1e300 is not a float
        });
        slider.setTooltip (juce::String (fmlume::paramDisplayName (code)) + "  [" + juce::String (fmlume::paramCodeToId (code)) + "]");
    }
    refresh();
}

void ModelKnob::refresh()
{
    const bool present = code >= 0 && ctx.exists (code);
    setEnabled (present);
    slider.setEnabled (present);
    if (! present || slider.isMouseButtonDown()) return;
    updating = true;
    slider.setValue (fmlume::toNorm (fmlume::paramDesc (code), ctx.get (code)), juce::dontSendNotification);
    slider.updateText();
    updating = false;
}

// --------------------------------------------------------------------------------- misc
HostToggle::HostToggle (FmlumeAudioProcessor& p, const juce::String& paramId, const juce::String& text)
{
    setButtonText (text);
    if (auto* param = p.apvts.getParameter (paramId))
    {
        attachment = std::make_unique<juce::ButtonParameterAttachment> (*param, *this);
        setTooltip (param->getName (64) + " (host automatable)");
    }
}

void layoutKnobRow (juce::Rectangle<int> row, const std::vector<juce::Component*>& items, int maxSize, int pad)
{
    if (items.empty()) return;
    const int w = row.getWidth() / (int) items.size();
    for (auto* item : items)
        item->setBounds (row.removeFromLeft (w).withSizeKeepingCentre (juce::jmin (w - pad, maxSize), juce::jmin (row.getHeight(), maxSize)));
}

void styleCombo (juce::ComboBox& c, const juce::StringArray& items, const juce::String& tooltip)
{
    c.clear (juce::dontSendNotification);
    c.addItemList (items, 1);
    c.setTooltip (tooltip);
}

void styleLabel (juce::Label& l, float size, juce::Colour colour, juce::Justification j)
{
    l.setFont (font (size));
    l.setColour (juce::Label::textColourId, colour);
    l.setJustificationType (j);
    l.setMinimumHorizontalScale (0.7f);
}
} // namespace ui
