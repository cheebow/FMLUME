#include "UI/Advanced/ModulationTab.h"

namespace ui
{
using namespace fmlume;

namespace
{
// Target combos of the macro editor: item id = parameter code + 1, and a dedicated id for "(none)" (code -1).
constexpr int kNoneId = 10000;
int idToCode (int id) { return id == kNoneId ? -1 : id - 1; }
int codeToId (int code) { return code >= 0 ? code + 1 : kNoneId; }

// Fills a combo with every macro target of this sound, grouped by section. Item id = code + 1.
void fillTargets (juce::ComboBox& box, const Preset& p)
{
    box.clear (juce::dontSendNotification);
    box.addItem ("(none)", kNoneId);
    const auto& e = p.data.sound.engine;
    auto accept = [&] (int c) {
        if (! isMacroTarget (c)) return false;
        if (! paramExists (p.data, c)) return false;
        if (pc::isOp (c) && ! e.operators[(size_t) (c / kOpFieldCount)].enabled) return false;
        if (pc::isFx (c) && ! p.data.fx.proc[(size_t) ((c - pc::fxBase) / kFxParams)].enabled) return false;
        if (c >= pc::matrixDepthBase && c < pc::engineCount && ! p.data.sound.matrix[(size_t) (c - pc::matrixDepthBase)].enabled) return false;
        return true;
    };
    auto section = [&] (const juce::String& name, int from, int to) {
        bool header = false;
        for (int c = from; c < to; ++c)
        {
            if (! accept (c)) continue;
            if (! header) { box.addSectionHeading (name); header = true; }
            box.addItem (paramDisplayName (c), c + 1);
        }
    };
    section ("FM amounts", pc::edgeBase, pc::filterCutoff);
    for (int k = 0; k < kNumOps; ++k) section ("Operator " + juce::String (k + 1), pc::op (k, 0), pc::op (k + 1, 0));
    section ("Filter / global", pc::filterCutoff, pc::matrixDepthBase);
    section ("Mod matrix depths (routes 1-8)", pc::matrixDepthBase, pc::engineCount);
    section ("Effects", pc::fxBase, pc::fxEnd);
    section ("Performance", pc::portamento, pc::total);
}
} // namespace

struct ModulationTab::LfoBox final : public juce::Component
{
    LfoBox (Ctx& c, int i)
        : index (i),
          shape (c, "LFO shape", labels::list (labels::lfoShape),
                 [&c, i] (const Preset& p) { return (int) p.data.sound.engine.lfo[(size_t) i].shape; },
                 [&c, i] (Preset& p, int v) { p.data.sound.engine.lfo[(size_t) i].shape = (LfoShape) v; }),
          division (c, "Tempo division", divisionNames (0, kNumSyncDivs - 1),
                    [&c, i] (const Preset& p) { return (int) p.data.sound.engine.lfo[(size_t) i].syncDiv; },
                    [&c, i] (Preset& p, int v) { p.data.sound.engine.lfo[(size_t) i].syncDiv = (uint8_t) v; }),
          sync (c, "Tempo sync", "Lock the LFO rate to the host tempo",
                [&c, i] (const Preset& p) { return p.data.sound.engine.lfo[(size_t) i].sync; },
                [&c, i] (Preset& p, bool v) { p.data.sound.engine.lfo[(size_t) i].sync = v; }),
          retrig (c, "Retrigger", "Restart the LFO at its start phase on every note",
                  [&c, i] (const Preset& p) { return p.data.sound.engine.lfo[(size_t) i].retrig; },
                  [&c, i] (Preset& p, bool v) { p.data.sound.engine.lfo[(size_t) i].retrig = v; }),
          rate (c, i == 0 ? pc::lfo1Rate : pc::lfo2Rate, "Rate"),
          phase (c, "Start phase", 0.0f, 1.0f, 0.01f, 0.0f, "",
                 [&c, i] (const Preset& p) { return p.data.sound.engine.lfo[(size_t) i].phase; },
                 [&c, i] (Preset& p, float v) { p.data.sound.engine.lfo[(size_t) i].phase = v; })
    {
        for (auto* comp : std::initializer_list<juce::Component*> { &shape, &division, &sync, &retrig, &rate, &phase }) addAndMakeVisible (comp);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::text);
        g.setFont (font (13.0f, true));
        g.drawText ("LFO " + juce::String (index + 1), getLocalBounds().removeFromTop (16).removeFromLeft (76), juce::Justification::centred);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto knobArea = r.removeFromLeft (76);
        knobArea.removeFromTop (16);
        rate.setBounds (knobArea);
        r.removeFromLeft (6);
        auto row = r.removeFromTop (24);
        shape.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (1, 0));
        division.setBounds (row.reduced (1, 0));
        r.removeFromTop (3);
        row = r.removeFromTop (22);
        sync.setBounds (row.removeFromLeft (row.getWidth() / 2));
        retrig.setBounds (row);
        r.removeFromTop (3);
        phase.setBounds (r.removeFromTop (22));
    }
    void refresh (const Preset& p)
    {
        shape.refreshFrom (p); division.refreshFrom (p); sync.refreshFrom (p); retrig.refreshFrom (p); phase.refreshFrom (p);
        rate.refresh();
        const bool synced = sync.getToggleState();
        division.setEnabled (synced);
        rate.setAlpha (synced ? 0.4f : 1.0f);
    }
    int index;
    BoundCombo shape, division;
    BoundToggle sync, retrig;
    ModelKnob rate;
    BoundSlider phase;
};

