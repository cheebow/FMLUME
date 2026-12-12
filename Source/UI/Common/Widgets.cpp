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
// Over the knob, catching the mouse only on a route's handle (elsewhere the slider gets it as before).
struct ModelKnob::HandleLayer final : public juce::Component, public juce::TooltipClient
{
    explicit HandleLayer (ModelKnob& o) : owner (o)
    {
        setInterceptsMouseClicks (true, false);
        setAlwaysOnTop (true);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }
    bool hitTest (int x, int y) override { return owner.handleAt (owner.getLocalPoint (this, juce::Point<float> ((float) x, (float) y))) >= 0; }
    juce::String getTooltip() override
    {
        const int r = owner.activeHandle();
        return r >= 0 && owner.host != nullptr ? owner.host->routeHandleText (owner, r) + "  (drag up / down to change; Shift = fine)" : juce::String();
    }
    void mouseMove (const juce::MouseEvent& e) override { setHover (owner.handleAt (e.getEventRelativeTo (&owner).position)); }
    void mouseExit (const juce::MouseEvent&) override { setHover (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (owner.isModDestination() && owner.slider.isEnabled()) owner.host->showKnobMenu (owner);
            return;
        }
        owner.beginHandleDrag (owner.handleAt (e.getEventRelativeTo (&owner).position));
    }
    void mouseDrag (const juce::MouseEvent& e) override { owner.handleDragged ((float) e.getDistanceFromDragStartY(), e.mods.isShiftDown()); }
    void mouseUp (const juce::MouseEvent&) override { owner.endHandleDrag(); }
    void setHover (int r)
    {
        if (r == owner.hoverRoute) return;
        owner.hoverRoute = r;
        owner.repaint();
    }
    ModelKnob& owner;
};

ModelKnob::ModelKnob (Ctx& c, int paramCode, const juce::String& text) : Knob (text), ctx (c)
{
    handleLayer = std::make_unique<HandleLayer> (*this);
    addChildComponent (*handleLayer);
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
    const juce::String s = description.toString();
    if (! s.startsWith (modSourceDragPrefix)) return -1;
    const int v = s.fromFirstOccurrenceOf (modSourceDragPrefix, false, false).getIntValue();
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

// A destination knob under a ModHost has its own right-click menu (the Kit's slider menu has no way to add items:
// docs/DECISIONS.md D-081, a Kit gap for M4). Its first two items are the Kit's (reset, type a value).
void ModelKnob::updateInteraction()
{
    if (isModDestination())
    {
        kit::Interaction rules;
        rules.contextMenu = false;     // the Kit's slider swallows the right-click and does nothing ...
        rules.rightClickDrags = false;
        slider.interactionOverride = rules;
        slider.addMouseListener (this, false); // ... and this knob shows the menu
    }
    else
    {
        slider.interactionOverride.reset();
        slider.removeMouseListener (this);
        if (shownRing.shown) setRing ({});
    }
}

void ModelKnob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && isModDestination() && slider.isEnabled()) host->showKnobMenu (*this);
}

void ModelKnob::setRing (const Ring& r)
{
    if (r == shownRing) return;
    shownRing = r;
    handleLayer->setVisible (dragRoute >= 0 || (isModDestination() && shownRing.shown && ! shownRing.handles.empty()));
    if (hoverRoute >= 0 && handleAt (getMouseXYRelative().toFloat()) != hoverRoute) hoverRoute = -1;
    repaint();
}

void ModelKnob::resized()
{
    Knob::resized();
    handleLayer->setBounds (getLocalBounds());
}

ModelKnob::RingGeometry ModelKnob::ringGeometry() const
{
    // just outside the knob's arc (the Kit's LookAndFeel draws the dial inside the slider's layout bounds)
    const auto layout = slider.getLookAndFeel().getSliderLayout (const_cast<juce::Slider&> (static_cast<const juce::Slider&> (slider)));
    const auto bounds = layout.sliderBounds.translated (slider.getX(), slider.getY()).toFloat().reduced (4.0f);
    const auto rotary = slider.getRotaryParameters();
    RingGeometry g;
    g.centre = bounds.getCentre();
    g.radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f + 2.6f;
    g.start = rotary.startAngleRadians;
    g.end = rotary.endAngleRadians;
    return g;
}

