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
    chips.onChipClicked = [this] (ModSource s, juce::Component& chip) {
        kit::showMenu (modui::destinationMenu (ctx.snapshot(), s), chip, [this, s] (int result) { applySourceMenu (s, result); },
                       juce::PopupMenu::Options().withTargetComponent (&chip));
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
    else stopTimer();
}

void AdvancedPage::refresh (const Preset& p)
{
    const int tab = tabs.getCurrentTabIndex();
    if (tab != seenTab) { seenTab = tab; updateSourceBar(); }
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
    for (int c = 0; c < pc::total; ++c) ranges[(size_t) c] = isModTarget (c) ? modui::ringRange (p, c) : ModelKnob::Ring {};
    timerCallback();
}

void AdvancedPage::updateLive (juce::uint32 nowMs)
{
    if (nowMs == 0) nowMs = 1; // (0 means "never" below)
    const auto blocks = ctx.proc.getLiveBlocks();
    if (! blocksSeen || blocks != seenBlocks)
    {
        if (blocksSeen) blocksChangedAt = nowMs;
        blocksSeen = true;
        seenBlocks = blocks;
    }
    const bool running = blocksChangedAt != 0 && nowMs - blocksChangedAt < 500;
    const bool noteSounds = ctx.proc.getActiveVoiceCount() > 0;
    if (movingAt.size() != (size_t) pc::total) movingAt.assign ((size_t) pc::total, 0);
    // the value sounding now: what the audio thread wrote at the end of its last block
    for (auto* k : modKnobs())
    {
        const int code = k->getCode();
        if (code < 0 || code >= pc::total || ! k->isModDestination()) { k->setRing ({}); continue; }
        auto r = ranges[(size_t) code];
        if (r.shown)
        {
            r.live = (float) juce::roundToInt (ctx.proc.getLiveDelta (code) * 500.0f) / 500.0f; // steady dot: 0.2 % steps
            auto& moved = movingAt[(size_t) code];
            if (running && (noteSounds || std::abs (r.live) >= 0.002f)) moved = nowMs;
            r.liveShown = running && moved != 0 && nowMs - moved < 300;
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
    if (source <= 0) source = -1;
    if (source != hintSource)
    {
        hintSource = source;
        hints.clear();
        hovered = nullptr;
        if (source > 0)
        {
            const Preset p = ctx.snapshot();
            std::vector<kit::Knob*> knobs;
            collectKnobs (tabs, knobs);
            for (auto* k : knobs)
            {
                auto* mk = dynamic_cast<ModelKnob*> (k);
                hints.push_back ({ k, mk != nullptr && mk->isModDestination() && mk->isEnabled()
                                          && modui::dropProblem (p, (ModSource) source, mk->getCode()).isEmpty() });
            }
        }
        repaint();
    }
    if (source <= 0) return;
    // the knob under the mouse: say what a drop there would do
    kit::Knob* over = nullptr;
    for (auto* c = getComponentAt (getMouseXYRelative()); c != nullptr && c != this && over == nullptr; c = c->getParentComponent())
        over = dynamic_cast<kit::Knob*> (c);
    if (over == hovered.getComponent()) return;
    hovered = over;
    if (over == nullptr) return;
    const auto s = (ModSource) source;
    auto* mk = dynamic_cast<ModelKnob*> (over);
    const auto name = mk != nullptr && mk->getCode() >= 0 ? utf8 (paramDisplayName (mk->getCode())) : over->getCaption();
    const auto problem = mk != nullptr && mk->getCode() >= 0 ? modui::dropProblem (ctx.snapshot(), s, mk->getCode())
                                                              : juce::String ("this knob is not a modulation destination");
    if (problem.isEmpty()) ctx.say ("Drop: " + modui::sourceName (s) + " > " + name + " " + modui::depthText (modui::kNewRouteDepth));
    else ctx.say ("Cannot drop " + modui::sourceName (s) + " on " + name + ": " + problem);
}

int AdvancedPage::dragHintFor (const juce::Component& knob) const
{
    for (const auto& h : hints)
        if (h.knob.getComponent() == &knob) return h.valid ? 1 : 2;
    return 0;
}

void AdvancedPage::paintOverChildren (juce::Graphics& g)
{
    for (const auto& h : hints)
    {
        auto* k = h.knob.getComponent();
        if (k == nullptr || ! k->isShowing()) continue;
        const auto r = getLocalArea (k, k->slider.getBounds()).toFloat().reduced (2.0f);
        if (h.valid)
        {
            g.setColour (col::accent.withAlpha (0.6f));
            g.drawRoundedRectangle (r, 8.0f, 1.2f);
        }
        else
        {
            g.setColour (col::bg.withAlpha (0.6f)); // dimmed: a drop here adds nothing
            g.fillRoundedRectangle (r, 8.0f);
        }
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
    ctx.say (routeHandleText (knob, route));
    if (finished && ctx.refreshAll) ctx.refreshAll(); // the Matrix and the chips show the new amount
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
        tabs.setCurrentTabIndex (filterModTab);
        modulation.showPage (ModulationTab::matrixPage);
        modulation.matrix().highlight (j);
        if (ctx.refreshAll) ctx.refreshAll();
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
