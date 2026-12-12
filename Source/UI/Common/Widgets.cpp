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
    addChildComponent (handleLayer);
    handleLayer.callbacks.geometry = [this] { return ringGeometry(); };
    handleLayer.callbacks.storedProportion = [this] { return storedProportion(); };
    handleLayer.callbacks.enabled = [this] { return (shownRing.shown || shownRing.routeCount >= 2) && isModDestination() && slider.isEnabled(); };
    handleLayer.callbacks.showRoutes = [this] { if (isModDestination()) host->showKnobRoutes (*this); };
    handleLayer.callbacks.setAmount = [this] (int route, float depth) { if (host != nullptr) host->dragRouteDepth (*this, route, depth, false); };
    handleLayer.callbacks.endDrag = [this] (int route, float depth) { if (host != nullptr) host->dragRouteDepth (*this, route, depth, true); };
    handleLayer.callbacks.describe = [this] (int route) { return host != nullptr ? host->routeHandleText (*this, route) : juce::String(); };
    handleLayer.callbacks.showMenu = [this] { if (isModDestination() && slider.isEnabled()) host->showKnobMenu (*this); };
    // a destination knob under a ModHost has its own right-click menu (its first two items are the Kit's)
    slider.onContextMenu = [this] (const juce::MouseEvent&) {
        if (! isModDestination()) return false;
        host->showKnobMenu (*this);
        return true;
    };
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

ModelKnob::~ModelKnob()
{
    if (host != nullptr) host->unregisterKnob (*this);
}

void ModHost::registerKnob (ModelKnob& k)
{
    if (std::find (knobs.begin(), knobs.end(), &k) == knobs.end()) knobs.push_back (&k);
}
void ModHost::unregisterKnob (ModelKnob& k) { knobs.erase (std::remove (knobs.begin(), knobs.end(), &k), knobs.end()); }

int modSourceFromDrag (const juce::var& description)
{
    const auto key = kit::modSourceDrag::sourceKey (description, modSourceDragPrefix);
    if (! key.has_value() || ! key->containsOnly ("0123456789")) return -1;
    const int v = key->getIntValue();
    return v > 0 && v < (int) fmlume::ModSource::Count ? v : -1;
}

bool ModelKnob::isModDestination() const { return host != nullptr && code >= 0 && fmlume::isModTarget (code); }

void ModelKnob::parentHierarchyChanged()
{
    Knob::parentHierarchyChanged();
    ModHost* found = nullptr;
    for (auto* p = getParentComponent(); p != nullptr && found == nullptr; p = p->getParentComponent()) found = dynamic_cast<ModHost*> (p);
    if (found == host) return;
    if (host != nullptr) host->unregisterKnob (*this);
    host = found;
    if (host != nullptr) host->registerKnob (*this);
    updateInteraction();
}

void ModelKnob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && isModDestination() && slider.isEnabled()) host->showKnobMenu (*this);
}

void ModelKnob::updateInteraction()
{
    if (! isModDestination() && shownRing.shown) setRing ({});
}

void ModelKnob::setRing (const Ring& r)
{
    if (r == shownRing) return;
    shownRing = r;
    std::vector<kit::ModHandle> handles;
    if (isModDestination() && shownRing.shown)
        for (const auto& h : shownRing.handles) handles.push_back ({ h.route, h.depth });
    handleLayer.setHandles (std::move (handles));
    handleLayer.setRouteCount (isModDestination() ? shownRing.routeCount : 0);
    repaint();
}

void ModelKnob::resized()
{
    Knob::resized();
    handleLayer.setBounds (getLocalBounds());
}

kit::ModRingGeometry ModelKnob::ringGeometry() const
{
    // just outside the knob's arc (the Kit's LookAndFeel draws the dial inside the slider's layout bounds)
    return kit::ModRingGeometry::around (slider, slider.getPosition(), 2.6f);
}

float ModelKnob::storedProportion() const
{
    auto& s = const_cast<juce::Slider&> (static_cast<const juce::Slider&> (slider)); // (JUCE: not marked const)
    return (float) s.valueToProportionOfLength (s.getValue());
}

void ModelKnob::paintOverChildren (juce::Graphics& g)
{
    if (! shownRing.shown && ! dropHover && ! handleLayer.badgeShown()) return;
    const auto geometry = ringGeometry();
    if (dropHover) kit::drawDropRing (g, geometry, col::accent.withAlpha (0.55f));
    const auto position = storedProportion();
    if (shownRing.shown)
    {
        // while a source is selected (PS-002 R32): its routes' range thick, the rest dim
        if (shownRing.focused)
        {
            kit::drawModRange (g, geometry, position + shownRing.low, position + shownRing.high, col::accent.withAlpha (kit::modRing::focusDimAlpha), 2.2f);
            kit::drawModRange (g, geometry, position + shownRing.focusLow, position + shownRing.focusHigh, col::accent, 2.2f * kit::modRing::focusThickness);
        }
        else
            kit::drawModRange (g, geometry, position + shownRing.low, position + shownRing.high,
                               col::accent.withAlpha (shownRing.dimmed ? kit::modRing::focusDimAlpha : 1.0f), 2.2f);
    }
    // the handles (a route's amount: a ring that can be grabbed, filled while hovered or dragged) and, with two or
    // more routes, the count badge
    handleLayer.paintHandles (g, col::accent, col::text, col::bg);
    // the value sounding now (stored value + macros + routes): a small filled dot with a rim of the background, not a
    // handle; only while the audio runs and something moves the value (PS-002 R20)
    if (shownRing.shown && shownRing.liveShown) kit::drawLiveDot (g, geometry.pointAt (position + shownRing.live), col::text, col::bg);
    // the knob the selected source moves: a thin line over its caption
    if (shownRing.focused)
    {
        g.setColour (col::accent);
        g.fillRect (juce::Rectangle<float> ((float) getWidth() * 0.5f - 12.0f, 0.0f, 24.0f, 1.6f));
    }
}

bool ModelKnob::isInterestedInDragSource (const SourceDetails& details)
{
    const int s = modSourceFromDrag (details.description);
    return s > 0 && isModDestination() && isEnabled() && host->canDropSource (code, (fmlume::ModSource) s);
}

void ModelKnob::itemDragEnter (const SourceDetails&) { dropHover = true; repaint(); }
void ModelKnob::itemDragExit (const SourceDetails&) { dropHover = false; repaint(); }

void ModelKnob::itemDropped (const SourceDetails& details)
{
    dropHover = false;
    repaint();
    if (! isInterestedInDragSource (details)) return;
    host->dropSource (code, (fmlume::ModSource) modSourceFromDrag (details.description));
}

void ModelKnob::setCode (int paramCode)
{
    code = paramCode;
    updateInteraction();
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
