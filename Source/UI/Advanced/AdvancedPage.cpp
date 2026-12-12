#include "UI/Advanced/AdvancedPage.h"

namespace ui
{
using namespace fmlume;

// ============================================================================== AdvancedPage
AdvancedPage::AdvancedPage (Ctx& c) : ctx (c), operators (c), modulation (c), fx (c), rhythm (c), performance (c), chips (c)
{
    tabs.setTabBarDepth (38);
    tabs.setOutline (0);
    // Pages with source-chip drop targets first (Operators, Filter & Mod, FX), then the others (D-081).
    tabs.addTab ("Operators", col::bg, &operators, false); // routing and every operator on one page
    tabs.addTab ("Filter & Mod", col::bg, &modulation, false);
    tabs.addTab ("FX", col::bg, &fx, false);
    tabs.addTab ("Rhythm", col::bg, &rhythm, false);
    tabs.addTab ("Performance", col::bg, &performance, false);
    tabs.getTabbedButtonBar().setMinimumTabScaleFactor (0.6);
    addAndMakeVisible (tabs);
    addChildComponent (chips);
    // a click selects the source (the focus); a right-click lists the destinations (a click, before the focus)
    chips.onChipClicked = [this] (ModSource s, juce::Component&) { selectSource (s); };
    chips.onAllClicked = [this] { releaseFocus(); };
    chips.onChipMenu = [this] (ModSource s, juce::Component& chip) {
        kit::showMenu (modui::destinationMenu (ctx.snapshot(), s), chip, [this, s] (int result) { applySourceMenu (s, result); },
                       juce::PopupMenu::Options().withTargetComponent (&chip));
    };
    modFocus().onChange = [this] {
        chips.setFocus (focusedSource());
        updateRings (ctx.snapshot());
        const auto s = focusedSource();
        ctx.say (s == ModSource::None ? juce::String ("All sources: every route is shown.")
                                      : modui::sourceName (s) + " selected: the handles on the rings are its routes. ALL, the chip again or Esc shows every source.");
    };
    modulation.onPageChanged = [this] { updateSourceBar(); };
    ranges.assign ((size_t) pc::total, {});
}

AdvancedPage::~AdvancedPage() { stopTimer(); }

bool AdvancedPage::showsSourceBar() const
{
    const int t = tabs.getCurrentTabIndex();
    return t == operatorsTab || t == fxTab || (t == filterModTab && modulation.page() == ModulationTab::sourcesPage);
}

void AdvancedPage::updateSourceBar()
{
    const bool show = showsSourceBar();
    if (show != chips.isVisible())
    {
        chips.setVisible (show);
        resized();
    }
}

void AdvancedPage::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (6).withTrimmedRight (6);
    if (chips.isVisible()) chips.setBounds (r.removeFromBottom (ModSourceBar::kHeight));
    tabs.setBounds (r);
}

void AdvancedPage::visibilityChanged()
{
    if (isVisible()) startTimerHz (30);
    else
    {
        stopTimer();
        popup.close(); // the routes are edited on this page only
    }
}

ModSource AdvancedPage::focusedSource() const
{
    const int v = modFocus().source().getIntValue();
    return modFocus().active() && v > 0 && v < (int) ModSource::Count ? (ModSource) v : ModSource::None;
}

void AdvancedPage::selectSource (ModSource source) { modFocus().toggle (focusKey (source)); } // the same source again: released

bool AdvancedPage::releaseFocus()
{
    if (! modFocus().active()) return false;
    modFocus().clear();
    return true;
}

void AdvancedPage::refresh (const Preset& p)
{
    const int tab = tabs.getCurrentTabIndex();
    if (tab != seenTab) { seenTab = tab; updateSourceBar(); popup.close(); }
    // Only the visible tab is refreshed; switching tabs refreshes through the editor timer.
    switch (tab)
    {
        case operatorsTab: operators.refresh (p); break;
        case filterModTab: modulation.refresh (p); break;
        case fxTab: fx.refresh (p); break;
        case rhythmTab: rhythm.refresh (p); break;
        default: performance.refresh (p); break;
    }
    chips.refresh (p);
    updateRings (p);
}