struct ModulationTab::MappingRow final : public juce::Component
{
    MappingRow (Ctx& c, ModulationTab& o, int i)
        : ctx (c), owner (o), row (i),
          curve (c, "Macro curve", labels::list (labels::curve),
                 [this] (const Preset& p) { const auto* m = mapping (p); return m ? (int) m->curve : 0; },
                 [this] (Preset& p, int v) { if (auto* m = mapping (p)) m->curve = (Curve) v; }),
          polarity (c, "Polarity", labels::list (labels::polarity),
                    [this] (const Preset& p) { const auto* m = mapping (p); return m ? (int) m->polarity : 0; },
                    [this] (Preset& p, int v) { if (auto* m = mapping (p)) m->polarity = (Polarity) v; }),
          amount (c, "", -1.0f, 1.0f, 0.001f, 0.0f, "",
                  [this] (const Preset& p) { const auto* m = mapping (p); return m ? m->amount : 0.0f; },
                  [this] (Preset& p, float v) { if (auto* m = mapping (p)) m->amount = v; })
    {
        amount.captionWidth = 0;
        amount.slider.setTooltip ("Amount: how far the macro moves this parameter at full throw (normalised; 1.0 = the whole range). 50 % macro is always neutral.");
        target.setTooltip ("Parameter controlled by this macro. Choose (none) to remove the mapping. Stepped parameters (waveform, routing, FX type) cannot be macro targets.");
        target.onChange = [this] {
            const int id = target.getSelectedId();
            if (id == 0) return;
            const int code = idToCode (id);
            const int macro = owner.selectedMacro;
            ctx.edit ([this, code, macro] (Preset& p) {
                auto& m = p.data.sound.macros[(size_t) macro];
                if (code < 0)
                {
                    if (row < m.numMappings)
                    {
                        for (int j = row; j + 1 < m.numMappings; ++j) m.mappings[(size_t) j] = m.mappings[(size_t) j + 1];
                        --m.numMappings;
                    }
                }
                else if (row < m.numMappings) m.mappings[(size_t) row].target = (int16_t) code;
                else if (m.numMappings < kMaxMacroMappings)
                {
                    auto& mp = m.mappings[(size_t) m.numMappings++];
                    mp = MacroMapping {};
                    mp.target = (int16_t) code;
                    mp.amount = 0.2f;
                }
            });
        };
        // Range: the window (in % of the parameter's full range) the macro may move this target in.
        range.setSliderStyle (juce::Slider::TwoValueHorizontal);
        range.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        range.setRange (0.0, 100.0, 1.0);
        range.setMinAndMaxValues (0.0, 100.0, juce::dontSendNotification);
        range.setColour (juce::Slider::trackColourId, col::violet);
        range.onValueChange = [this] {
            if (updating) return;
            const float lo = (float) range.getMinValue() * 0.01f, hi = (float) range.getMaxValue() * 0.01f;
            ctx.edit ([this, lo, hi] (Preset& p) { if (auto* m = mapping (p)) { m->min = lo; m->max = juce::jmax (lo, hi); } });
            showRange();
        };
        for (auto* comp : std::initializer_list<juce::Component*> { &target, &curve, &polarity, &amount, &range }) addAndMakeVisible (comp);
    }
    void showRange()
    {
        range.setTooltip ("Range: this macro keeps the target between " + juce::String (juce::roundToInt (range.getMinValue())) + " % and "
                          + juce::String (juce::roundToInt (range.getMaxValue())) + " % of the parameter's full range. Drag either end.");
    }
    // Column layout shared with the header labels painted by the tab.
    struct Columns { juce::Rectangle<int> target, amount, range, curve, polarity; };
    static Columns columns (juce::Rectangle<int> r)
    {
        Columns c;
        c.target = r.removeFromLeft (r.getWidth() * 32 / 100);
        c.polarity = r.removeFromRight (86);
        c.curve = r.removeFromRight (84);
        c.range = r.removeFromRight (juce::jlimit (60, 120, r.getWidth() * 38 / 100));
        c.amount = r;
        return c;
    }
    const MacroMapping* mapping (const Preset& p) const
    {
        const auto& m = p.data.sound.macros[(size_t) owner.selectedMacro];
        return row < m.numMappings ? &m.mappings[(size_t) row] : nullptr;
    }
    MacroMapping* mapping (Preset& p) const { return const_cast<MacroMapping*> (mapping (const_cast<const Preset&> (p))); }
    void resized() override
    {
        const auto c = columns (getLocalBounds());
        target.setBounds (c.target.reduced (2, 1));
        polarity.setBounds (c.polarity.reduced (2, 1));
        curve.setBounds (c.curve.reduced (2, 1));
        range.setBounds (c.range.reduced (6, 0));
        amount.setBounds (c.amount.reduced (2, 0));
    }
    void refresh (const Preset& p)
    {
        const auto* m = mapping (p);
        const int count = p.data.sound.macros[(size_t) owner.selectedMacro].numMappings;
        setVisible (row <= count); // existing rows plus one empty row to add a mapping
        target.setSelectedId (codeToId (m ? m->target : -1), juce::dontSendNotification);
        for (auto* comp : std::initializer_list<juce::Component*> { &curve, &polarity, &amount, &range }) comp->setEnabled (m != nullptr);
        curve.refreshFrom (p); polarity.refreshFrom (p); amount.refreshFrom (p);
        if (! range.isMouseButtonDown())
        {
            updating = true;
            range.setMinAndMaxValues (m ? m->min * 100.0 : 0.0, m ? m->max * 100.0 : 100.0, juce::dontSendNotification);
            updating = false;
            showRange();
        }
    }
    Ctx& ctx;
    ModulationTab& owner;
    int row;
    juce::ComboBox target;
    BoundCombo curve, polarity;
    BoundSlider amount;
    juce::Slider range;
    bool updating = false;
};

