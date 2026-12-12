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
#include <cheebow/audio/ui/Modulation.h>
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

class ModelKnob;

// Drag payload of a modulation source chip ("fmlume-mod-source:<ModSource number>"), D-081.
inline const juce::String modSourceDragPrefix { "fmlume-mod-source:" };
int modSourceFromDrag (const juce::var& description); // -1 if not a source chip

// The page that owns the Mod Matrix editing (Advanced). Knobs below it show the modulation ring, take source
// chips and offer the modulation menu on right-click. Elsewhere (Simple) a knob stays exactly as it was.
class ModHost
{
public:
    virtual ~ModHost() = default;
    virtual bool canDropSource (int code, fmlume::ModSource source) = 0;
    virtual void dropSource (int code, fmlume::ModSource source) = 0;
    virtual void showKnobMenu (ModelKnob& knob) = 0;
    // A route's handle on the ring was dragged: set route `route`'s amount (depth) to `depth`. `finished` on release.
    virtual void dragRouteDepth (ModelKnob& knob, int route, float depth, bool finished) = 0;
    // Hover text of a route's handle ("LFO 1 > Cutoff +25 %").
    virtual juce::String routeHandleText (const ModelKnob& knob, int route) = 0;
    // The count badge of a knob with several routes was clicked: show all the routes of that knob (PS-002 R33).
    virtual void showKnobRoutes (ModelKnob& knob) = 0;
    // The source focus (screen state only: neither in the preset nor in the saved state; PS-002 R32). While a source
    // is selected, only its routes have handles; the knobs it moves stand out and the other rings are dimmed.
    // The key of a source is its ModSource number as text.
    kit::ModFocus& modFocus() noexcept { return focus; }
    const kit::ModFocus& modFocus() const noexcept { return focus; }
    static juce::String focusKey (fmlume::ModSource s) { return juce::String ((int) s); }
    void registerKnob (ModelKnob& k);
    void unregisterKnob (ModelKnob& k);
    const std::vector<ModelKnob*>& modKnobs() const { return knobs; }

private:
    std::vector<ModelKnob*> knobs;
    kit::ModFocus focus;
};

// Knob bound to one canonical-model parameter code (edits go through the PatchController).
// Under a ModHost, a knob that is a Mod Matrix destination also draws the modulation ring: the range the routes
// can move it in (normalised offsets from the stored value), a dot at the value sounding now, and a handle per route
// at the end of its amount (the stored value + depth): dragging a handle up or down changes that route's amount
// (series rule PS-002 R31; Shift = fine). The live dot is smaller and filled; handles are larger rings.
// The ring, the handles, the live dot and the right-click hook are the series' shared parts (CheebowAudioKit
// ui/Modulation.h and ValueSlider::onContextMenu, M4); the routes and their text are this product's.
class ModelKnob final : public Knob, public juce::DragAndDropTarget
{
public:
    ModelKnob (Ctx& c, int paramCode, const juce::String& caption = {});
    ~ModelKnob() override;
    void setCode (int paramCode);
    int getCode() const { return code; }
    void refresh();

    struct Handle
    {
        int route = -1;
        float depth = 0.0f; // normalised offset of the handle from the stored value
        bool operator== (const Handle& o) const { return route == o.route && depth == o.depth; }
    };
    struct Ring
    {
        bool shown = false;
        float low = 0.0f, high = 0.0f, live = 0.0f;
        bool liveShown = false; // the live dot: only while the audio runs and something moves the value (PS-002 R20)
        // Handles: with no source selected, only when the knob has one working route (several: the count badge
        // instead, never stacked handles); with a source selected, that source's routes only (PS-002 R32).
        std::vector<Handle> handles;
        int routeCount = 0;   // every route into this knob (also those switched off): 2 or more show the count badge
        bool focused = false; // the selected source has a working route here: drawn strong
        bool dimmed = false;  // a source is selected and has no route here: drawn dim
        float focusLow = 0.0f, focusHigh = 0.0f; // the range of the selected source's routes only
        bool operator== (const Ring& o) const
        {
            return shown == o.shown && low == o.low && high == o.high && live == o.live && liveShown == o.liveShown && handles == o.handles
                && routeCount == o.routeCount && focused == o.focused && dimmed == o.dimmed && focusLow == o.focusLow && focusHigh == o.focusHigh;
        }
    };
    void setRing (const Ring& r);
    const Ring& ring() const { return shownRing; }
    bool isModDestination() const;
    bool dropHighlighted() const { return dropHover; }
    // The route whose handle is at `pos` (this knob's coordinates; the topmost one), or -1.
    int handleAt (juce::Point<float> pos) const { return handleLayer.handleAt (pos); }
    juce::Point<float> handlePoint (int route) const { return handleLayer.handlePoint (route); } // this knob's coordinates
    int activeHandle() const { return handleLayer.activeHandle(); }
    // The count badge (two or more routes; at the bottom of the ring). A click shows all the routes of this knob.
    bool routeBadgeShown() const { return handleLayer.badgeShown(); }
    juce::Point<float> routeBadgeCentre() const { return handleLayer.badgeCentre(); } // this knob's coordinates
    // Mouse on a handle (the handle layer calls these; tests too). dy: pixels moved down since the press.
    void beginHandleDrag (int route) { handleLayer.beginDrag (route); }
    void handleDragged (float dy, bool fine) { handleLayer.dragTo (dy, fine); }
    void endHandleDrag() { handleLayer.endDrag(); }

    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;
    void mouseDown (const juce::MouseEvent&) override; // right-click beside the dial (the caption): the same menu
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    void updateInteraction();
    kit::ModRingGeometry ringGeometry() const;
    float storedProportion() const;
    Ctx& ctx;
    int code = -1;
    bool updating = false;
    ModHost* host = nullptr;
    Ring shownRing;
    bool dropHover = false;
    kit::ModHandleLayer handleLayer;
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