void AdvancedPage::updateRings (const Preset& p)
{
    for (int c = 0; c < pc::total; ++c) ranges[(size_t) c] = isModTarget (c) ? modui::ringRange (p, c, modFocus()) : ModelKnob::Ring {};
    popup.refresh(); // an open list of routes follows the model
    timerCallback();
}

void AdvancedPage::updateLive (juce::uint32 nowMs)
{
    liveClock.observe (ctx.proc.getLiveBlocks(), nowMs);
    const bool noteSounds = ctx.proc.getActiveVoiceCount() > 0;
    if (liveHolds.size() != (size_t) pc::total) liveHolds.assign ((size_t) pc::total, {});
    // the value sounding now: what the audio thread wrote at the end of its last block
    for (auto* k : modKnobs())
    {
        const int code = k->getCode();
        if (code < 0 || code >= pc::total || ! k->isModDestination()) { k->setRing ({}); continue; }
        auto r = ranges[(size_t) code];
        if (r.shown)
        {
            r.live = (float) juce::roundToInt (ctx.proc.getLiveDelta (code) * 500.0f) / 500.0f; // steady dot: 0.2 % steps
            r.liveShown = liveHolds[(size_t) code].update (liveClock, kit::LiveDotHold::isMoving (noteSounds, r.live));
        }
        k->setRing (r);
    }
}

void AdvancedPage::timerCallback()
{
    updateLive (juce::Time::getMillisecondCounter());
    if (chips.isVisible()) chips.tickLive();
    if (tabs.getCurrentTabIndex() == filterModTab) modulation.tickLive();
    updateDragHints (isDragAndDropActive() ? modSourceFromDrag (getCurrentDragDescription()) : -1);
}

namespace
{
void collectKnobs (juce::Component& c, std::vector<kit::Knob*>& out)
{
    if (! c.isVisible()) return;
    if (auto* k = dynamic_cast<kit::Knob*> (&c)) { out.push_back (k); return; }
    for (auto* child : c.getChildren()) collectKnobs (*child, out);
}
} // namespace

void AdvancedPage::updateDragHints (int source)
{
    const auto key = source > 0 ? juce::String (source) : juce::String();
    if (key != hints.source())
    {
        if (key.isEmpty()) hints.clear();
        else
        {
            const Preset p = ctx.snapshot();
            std::vector<kit::Knob*> knobs;
            collectKnobs (tabs, knobs);
            std::vector<kit::DropHintSet::Target> targets;
            for (auto* k : knobs)
            {
                auto* mk = dynamic_cast<ModelKnob*> (k);
                auto problem = mk != nullptr && mk->getCode() >= 0 ? modui::dropProblem (p, (ModSource) source, mk->getCode())
                                                                    : juce::String ("this knob is not a modulation destination");
                if (problem.isEmpty() && (! mk->isModDestination() || ! mk->isEnabled())) problem = "this knob is not in use in this sound";
                targets.push_back ({ k, problem });
            }
            hints.set (key, std::move (targets));
        }
        repaint();
    }
    if (key.isEmpty()) return;
    // the knob under the mouse: say what a drop there would do
    if (! hints.updateHovered (*this, getMouseXYRelative())) return;
    auto* over = dynamic_cast<kit::Knob*> (hints.hovered());
    if (over == nullptr) return;
    const auto s = (ModSource) source;
    auto* mk = dynamic_cast<ModelKnob*> (over);
    const auto name = mk != nullptr && mk->getCode() >= 0 ? utf8 (paramDisplayName (mk->getCode())) : over->getCaption();
    const auto problem = hints.problemFor (*over).value_or (juce::String());
    if (problem.isEmpty()) ctx.say ("Drop: " + modui::sourceName (s) + " > " + name + " " + modui::depthText (modui::kNewRouteDepth));
    else ctx.say ("Cannot drop " + modui::sourceName (s) + " on " + name + ": " + problem);
}