// Mod Envelope 2 (no parameter codes): a knob over one ADSR field, scaled like Mod Envelope 1's knob.
struct ModulationTab::Env2Knob final : public Knob
{
    Env2Knob (Ctx& c, int stage, const juce::String& caption) : Knob (caption), ctx (c), code (pc::modEnvA + stage), field (stage)
    {
        slider.setRange (0.0, 1.0, 0.0);
        slider.textFromValueFunction = [this] (double v) { return juce::String (formatParamValue (code, fromNorm (paramDesc (code), (float) v))); };
        setTypedValueRule (slider, paramDesc (code).unit, [this] (double v) {
            const auto& d = paramDesc (code);
            return (double) toNorm (d, (float) juce::jlimit ((double) d.min, (double) d.max, v));
        });
        slider.setTooltip ("Mod Envelope 2 " + juce::String (caption));
        slider.onValueChange = [this] {
            if (updating) return;
            const float v = fromNorm (paramDesc (code), (float) slider.getValue());
            ctx.edit ([this, v] (Preset& p) { ref (p.data.sound.engine.modEnv2) = v; });
        };
        slider.onReset = [this] { slider.setValue (toNorm (paramDesc (code), paramDesc (code).def), juce::sendNotificationSync); };
    }
    float& ref (ADSR& e) const { return field == 0 ? e.a : field == 1 ? e.d : field == 2 ? e.s : e.r; }
    void refresh (const Preset& p)
    {
        if (slider.isMouseButtonDown()) return;
        ADSR e = p.data.sound.engine.modEnv2;
        updating = true;
        slider.setValue (toNorm (paramDesc (code), ref (e)), juce::dontSendNotification);
        slider.updateText();
        updating = false;
    }
    Ctx& ctx;
    int code, field;
    bool updating = false;
};

