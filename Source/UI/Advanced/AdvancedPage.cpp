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
    chips.onChipRoutes = [this] (ModSource s, juce::Component& chip) { showSourceRoutes (s, chip); };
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
        jump.stop();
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
    // an open list of routes follows the model. Not from inside one of its own Amount edits: rebuilding the rows
    // there would delete the slider that is still reporting its value (it is read again right after the edit)
    if (! popupEditing) popup.refresh();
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

void AdvancedPage::dragRouteDepth (ModelKnob& knob, int route, float depth, bool finished)
{
    const int code = knob.getCode();
    if (code < 0) return;
    setRouteDepth ([code] (const ModSlot& m) { return m.target == code; }, route, depth, finished);
}

void AdvancedPage::setRouteDepth (const Belongs& belongs, int route, float depth, bool finished)
{
    if (route < 0 || route >= kNumModRoutes) return;
    depth = juce::jlimit (-1.0f, 1.0f, depth);
    bool same = true;
    ctx.edit ([&] (Preset& p) {
        auto& m = p.data.sound.matrix[(size_t) route];
        if (modui::routeIsEmpty (m) || ! belongs (m)) return; // the route changed under the mouse
        same = false;
        m.depth = depth;
    });
    if (same) return;
    updateRings (ctx.snapshot());
    const auto p = ctx.snapshot();
    const auto& now = p.data.sound.matrix[(size_t) route];
    ctx.say ("Route " + juce::String (route + 1) + ": " + modui::sourceName (now.source) + " > "
             + (now.target >= 0 ? utf8 (routeTargetName (now.target)) : juce::String ("(no destination)")) + " " + modui::depthText (now.depth));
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

namespace
{
juce::Colour sourceTone (ModSource s)
{
    const auto group = modui::sourceGroup (s);
    return group == modui::SourceGroup::voice ? col::good : group == modui::SourceGroup::macro ? col::violet : col::accent;
}

// visible up to `root` (the page may not be on the desktop: tests, a picture)
bool shownWithin (const juce::Component& c, const juce::Component& root)
{
    for (auto* p = &c; p != nullptr; p = p->getParentComponent())
    {
        if (! p->isVisible()) return false;
        if (p == &root) return ! c.getBounds().isEmpty();
    }
    return false;
}

ModelKnob* findKnobIn (juce::Component& root, int code)
{
    if (auto* k = dynamic_cast<ModelKnob*> (&root); k != nullptr && k->getCode() == code) return k;
    for (auto* child : root.getChildren())
        if (auto* k = findKnobIn (*child, code)) return k;
    return nullptr;
}
} // namespace

AdvancedPage::Place AdvancedPage::placeOf (const Preset& p, int code) const
{
    Place place;
    place.text = "Matrix only";
    if (code < 0) { place.text = "No destination yet"; return place; }
    if (pc::isMacroDest (code))
    {
        // a macro has no knob on the Advanced view: its page shows what it controls and the routes that move it
        place.tab = filterModTab;
        place.page = ModulationTab::macrosPage;
        place.text = "Filter & Mod > Macros";
        place.hasKnob = true;
        return place;
    }
    const bool available = modui::targetAvailable (p, code);
    if (pc::isOp (code))
    {
        place.tab = operatorsTab;
        place.text = "Operators > OP " + juce::String (code / kOpFieldCount + 1);
        place.hasKnob = available;
    }
    else if (pc::isEdge (code))
    {
        place.tab = operatorsTab;
        place.text = "Operators > connection " + juce::String ((code - pc::edgeBase) / kNumOps + 1) + " > " + juce::String ((code - pc::edgeBase) % kNumOps + 1);
        place.hasKnob = available;
    }
    else if (pc::isFx (code))
    {
        const int type = (code - pc::fxBase) / kFxParams, param = (code - pc::fxBase) % kFxParams;
        place.tab = fxTab;
        place.text = "FX > " + modui::fxName (type);
        // the delay's sync and division have their own controls, not a knob
        place.hasKnob = available && ! (type == (int) FxType::Delay && (param == 1 || param == 2));
    }
    else
    {
        // knobs with a fixed parameter: Filter & Mod > Sources, Rhythm, Performance
        auto& self = const_cast<AdvancedPage&> (*this);
        if (findKnobIn (self.modulation, code) != nullptr) { place.tab = filterModTab; place.page = ModulationTab::sourcesPage; place.text = "Filter & Mod > Sources"; }
        else if (findKnobIn (self.rhythm, code) != nullptr) { place.tab = rhythmTab; place.text = "Rhythm"; }
        else if (findKnobIn (self.performance, code) != nullptr) { place.tab = performanceTab; place.text = "Performance"; }
        place.hasKnob = place.tab >= 0 && available;
    }
    if (! place.hasKnob)
    {
        // nothing to show the route on: an operator that is off, a connection the routing does not have
        if (pc::isOp (code) && ! available) place.text = "OP " + juce::String (code / kOpFieldCount + 1) + " is off: Matrix only";
        else if (pc::isEdge (code) && ! available) place.text = "Not in this routing: Matrix only";
        else place.text = "No knob: Matrix only";
    }
    return place;
}

ModelKnob* AdvancedPage::shownKnob (int code)
{
    juce::Component* page = tabs.getCurrentContentComponent();
    auto* k = page != nullptr ? findKnobIn (*page, code) : nullptr;
    return k != nullptr && shownWithin (*k, *this) ? k : nullptr;
}

bool AdvancedPage::closeRoutePopup()
{
    if (! popup.isOpen()) return false;
    popup.close();
    return true;
}

bool AdvancedPage::goToDestination (int route)
{
    if (route < 0 || route >= kNumModRoutes) return false;
    popup.close();
    const Preset p = ctx.snapshot();
    const auto m = p.data.sound.matrix[(size_t) route];
    const auto place = placeOf (p, m.target);
    if (modui::routeIsEmpty (m) || ! place.hasKnob) { showRouteInMatrix (route); return false; }
    // screen only: the tab, the page, the operator / connection / effect that is shown. The selected source stays.
    tabs.setCurrentTabIndex (place.tab);
    juce::Component* target = nullptr;
    if (pc::isMacroDest (m.target))
    {
        modulation.showMacro (m.target - pc::macroDestBase);
        target = &modulation.macroSelector();
    }
    else
    {
        if (place.tab == filterModTab) modulation.showPage (place.page);
        else if (place.tab == operatorsTab) operators.showDestination (m.target);
        else if (place.tab == fxTab) fx.showDestination (m.target);
        if (ctx.refreshAll) ctx.refreshAll();
        target = shownKnob (m.target);
    }
    if (target == nullptr || ! shownWithin (*target, *this))
    {
        // the knob is not on screen in this state of the page (for example the routing is too small for it)
        showRouteInMatrix (route);
        ctx.say (utf8 (routeTargetName (m.target)) + " has no knob on screen now: route " + juce::String (route + 1) + " is shown in the Matrix.");
        return false;
    }
    if (ctx.refreshAll) ctx.refreshAll();
    jump.flash (*target, sourceTone (m.source));
    ctx.say ("Route " + juce::String (route + 1) + ": " + modui::sourceName (m.source) + " > " + utf8 (routeTargetName (m.target)) + " " + modui::depthText (m.depth)
             + " (" + place.text + ").");
    return true;
}

kit::ModRoutePopup::Callbacks AdvancedPage::routeCallbacks (Belongs belongs, bool destinations)
{
    kit::ModRoutePopup::Callbacks c;
    // every route of the knob, or of the source: also those switched off or doing nothing now, whatever source is
    // selected and whatever page is shown
    c.rows = [this, belongs, destinations] {
        std::vector<kit::ModRouteRow> rows;
        const Preset p = ctx.snapshot();
        for (int j = 0; j < kNumModRoutes; ++j)
        {
            const auto& m = p.data.sound.matrix[(size_t) j];
            if (modui::routeIsEmpty (m) || ! belongs (m)) continue;
            const bool reads = modui::routeReadsBipolar (m);
            kit::ModRouteRow row { j, {}, m.depth, m.enabled, true, reads, sourceTone (m.source) };
            // Auto / Uni / Bi: the button shows the setting; for Auto the tip says how the source is read
            row.polarityText = m.polarity == RoutePolarity::Auto ? "Auto" : (m.polarity == RoutePolarity::Unipolar ? "Uni" : "Bi");
            row.polarityTip = juce::String ("Polarity: ") + (m.polarity == RoutePolarity::Auto ? "Auto, the source's own way (" : (m.polarity == RoutePolarity::Unipolar ? "Unipolar (" : "Bipolar ("))
                              + (reads ? "it swings both ways" : "it moves one way") + "). Click: " + (m.polarity == RoutePolarity::Auto ? "Unipolar" : (m.polarity == RoutePolarity::Unipolar ? "Bipolar" : "Auto")) + ".";
            if (destinations)
            {
                const auto place = placeOf (p, m.target);
                row.source = m.target >= 0 ? utf8 (routeTargetName (m.target)) : juce::String ("(no destination)");
                row.detail = place.text + (modui::routeRunsPerVoice (m) ? "  -  each note" : "");
                row.canGoTo = place.hasKnob;
            }
            else
                row.source = modui::sourceName (m.source);
            rows.push_back (row);
        }
        return rows;
    };
    // Every action names its route (the slot number, which does not move when another route is removed) and is
    // dropped if that slot no longer belongs to this knob / this source.
    const auto change = [this, belongs] (int route, const std::function<void (ModSlot&)>& fn) {
        if (route < 0 || route >= kNumModRoutes) return;
        // On / Off, polarity and remove come from a button of a row. The rows are not rebuilt while that button is still
        // in its click (that would delete the row the click returns into); they are read again right after (0.2.1)
        {
            const juce::ScopedValueSetter<bool> busy (popupEditing, true);
            ctx.edit ([&] (Preset& p) {
                auto& m = p.data.sound.matrix[(size_t) route];
                if (! modui::routeIsEmpty (m) && belongs (m)) fn (m);
            });
            if (ctx.refreshAll) ctx.refreshAll();
        }
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AdvancedPage> (this)] { if (safe != nullptr) safe->popup.refresh(); });
    };
    // the rows are read again after the edit has returned, never while a row's slider is still in its callback
    const auto amount = [this, belongs] (int route, float depth, bool finished) {
        {
            const juce::ScopedValueSetter<bool> busy (popupEditing, true);
            setRouteDepth (belongs, route, depth, finished);
            if (finished && ctx.refreshAll) ctx.refreshAll();
        }
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AdvancedPage> (this)] { if (safe != nullptr) safe->popup.refresh(); });
    };
    c.setAmount = [amount] (int route, float depth) { amount (route, depth, false); };
    c.endAmount = [amount] (int route, float depth) { amount (route, depth, true); };
    // the rows carry the three-way polarity (Auto, Uni, Bi), as the Matrix and the knob menu do
    c.cyclePolarity = [change] (int route) {
        change (route, [] (ModSlot& m) { m.polarity = m.polarity == RoutePolarity::Auto ? RoutePolarity::Unipolar : (m.polarity == RoutePolarity::Unipolar ? RoutePolarity::Bipolar : RoutePolarity::Auto); });
    };
    c.setBipolar = [change] (int route, bool bipolar) { change (route, [bipolar] (ModSlot& m) { m.polarity = bipolar ? RoutePolarity::Bipolar : RoutePolarity::Unipolar; }); };
    c.setOn = [change] (int route, bool on) { change (route, [on] (ModSlot& m) { m.enabled = on; }); };
    c.remove = [change] (int route) { change (route, [] (ModSlot& m) { m = ModSlot {}; }); };
    c.showInMatrix = [this] (int route) { showRouteInMatrix (route); };
    if (destinations) c.goTo = [this] (int route) { goToDestination (route); };
    return c;
}

kit::ModRoutePopup::Callbacks AdvancedPage::routePopupCallbacks (int code)
{
    return routeCallbacks ([code] (const ModSlot& m) { return m.target == code; }, false);
}

kit::ModRoutePopup::Callbacks AdvancedPage::sourcePopupCallbacks (ModSource source)
{
    return routeCallbacks ([source] (const ModSlot& m) { return m.source == source; }, true);
}

void AdvancedPage::showSourceRoutes (ModSource source, juce::Component& chip)
{
    if (source == ModSource::None) return;
    popup.show (*this, getLocalArea (&chip, chip.getLocalBounds()), modui::sourceName (source) + " goes to", sourcePopupCallbacks (source));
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