int AdvancedPage::dragHintFor (const juce::Component& knob) const
{
    switch (hints.hintFor (knob))
    {
        case kit::DropHint::accepts: return 1;
        case kit::DropHint::refuses: return 2;
        case kit::DropHint::none: break;
    }
    return 0;
}

void AdvancedPage::paintOverChildren (juce::Graphics& g)
{
    for (const auto& t : hints.targets())
    {
        auto* k = dynamic_cast<kit::Knob*> (t.component.getComponent());
        if (k == nullptr || ! k->isShowing()) continue;
        // dimmed: a drop here adds nothing (the status line says why while the mouse is over it)
        kit::drawDropHint (g, getLocalArea (k, k->slider.getBounds()).toFloat().reduced (2.0f), hints.hintFor (*k), col::accent, col::bg);
    }
}

// ---------------------------------------------------------------------------------------------- routes
bool AdvancedPage::canDropSource (int code, ModSource source)
{
    return modui::dropProblem (ctx.snapshot(), source, code).isEmpty();
}

void AdvancedPage::dropSource (int code, ModSource source)
{
    int route = -1;
    ctx.edit ([&] (Preset& p) { route = modui::addRoute (p, source, code); });
    routeAdded (route, source, code);
}

void AdvancedPage::routeAdded (int route, ModSource source, int code)
{
    if (route < 0) { ctx.say ("No route added: all 16 routes are in use, or this is a loop.", true); return; }
    ctx.say ("Route " + juce::String (route + 1) + ": " + modui::sourceName (source) + " > " + utf8 (routeTargetName (code)) + " "
             + modui::depthText (modui::kNewRouteDepth) + ". Right-click the knob to change it, or see Filter & Mod > Matrix.");
    modulation.matrix().highlight (route);
    if (ctx.refreshAll) ctx.refreshAll();
}

void AdvancedPage::applySourceMenu (ModSource source, int result)
{
    if (result <= 0 || result == modui::kNoneId) return;
    dropSource (result - 1, source);
}

juce::PopupMenu AdvancedPage::buildKnobMenu (int code)
{
    juce::PopupMenu menu;
    const Preset p = ctx.snapshot();
    menu.addSectionHeader (utf8 (paramDisplayName (code)));
    menu.addItem (kReset, "Reset to default");
    menu.addItem (kTypeValue, "Type a value...");

    // macro assignments (edited in Filter & Mod > Macros): shown, not edited here
    bool macroHeader = false;
    for (int i = 0; i < kNumMacros; ++i)
    {
        const auto& mac = p.data.sound.macros[(size_t) i];
        for (int k = 0; k < mac.numMappings; ++k)
        {
            if (mac.mappings[(size_t) k].target != code) continue;
            if (! std::exchange (macroHeader, true)) menu.addSectionHeader ("Macro assignments");
            const juce::String name = p.meta.macroNames[(size_t) i].empty() ? "Macro " + juce::String (i + 1) : utf8 (p.meta.macroNames[(size_t) i]);
            menu.addItem (-1, name + ": " + modui::depthText (mac.mappings[(size_t) k].amount), false, false);
        }
    }

    menu.addSectionHeader ("Modulation");
    const HostParams host = ctx.proc.currentHostParams();
    bool any = false;
    for (int j = 0; j < kNumModRoutes; ++j)
    {
        const auto& m = p.data.sound.matrix[(size_t) j];
        if (m.target != code || modui::routeIsEmpty (m)) continue;
        any = true;
        const int base = kRouteBase + j * kRouteStride;
        juce::PopupMenu sub;
        sub.addSectionHeader ("Amount");
        for (int a = 0; a < 8; ++a)
            sub.addItem (base + kAmountBase + a, modui::depthText (kAmounts[a]), true, std::fabs (m.depth - kAmounts[a]) < 0.0005f);
        sub.addSectionHeader ("Polarity");
        for (int k = 0; k < (int) RoutePolarity::Count; ++k)
            sub.addItem (base + kPolarityBase + k, labels::routePolarity[(size_t) k], true, (int) m.polarity == k);
        sub.addSeparator();
        sub.addItem (base + kToggleOn, "On", true, m.enabled);
        sub.addItem (base + kShowInMatrix, "Show in the Matrix");
        sub.addItem (base + kRemove, "Remove");
        const juce::String problem = modui::routeProblem (p, host, j);
        menu.addSubMenu ("Route " + juce::String (j + 1) + ": " + modui::sourceName (m.source) + (modui::routeRunsPerVoice (m) ? " (each note)" : "") + "   " + modui::depthText (m.depth)
                             + (problem.isNotEmpty() ? "   (" + problem + ")" : juce::String()), sub);
    }
    if (! any) menu.addItem (-1, "No modulation yet", false, false);
    const bool full = modui::freeRoute (p) < 0;
    juce::PopupMenu add;
    // grouped like the chips: Global, Voice (each note, or the newest note for a shared destination), Macros
    for (auto group : { modui::SourceGroup::global, modui::SourceGroup::voice, modui::SourceGroup::macro })
    {
        juce::String heading = modui::sourceGroupName (group);
        if (group == modui::SourceGroup::voice) heading = isVoiceTarget (code) ? "Voice: each note by itself" : "Voice: reads the newest note";
        add.addSectionHeader (heading);
        for (int s = 1; s < (int) ModSource::Count; ++s)
            if (modui::sourceGroup ((ModSource) s) == group)
                add.addItem (kAddBase + s, modui::sourceName ((ModSource) s), ! full && modui::canRoute (p, (ModSource) s, code));
    }
    menu.addSubMenu (full ? "Add modulation (all 16 routes are in use)" : "Add modulation", add, ! full);
    return menu;
}