ModulationTab::ModulationTab (Ctx& c)
    : ctx (c), envGraph (c, EnvelopeView::Source::ModEnvelope), env2Graph (c, EnvelopeView::Source::ModEnvelope2), matrixView (c)
{
    // sub-pages: the sources (and the filter, whose knobs are destinations), the 16 routes, the macro assignments
    static const char* const pageNames[kNumPages] = { "Sources", "Matrix", "Macros" };
    static const char* const pageTips[kNumPages] = {
        "The filter, the two LFOs and the two mod envelopes. Drag a source chip (bottom) onto a knob to modulate it.",
        "All 16 routes: source, destination, amount, polarity, curve, and why a route does nothing.",
        "What each macro moves (its assignments). Routes can move macros too: see Matrix." };
    for (int i = 0; i < kNumPages; ++i)
    {
        auto& b = pageButtons[i];
        b.setButtonText (pageNames[i]);
        b.setTooltip (pageTips[i]);
        b.setClickingTogglesState (false);
        b.setColour (juce::TextButton::buttonOnColourId, col::accent);
        b.setColour (juce::TextButton::textColourOnId, col::onAccent);
        b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < kNumPages - 1 ? juce::Button::ConnectedOnRight : 0));
        b.onClick = [this, i] { showPage (i); };
        addAndMakeVisible (b);
    }
    styleLabel (pageInfo, 11.5f);
    pageInfo.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (pageInfo);

    // Sources
    addChildComponent (envGraph);
    addChildComponent (env2Graph);
    for (int i = 0; i < 2; ++i) { lfos[i] = std::make_unique<LfoBox> (ctx, i); addChildComponent (*lfos[i]); }
    static const char* const envNames[4] = { "Attack", "Decay", "Sustain", "Release" };
    for (int i = 0; i < 4; ++i) addChildComponent (envKnobs.add (new ModelKnob (ctx, pc::modEnvA + i, envNames[i])));
    for (int i = 0; i < 4; ++i) addChildComponent (env2Knobs.add (new Env2Knob (ctx, i, envNames[i])));
    filterType = std::make_unique<BoundCombo> (ctx, "Filter type", labels::list (labels::filterType),
                                               [this] (const Preset& p) { return (int) p.data.sound.engine.filter.type; },
                                               [this] (Preset& p, int v) { p.data.sound.engine.filter.type = (FilterType) v; });
    addChildComponent (*filterType);
    static const char* const filterNames[3] = { "Cutoff", "Resonance", "Drive" };
    for (int i = 0; i < 3; ++i) addChildComponent (filterKnobs.add (new ModelKnob (ctx, pc::filterCutoff + i, filterNames[i])));

    // Matrix
    addChildComponent (matrixView);

    // Macros
    juce::StringArray macroNames;
    for (int i = 0; i < kNumMacros; ++i) macroNames.add ("Macro " + juce::String (i + 1));
    styleCombo (macroSelect, macroNames, "Choose the macro to edit");
    macroSelect.setSelectedItemIndex (0, juce::dontSendNotification);
    macroSelect.onChange = [this] { selectedMacro = juce::jmax (0, macroSelect.getSelectedItemIndex()); refresh (ctx.snapshot()); };
    addChildComponent (macroSelect);
    macroName.setFont (font (14.0f));
    macroName.setTooltip ("Display name of this macro in the Simple view. The host automation name stays \"Macro N\".");
    macroName.setInputRestrictions (24);
    auto commitName = [this] {
        const std::string name = macroName.getText().trim().toStdString();
        const int m = selectedMacro;
        if (name == ctx.snapshot().meta.macroNames[(size_t) m]) return;
        ctx.edit ([=] (Preset& p) { p.meta.macroNames[(size_t) m] = name; });
    };
    macroName.onReturnKey = commitName;
    macroName.onFocusLost = commitName;
    addChildComponent (macroName);
    for (int i = 0; i < kMaxMacroMappings; ++i) addChildComponent (mappings.add (new MappingRow (ctx, *this, i)));
    styleLabel (macroHint, 11.5f);
    styleLabel (macroRoutes, 12.0f, col::text);
    releaseKeysAfterTextEntry (*this); // this tab is not in the editor's hierarchy until it is shown
    macroHint.setText ("Up to 8 targets per macro. Pick a target in the empty row to add one. Range limits how far the macro can move a target.", juce::dontSendNotification);
    addChildComponent (macroHint);
    addChildComponent (macroRoutes);
    showPage (sourcesPage);
}