float ModelKnob::storedProportion() const
{
    auto& s = const_cast<juce::Slider&> (static_cast<const juce::Slider&> (slider)); // (JUCE: not marked const)
    return (float) s.valueToProportionOfLength (s.getValue());
}

juce::Point<float> ModelKnob::handlePoint (int route) const
{
    for (const auto& h : shownRing.handles)
        if (h.route == route) return ringGeometry().pointAt (storedProportion() + h.depth);
    return {};
}

int ModelKnob::handleAt (juce::Point<float> pos) const
{
    if (! shownRing.shown || ! isModDestination() || ! slider.isEnabled()) return -1;
    const auto geometry = ringGeometry();
    const float position = storedProportion();
    for (auto it = shownRing.handles.rbegin(); it != shownRing.handles.rend(); ++it) // the one drawn last is on top
        if (geometry.pointAt (position + it->depth).getDistanceFrom (pos) <= 7.0f) return it->route;
    return -1;
}

void ModelKnob::beginHandleDrag (int route)
{
    if (route < 0 || host == nullptr) return;
    for (const auto& h : shownRing.handles)
        if (h.route == route)
        {
            dragRoute = route;
            dragDepth = h.depth;
            dragLastDy = 0.0f;
            repaint();
            return;
        }
}

void ModelKnob::handleDragged (float dy, bool fine)
{
    if (dragRoute < 0 || host == nullptr) return;
    dragDepth = juce::jlimit (-1.0f, 1.0f, dragDepth - (dy - dragLastDy) / handlePixelsPerUnit * (fine ? 0.2f : 1.0f));
    dragLastDy = dy;
    host->dragRouteDepth (*this, dragRoute, std::round (dragDepth * 1000.0f) / 1000.0f, false); // 0.1 % steps
}

void ModelKnob::endHandleDrag()
{
    if (dragRoute < 0) return;
    const int route = dragRoute;
    dragRoute = -1;
    if (host != nullptr) host->dragRouteDepth (*this, route, std::round (dragDepth * 1000.0f) / 1000.0f, true);
    repaint();
}

void ModelKnob::paintOverChildren (juce::Graphics& g)
{
    if (! shownRing.shown && ! dropHover) return;
    const auto geometry = ringGeometry();
    const auto centre = geometry.centre;
    const float radius = geometry.radius;
    if (dropHover)
    {
        juce::Path whole;
        whole.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, geometry.start, geometry.end, true);
        g.setColour (col::accent.withAlpha (0.55f));
        g.strokePath (whole, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    if (! shownRing.shown) return;
    const auto position = storedProportion();
    const float from = geometry.angleAt (position + shownRing.low), to = geometry.angleAt (position + shownRing.high);
    juce::Path range;
    range.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, juce::jmax (to, from + 0.02f), true);
    g.setColour (col::accent);
    g.strokePath (range, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // each route's handle at the end of its amount: a ring that can be grabbed (filled while hovered or dragged)
    if (isModDestination() && slider.isEnabled())
        for (const auto& h : shownRing.handles)
        {
            const auto at = geometry.pointAt (position + h.depth);
            const auto box = juce::Rectangle<float> (9.0f, 9.0f).withCentre (at);
            g.setColour (col::bg);
            g.fillEllipse (box);
            g.setColour (h.route == activeHandle() ? col::text : col::accent);
            if (h.route == activeHandle()) g.fillEllipse (box.reduced (1.5f));
            g.drawEllipse (box, 1.6f);
        }
    // the value sounding now (stored value + macros + routes): a small filled dot with a rim of the background, not a
    // handle; only while the audio runs and something moves the value (PS-002 R20)
    if (shownRing.liveShown)
    {
        const auto dot = juce::Rectangle<float> (4.4f, 4.4f).withCentre (geometry.pointAt (position + shownRing.live));
        g.setColour (col::bg);
        g.fillEllipse (dot.expanded (1.0f));
        g.setColour (col::text);
        g.fillEllipse (dot);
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