juce::String AdvancedPage::routeHandleText (const ModelKnob& knob, int route)
{
    const int code = knob.getCode();
    if (code < 0 || route < 0 || route >= kNumModRoutes) return {};
    const auto p = ctx.snapshot();
    const auto& m = p.data.sound.matrix[(size_t) route];
    if (m.target != code) return {};
    return "Route " + juce::String (route + 1) + ": " + modui::sourceName (m.source) + " > " + utf8 (paramDisplayName (code)) + " "
         + modui::depthText (m.depth);
}

void AdvancedPage::dragRouteDepth (ModelKnob& knob, int route, float depth, bool finished) { setRouteDepth (knob.getCode(), route, depth, finished); }

void AdvancedPage::setRouteDepth (int code, int route, float depth, bool finished)
{
    if (code < 0 || route < 0 || route >= kNumModRoutes) return;
    depth = juce::jlimit (-1.0f, 1.0f, depth);
    bool same = true;
    ctx.edit ([&] (Preset& p) {
        auto& m = p.data.sound.matrix[(size_t) route];
        if (m.target != code) return; // the route changed under the mouse
        same = false;
        m.depth = depth;
    });
    if (same) return;
    updateRings (ctx.snapshot());
    const auto p = ctx.snapshot();
    ctx.say ("Route " + juce::String (route + 1) + ": " + modui::sourceName (p.data.sound.matrix[(size_t) route].source) + " > " + utf8 (paramDisplayName (code)) + " "
             + modui::depthText (p.data.sound.matrix[(size_t) route].depth));
    if (finished && ctx.refreshAll) ctx.refreshAll(); // the Matrix and the chips show the new amount
}

void AdvancedPage::showRouteInMatrix (int route)
{
    popup.close();
    tabs.setCurrentTabIndex (filterModTab);
    modulation.showPage (ModulationTab::matrixPage);
    modulation.matrix().highlight (route);
    if (ctx.refreshAll) ctx.refreshAll();
}