ModulationTab::~ModulationTab() = default;

void ModulationTab::showPage (int page)
{
    page = juce::jlimit (0, kNumPages - 1, page);
    // every button is set here (no radio group: turning one off in a group re-enters its onClick)
    for (int i = 0; i < kNumPages; ++i) pageButtons[i].setToggleState (i == page, juce::dontSendNotification);
    const bool changed = page != currentPage;
    currentPage = page;
    const bool src = page == sourcesPage, mat = page == matrixPage, mac = page == macrosPage;
    envGraph.setVisible (src);
    env2Graph.setVisible (src);
    for (auto& l : lfos) l->setVisible (src);
    for (auto* k : envKnobs) k->setVisible (src);
    for (auto* k : env2Knobs) k->setVisible (src);
    filterType->setVisible (src);
    for (auto* k : filterKnobs) k->setVisible (src);
    matrixView.setVisible (mat);
    for (auto* comp : std::initializer_list<juce::Component*> { &macroSelect, &macroName, &macroHint, &macroRoutes }) comp->setVisible (mac);
    for (auto* row : mappings) row->setVisible (mac);
    if (changed)
    {
        resized();
        repaint();
        refresh (ctx.snapshot());
        if (onPageChanged) onPageChanged();
    }
}

void ModulationTab::paint (juce::Graphics& g)
{
    if (currentPage == sourcesPage)
    {
        paintPanel (g, filterArea, "Filter");
        paintPanel (g, lfoArea, "LFOs");
        paintPanel (g, envArea, "Mod Envelope 1");
        paintPanel (g, env2Area, "Mod Envelope 2");
    }
    else if (currentPage == matrixPage) paintPanel (g, matrixArea, "Mod Matrix");
    else
    {
        paintPanel (g, macroArea, "Macro Editor");
        if (! mappings.isEmpty())
        {
            // column headers above the mapping rows
            const auto first = mappings[0]->getBounds();
            const auto c = MappingRow::columns (first.withY (first.getY() - 16).withHeight (14));
            g.setColour (col::textDim);
            g.setFont (font (11.0f));
            g.drawText ("Target", c.target.reduced (4, 0), juce::Justification::centredLeft);
            g.drawText ("Amount", c.amount.reduced (4, 0), juce::Justification::centredLeft);
            g.drawText ("Range", c.range.reduced (6, 0), juce::Justification::centredLeft);
            g.drawText ("Curve", c.curve.reduced (4, 0), juce::Justification::centredLeft);
            g.drawText ("Polarity", c.polarity.reduced (4, 0), juce::Justification::centredLeft);
        }
    }
}

