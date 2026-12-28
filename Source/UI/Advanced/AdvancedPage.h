// The Advanced view: the tab strip with the five editing pages, and the Mod Matrix editing on them (D-081): the
// source chips (only below pages that have knobs to drop them on), the knobs' rings, drop and right-click menu.
#pragma once
#include "UI/Advanced/AdvancedTabs.h"

namespace ui
{
class AdvancedPage final : public juce::Component, public juce::DragAndDropContainer, public ModHost, private juce::Timer
{
public:
    explicit AdvancedPage (Ctx&);
    ~AdvancedPage() override;
    void resized() override;
    void visibilityChanged() override;
    void refresh (const fmlume::Preset&);
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };

    enum Tab { operatorsTab, filterModTab, fxTab, rhythmTab, performanceTab };
    // Pages with knobs a source chip can be dropped on: Operators, Filter & Mod > Sources, FX. The others come
    // after them in the tab strip and do not show the chips.
    bool showsSourceBar() const;
    ModSourceBar& sourceBar() { return chips; }
    ModulationTab& modulationTab() { return modulation; }

    // ModHost
    bool canDropSource (int code, fmlume::ModSource source) override;
    void dropSource (int code, fmlume::ModSource source) override;
    void showKnobMenu (ModelKnob& knob) override;
    void dragRouteDepth (ModelKnob& knob, int route, float depth, bool finished) override;
    // The rings' live values and whether their dots show (the timer calls it with the time now; tests pass a time).
    // A dot shows while the audio runs (blocks processed in the last 0.5 s) and something moves the value (a note
    // sounds, or the value is off the knob's), held 0.3 s so that it does not blink at a zero crossing (PS-002 R20).
    void updateLive (juce::uint32 nowMs);
    juce::String routeHandleText (const ModelKnob& knob, int route) override;
    // The routes of one knob (the count badge, PS-002 R33): every route into it, whatever source is selected. Each
    // row works on its route number, so two routes with the same source and destination are edited one by one.
    void showKnobRoutes (ModelKnob& knob) override;
    kit::ModRoutePopup::Callbacks routePopupCallbacks (int code);
    kit::ModRoutePopupLauncher& routePopup() noexcept { return popup; }
    // The routes of one source (the count on its chip, D-090): every route from it, on whatever page its
    // destinations are, also those switched off and those whose destination has no knob. The same list as a knob's.
    void showSourceRoutes (fmlume::ModSource source, juce::Component& chip);
    kit::ModRoutePopup::Callbacks sourcePopupCallbacks (fmlume::ModSource source);
    // Where a destination is edited: the tab (and the page of Filter & Mod) with its knob, or nowhere but the Matrix.
    struct Place
    {
        int tab = -1, page = 0;
        juce::String text;       // "Operators - OP 3", "FX - Chorus", "Matrix only"
        bool hasKnob = false;    // a knob can be shown for it in this sound
    };
    Place placeOf (const fmlume::Preset&, int code) const;
    // Opens the page of route `route`'s destination and marks its knob for a moment. Changes nothing in the sound
    // and keeps the selected source. Without a knob on screen it shows the route in the Matrix. True: a knob marked.
    bool goToDestination (int route);
    kit::ModJumpHighlight& jumpHighlight() noexcept { return jump; }
    bool closeRoutePopup(); // Escape: true when a list was open
    // The source focus: a chip click selects / releases, ALL and Escape release. True when something was released.
    void selectSource (fmlume::ModSource source);
    bool releaseFocus();
    fmlume::ModSource focusedSource() const;

    // The menus, separately from showing them (tests apply a result directly).
    juce::PopupMenu buildKnobMenu (int code);
    void applyKnobMenu (ModelKnob& knob, int result);
    void applySourceMenu (fmlume::ModSource source, int result);
    // Menu item ids of the knob menu
    enum MenuIds { kReset = 1, kTypeValue = 2, kRouteBase = 1000, kRouteStride = 100, kAddBase = 5000 };
    enum RouteActions { kToggleOn = 0, kPolarityBase = 1, kAmountBase = 10, kRemove = 20, kShowInMatrix = 21 };
    static constexpr float kAmounts[8] = { 1.0f, 0.5f, 0.25f, 0.1f, -0.1f, -0.25f, -0.5f, -1.0f };
    void tickLive() { timerCallback(); } // tests: what the timer does
    // While a source chip is dragged: every knob on the page is marked (1 = a drop adds a route, 2 = it does not:
    // dimmed; hovering it says why in the status line). Called by the timer; tests pass the source.
    void updateDragHints (int source);
    int dragHintFor (const juce::Component& knob) const;
    void paintOverChildren (juce::Graphics&) override;

private:
    void timerCallback() override;
    void updateSourceBar();
    void updateRings (const fmlume::Preset&);
    void routeAdded (int route, fmlume::ModSource source, int code);
    using Belongs = std::function<bool (const fmlume::ModSlot&)>;
    kit::ModRoutePopup::Callbacks routeCallbacks (Belongs belongs, bool destinations);
    void setRouteDepth (const Belongs& belongs, int route, float depth, bool finished);
    void showRouteInMatrix (int route);
    ModelKnob* shownKnob (int code);
    kit::ModRoutePopupLauncher popup;
    kit::ModJumpHighlight jump;
    bool popupEditing = false; // inside an edit made from the open list (Amount, On / Off, polarity, remove): its rows are not rebuilt now
    Ctx& ctx;
    OperatorsTab operators;
    ModulationTab modulation;
    FxTab fx;
    RhythmTab rhythm;
    PerformanceTab performance;
    ModSourceBar chips;
    std::vector<kit::LiveDotHold> liveHolds; // per parameter code (the series' rule, PS-002 R20)
    kit::LiveValueClock liveClock;
    std::vector<ModelKnob::Ring> ranges; // per parameter code: the routes' range (live value filled by the timer)
    int seenTab = -1;
    kit::DropHintSet hints; // while a source chip is dragged: every knob, and why a drop there would add nothing
};
} // namespace ui