kit::ModRoutePopup::Callbacks AdvancedPage::routePopupCallbacks (int code)
{
    kit::ModRoutePopup::Callbacks c;
    // every route into this knob: also those switched off or doing nothing now, whatever source is selected
    c.rows = [this, code] {
        std::vector<kit::ModRouteRow> rows;
        const Preset p = ctx.snapshot();
        for (int j = 0; j < kNumModRoutes; ++j)
        {
            const auto& m = p.data.sound.matrix[(size_t) j];
            if (m.target != code || modui::routeIsEmpty (m)) continue;
            const auto group = modui::sourceGroup (m.source);
            rows.push_back ({ j, modui::sourceName (m.source), m.depth, m.enabled, true, modui::routeReadsBipolar (m),
                              group == modui::SourceGroup::voice ? col::good : group == modui::SourceGroup::macro ? col::violet : col::accent });
        }
        return rows;
    };
    // Every action names its route (the slot number, which does not move when another route is removed) and is
    // dropped if that slot no longer leads to this knob.
    const auto change = [this, code] (int route, const std::function<void (ModSlot&)>& fn) {
        if (route < 0 || route >= kNumModRoutes) return;
        ctx.edit ([&] (Preset& p) {
            auto& m = p.data.sound.matrix[(size_t) route];
            if (m.target == code && ! modui::routeIsEmpty (m)) fn (m);
        });
        if (ctx.refreshAll) ctx.refreshAll();
    };
    c.setAmount = [this, code] (int route, float depth) { setRouteDepth (code, route, depth, false); };
    c.endAmount = [this, code] (int route, float depth) { setRouteDepth (code, route, depth, true); if (ctx.refreshAll) ctx.refreshAll(); };
    // Uni / Bi here set the polarity outright; Auto (the source's own) stays available in the Matrix and the knob menu
    c.setBipolar = [change] (int route, bool bipolar) { change (route, [bipolar] (ModSlot& m) { m.polarity = bipolar ? RoutePolarity::Bipolar : RoutePolarity::Unipolar; }); };
    c.setOn = [change] (int route, bool on) { change (route, [on] (ModSlot& m) { m.enabled = on; }); };
    c.remove = [change] (int route) { change (route, [] (ModSlot& m) { m = ModSlot {}; }); };
    c.showInMatrix = [this] (int route) { showRouteInMatrix (route); };
    return c;
}

void AdvancedPage::showKnobRoutes (ModelKnob& knob)
{
    const int code = knob.getCode();
    if (code < 0) return;
    popup.show (*this, getLocalArea (&knob, knob.getLocalBounds()), utf8 (paramDisplayName (code)), routePopupCallbacks (code));
}

void AdvancedPage::showKnobMenu (ModelKnob& knob)
{
    const int code = knob.getCode();
    juce::Component::SafePointer<ModelKnob> safe (&knob);
    kit::showMenu (buildKnobMenu (code), knob, [this, safe] (int result) { if (safe != nullptr) applyKnobMenu (*safe, result); },
                   juce::PopupMenu::Options().withTargetComponent (&knob));
}

void AdvancedPage::applyKnobMenu (ModelKnob& knob, int result)
{
    const int code = knob.getCode();
    if (result <= 0 || code < 0) return;
    if (result == kReset) { if (knob.slider.onReset) knob.slider.onReset(); return; }
    if (result == kTypeValue) { knob.slider.showTextBox(); return; }
    if (result >= kAddBase)
    {
        dropSource (code, (ModSource) (result - kAddBase));
        return;
    }
    const int j = (result - kRouteBase) / kRouteStride, action = (result - kRouteBase) % kRouteStride;
    if (j < 0 || j >= kNumModRoutes) return;
    if (action == kShowInMatrix)
    {
        showRouteInMatrix (j);
        return;
    }
    ctx.edit ([&] (Preset& p) {
        auto& m = p.data.sound.matrix[(size_t) j];
        if (m.target != code) return; // the route changed since the menu was built
        if (action == kToggleOn) m.enabled = ! m.enabled;
        else if (action == kRemove) m = ModSlot {};
        else if (action >= kPolarityBase && action < kPolarityBase + (int) RoutePolarity::Count) m.polarity = (RoutePolarity) (action - kPolarityBase);
        else if (action >= kAmountBase && action < kAmountBase + 8) m.depth = kAmounts[action - kAmountBase];
    });
    if (ctx.refreshAll) ctx.refreshAll();
}
} // namespace ui