void ModulationTab::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto bar = r.removeFromTop (kPageBarHeight);
    for (int i = 0; i < kNumPages; ++i) pageButtons[i].setBounds (bar.removeFromLeft (110).reduced (0, 2));
    bar.removeFromLeft (12);
    pageInfo.setBounds (bar);
    r.removeFromTop (6);
    filterArea = lfoArea = envArea = env2Area = matrixArea = macroArea = {};

    if (currentPage == sourcesPage)
    {
        // top: LFOs | filter; bottom: Mod Envelope 1 | Mod Envelope 2
        auto top = r.removeFromTop (juce::jlimit (176, 250, r.getHeight() * 47 / 100));
        r.removeFromTop (8);
        lfoArea = top.removeFromLeft (top.getWidth() * 56 / 100);
        top.removeFromLeft (8);
        filterArea = top;
        envArea = r.removeFromLeft ((r.getWidth() - 8) / 2);
        r.removeFromLeft (8);
        env2Area = r;

        auto f = panelContent (filterArea, 12, 8);
        filterType->setBounds (f.removeFromTop (28).removeFromLeft (juce::jmin (200, f.getWidth())));
        f.removeFromTop (4);
        layoutKnobRow (f, { filterKnobs.begin(), filterKnobs.end() }, 100);

        auto l = lfoArea.reduced (10).withTrimmedTop (22);
        lfos[0]->setBounds (l.removeFromTop (l.getHeight() / 2).reduced (0, 2));
        lfos[1]->setBounds (l.reduced (0, 2));
        const auto layoutEnv = [] (juce::Rectangle<int> area, juce::Component& graph, const std::vector<juce::Component*>& knobs) {
            auto e = area.reduced (8).withTrimmedTop (24);
            // knobs (exact values) to the right of the graph when there is room, below it otherwise
            if (e.getWidth() > e.getHeight() * 2)
            {
                auto knobArea = e.removeFromRight (juce::jmin (e.getWidth() / 2, 4 * 76));
                e.removeFromRight (6);
                graph.setBounds (e);
                const int kw = knobArea.getWidth() / 4;
                const int kh = juce::jmin (knobArea.getHeight(), 96);
                for (auto* k : knobs) k->setBounds (knobArea.removeFromLeft (kw).withSizeKeepingCentre (kw, kh));
            }
            else
            {
                auto knobRow = e.removeFromBottom (juce::jlimit (64, 88, e.getHeight() * 46 / 100));
                e.removeFromBottom (4);
                graph.setBounds (e);
                const int kw = knobRow.getWidth() / 4;
                for (auto* k : knobs) k->setBounds (knobRow.removeFromLeft (kw));
            }
        };
        layoutEnv (envArea, envGraph, { envKnobs.begin(), envKnobs.end() });
        layoutEnv (env2Area, env2Graph, { env2Knobs.begin(), env2Knobs.end() });
    }
    else if (currentPage == matrixPage)
    {
        matrixArea = r;
        matrixView.setBounds (matrixArea.reduced (8).withTrimmedTop (24));
    }
    else
    {
        macroArea = r;
        auto mc = macroArea.reduced (10).withTrimmedTop (26);
        auto head = mc.removeFromTop (26);
        macroSelect.setBounds (head.removeFromLeft (110));
        head.removeFromLeft (8);
        macroName.setBounds (head.removeFromLeft (juce::jmin (220, head.getWidth() / 3)));
        head.removeFromLeft (12);
        macroRoutes.setBounds (head);
        mc.removeFromTop (22); // room for the column headers
        macroHint.setBounds (mc.removeFromBottom (18));
        const int mh = juce::jmin (32, mc.getHeight() / kMaxMacroMappings);
        for (auto* row : mappings) row->setBounds (mc.removeFromTop (mh).reduced (0, 2));
    }
}

void ModulationTab::rebuildTargets (const Preset& p)
{
    const auto& s = p.data.sound;
    juce::String sig;
    for (auto& op : s.engine.operators) sig << (op.enabled ? '1' : '0');
    for (int i = 0; i < s.engine.numEdges; ++i) sig << (int) s.engine.edges[(size_t) i].from << (int) s.engine.edges[(size_t) i].to;
    for (auto& pr : p.data.fx.proc) sig << (pr.enabled ? 'e' : 'd');
    for (int j = 0; j < kNumModSlots; ++j) sig << (s.matrix[(size_t) j].enabled ? 'M' : 'm');
    if (sig == targetSignature) return;
    targetSignature = sig;
    for (auto* row : mappings) fillTargets (row->target, p);
}

void ModulationTab::refresh (const Preset& p)
{
    if (currentPage == sourcesPage)
    {
        for (auto& l : lfos) l->refresh (p);
        for (auto* k : envKnobs) k->refresh();
        for (auto* k : env2Knobs) k->refresh (p);
        envGraph.refresh (p);
        env2Graph.refresh (p);
        filterType->refreshFrom (p);
        const bool filterOn = p.data.sound.engine.filter.type != FilterType::Off;
        for (auto* k : filterKnobs) { k->refresh(); k->setAlpha (filterOn || k->getCode() == pc::filterDrive ? 1.0f : 0.45f); }
        pageInfo.setText ({}, juce::dontSendNotification);
    }
    else if (currentPage == matrixPage)
    {
        matrixView.refresh (p);
        pageInfo.setText (juce::String (modui::usedRoutes (p)) + " of " + juce::String (kNumModRoutes) + " routes in use. Add one: drag a source chip onto a knob, right-click a knob, or pick a source in an empty row.",
                          juce::dontSendNotification);
    }
    else
    {
        rebuildTargets (p);
        for (auto* row : mappings) row->refresh (p);
        // A different preset (or slot) replaces the text even while the field has focus, so a pending
        // edit can never be committed onto the wrong sound.
        const juce::String owner = juce::String (p.meta.patchId) + ":" + juce::String (selectedMacro);
        const bool otherOwner = owner != macroNameOwner;
        macroNameOwner = owner;
        if (otherOwner || ! macroName.hasKeyboardFocus (true))
            macroName.setText (p.meta.macroNames[(size_t) selectedMacro], juce::dontSendNotification);
        // routes that move this macro (they act before its assignments)
        juce::StringArray into;
        for (int j = 0; j < kNumModRoutes; ++j)
        {
            const auto& m = p.data.sound.matrix[(size_t) j];
            if (m.target == pc::macroDest (selectedMacro) && ! modui::routeIsEmpty (m))
                into.add (modui::sourceName (m.source) + " " + modui::depthText (m.depth) + " (route " + juce::String (j + 1) + (m.enabled ? ")" : ", off)"));
        }
        macroRoutes.setText (into.isEmpty() ? juce::String ("No route moves this macro.") : "Moved by: " + into.joinIntoString (", "), juce::dontSendNotification);
        pageInfo.setText ({}, juce::dontSendNotification);
    }
}
} // namespace ui
