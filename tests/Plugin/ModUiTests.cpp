// The Mod Matrix on the Advanced view (docs/DECISIONS.md D-081): the Filter & Mod sub-pages, the source chips only
// below pages with drop targets, no scrolling at the smallest window, adding routes by drop / menus, the knob menu,
// the rings and the reasons a route does not work.
#include "TestFramework.h"
#include "Plugin/PluginEditor.h"
#include <CoreFoundation/CoreFoundation.h>

namespace
{
using namespace fmlume;
void pump (int ms = 60) { CFRunLoopRunInMode (kCFRunLoopDefaultMode, ms / 1000.0, false); }

ui::ModelKnob* findKnob (juce::Component& root, int code)
{
    if (auto* k = dynamic_cast<ui::ModelKnob*> (&root); k != nullptr && k->getCode() == code) return k;
    for (auto* child : root.getChildren())
        if (auto* k = findKnob (*child, code)) return k;
    return nullptr;
}

juce::Button* findButton (juce::Component& root, const juce::String& text)
{
    if (auto* b = dynamic_cast<juce::Button*> (&root); b != nullptr && b->getButtonText() == text) return b;
    for (auto* child : root.getChildren())
        if (auto* b = findButton (*child, text)) return b;
    return nullptr;
}

juce::Button* findShownButton (juce::Component& root, const juce::String& text)
{
    if (! root.isVisible()) return nullptr;
    if (auto* b = dynamic_cast<juce::Button*> (&root); b != nullptr && b->getButtonText() == text) return b;
    for (auto* child : root.getChildren())
        if (auto* b = findShownButton (*child, text)) return b;
    return nullptr;
}

bool hasViewport (juce::Component& c)
{
    if (dynamic_cast<juce::TextEditor*> (&c) != nullptr) return false; // a text field's own viewport scrolls its text
    if (dynamic_cast<juce::Viewport*> (&c) != nullptr) return true;
    for (auto* child : c.getChildren())
        if (hasViewport (*child)) return true;
    return false;
}

struct Editor
{
    FmlumeAudioProcessor processor;
    std::unique_ptr<juce::AudioProcessorEditor> owned;
    FmlumeAudioProcessorEditor* ed = nullptr;
    Editor()
    {
        processor.prepareToPlay (48000.0, 512);
        owned.reset (processor.createEditor());
        ed = dynamic_cast<FmlumeAudioProcessorEditor*> (owned.get());
        if (ed != nullptr)
        {
            ed->getHeader().viewSwitch.button (1).triggerClick(); // ADVANCED
            pump();
        }
    }
    ui::AdvancedPage& adv() { return ed->getAdvanced(); }
    Preset preset() { return processor.withModel ([] (PatchController& c) { return c.preset(); }); }
    void edit (const std::function<void (Preset&)>& fn) { processor.withModel ([&] (PatchController& c) { return c.edit (fn); }); }
    void show (int tab, int page = 0)
    {
        adv().tabs.setCurrentTabIndex (tab);
        if (tab == ui::AdvancedPage::filterModTab) adv().modulationTab().showPage (page);
        pump();
    }
};

void clearRoutes (Preset& p)
{
    for (auto& m : p.data.sound.matrix) m = ModSlot {};
}
} // namespace

FM_TEST ("modui", "Tabs: drop-target pages first; Filter & Mod has Sources / Matrix / Macros with exactly one chosen; the chips only below drop-target pages")
{
    Editor e;
    CHECK (e.ed != nullptr);
    if (e.ed == nullptr) return;
    auto& adv = e.adv();
    CHECK (adv.tabs.getTabNames() == juce::StringArray ({ "Operators", "Filter & Mod", "FX", "Rhythm", "Performance" }));
    struct Case { int tab, page; bool chips; };
    for (const auto c : { Case { 0, 0, true }, Case { 1, 0, true }, Case { 1, 1, false }, Case { 1, 2, false }, Case { 1, 3, false },
                          Case { 2, 0, true }, Case { 3, 0, false }, Case { 4, 0, false }, Case { 1, 0, true } })
    {
        e.show (c.tab, c.page);
        CHECK (adv.showsSourceBar() == c.chips);
        CHECK (adv.sourceBar().isVisible() == c.chips);
        if (c.tab == ui::AdvancedPage::filterModTab)
        {
            int chosen = 0;
            for (const char* name : { "Global Sources", "Voice Sources", "Matrix", "Macros" })
                if (auto* b = findButton (adv, name)) chosen += b->getToggleState() ? 1 : 0;
            CHECK (chosen == 1);
            CHECK (adv.modulationTab().page() == c.page);
        }
    }
    // three groups: 8 global, 4 voice (D-082), 8 macros
    CHECK (adv.sourceBar().numChips() == 20);
    CHECK (adv.sourceBar().chipSource (0) == ModSource::LFO1 && adv.sourceBar().chipSource (3) == ModSource::ModEnv2
           && adv.sourceBar().chipSource (8) == ModSource::VoiceLFO && adv.sourceBar().chipSource (11) == ModSource::VoiceKeytrack
           && adv.sourceBar().chipSource (19) == ModSource::Macro8);
    // at the smallest window the chips stay wide enough to read and do not overlap
    e.ed->setSize (960, 660);
    pump();
    e.show (0, 0);
    int narrowest = 1000;
    for (int i = 0; i < adv.sourceBar().numChips(); ++i)
    {
        const auto r = adv.sourceBar().chip (i).getBounds();
        narrowest = juce::jmin (narrowest, r.getWidth());
        if (i > 0) CHECK (adv.sourceBar().chip (i - 1).getBounds().getRight() <= r.getX());
        CHECK (r.getHeight() >= 26);
    }
    std::printf ("    960 x 660: narrowest chip %d px\n", narrowest);
    CHECK (narrowest >= 34);
}

FM_TEST ("modui", "No scrolling: at the default and the smallest window every page fits, and the Matrix shows all 16 rows")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    for (const auto size : { juce::Point<int> (1200, 800), juce::Point<int> (960, 660) })
    {
        e.ed->setSize (size.x, size.y);
        pump();
        e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::matrixPage);
        CHECK (! hasViewport (adv));
        auto& view = adv.modulationTab().matrix();
        const auto inAdv = [&adv] (juce::Component& c) { return adv.getLocalArea (&c, c.getLocalBounds()); };
        const auto visible = adv.getLocalBounds();
        CHECK (view.getHeight() >= ui::ModMatrixView::kMinHeight);
        for (int i = 0; i < kNumModRoutes; ++i)
        {
            const auto r = inAdv (view.rowComponent (i));
            CHECK (visible.contains (r));
            CHECK (r.getHeight() >= ui::ModMatrixView::kMinRowHeight - 2); // 1 px gap above and below each row
            if (i == 0) std::printf ("    %d x %d: matrix rows %d px high\n", size.x, size.y, r.getHeight());
        }
        for (int t = 0; t < adv.tabs.getNumTabs(); ++t)
            for (int page = 0; page < (t == ui::AdvancedPage::filterModTab ? ui::ModulationTab::kNumPages : 1); ++page)
            {
                e.show (t, page);
                CHECK (! hasViewport (adv));
                if (adv.sourceBar().isVisible()) CHECK (visible.contains (inAdv (adv.sourceBar())));
            }
    }
}

FM_TEST ("modui", "Adding routes: a drop, a chip's destination menu and the knob menu add one; loops and a full matrix are refused")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    e.edit (clearRoutes);
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    auto* cutoff = findKnob (adv, pc::filterCutoff);
    CHECK (cutoff != nullptr && cutoff->isModDestination());
    if (cutoff == nullptr) return;
    CHECK (adv.canDropSource (pc::filterCutoff, ModSource::LFO1));
    adv.dropSource (pc::filterCutoff, ModSource::LFO1);
    auto p = e.preset();
    CHECK (p.data.sound.matrix[0].source == ModSource::LFO1 && p.data.sound.matrix[0].target == pc::filterCutoff);
    CHECK (std::fabs (p.data.sound.matrix[0].depth - ui::modui::kNewRouteDepth) < 1e-6f && p.data.sound.matrix[0].enabled);
    adv.applySourceMenu (ModSource::ModEnv2, pc::op (0, kOpFeedback) + 1); // a chip's menu: item id = code + 1
    adv.applyKnobMenu (*cutoff, ui::AdvancedPage::kAddBase + (int) ModSource::Velocity);
    p = e.preset();
    CHECK (p.data.sound.matrix[1].source == ModSource::ModEnv2 && p.data.sound.matrix[1].target == pc::op (0, kOpFeedback));
    CHECK (p.data.sound.matrix[2].source == ModSource::Velocity && p.data.sound.matrix[2].target == pc::filterCutoff);
    // loops: never offered, never added
    CHECK (! adv.canDropSource (pc::lfo1Rate, ModSource::LFO1));
    CHECK (! adv.canDropSource (pc::macroDest (2), ModSource::Macro1));
    CHECK (adv.canDropSource (pc::macroDest (2), ModSource::LFO1));
    adv.dropSource (pc::lfo1Rate, ModSource::LFO1);
    CHECK (ui::modui::usedRoutes (e.preset()) == 3);
    // all 16 in use: nothing more
    e.edit ([] (Preset& q) {
        for (int j = 0; j < kNumModRoutes; ++j)
        {
            auto& m = q.data.sound.matrix[(size_t) j];
            m.source = ModSource::LFO2; m.target = (int16_t) pc::filterCutoff; m.depth = 0.1f; m.enabled = true;
        }
    });
    CHECK (! adv.canDropSource (pc::filterRes, ModSource::LFO1));
    const auto before = e.preset();
    adv.dropSource (pc::filterRes, ModSource::LFO1);
    CHECK (ui::modui::usedRoutes (e.preset()) == kNumModRoutes);
    for (int j = 0; j < kNumModRoutes; ++j) CHECK (e.preset().data.sound.matrix[(size_t) j].target == before.data.sound.matrix[(size_t) j].target);
}

FM_TEST ("modui", "The knob menu: amount, polarity, on / off and remove change only that route; the ring shows the range and follows")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    e.edit ([] (Preset& p) {
        clearRoutes (p);
        auto& m = p.data.sound.matrix[3];
        m.source = ModSource::LFO1; m.target = (int16_t) pc::filterCutoff; m.depth = 0.2f; m.enabled = true;
    });
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    auto* knob = findKnob (adv, pc::filterCutoff);
    if (knob == nullptr) { CHECK (false); return; }
    const auto ring = [&] { adv.refresh (e.preset()); return knob->ring(); };
    auto r = ring();
    CHECK (r.shown && std::fabs (r.low + 0.2f) < 1e-6f && std::fabs (r.high - 0.2f) < 1e-6f); // an LFO: both ways
    const int base = ui::AdvancedPage::kRouteBase + 3 * ui::AdvancedPage::kRouteStride;
    CHECK (adv.buildKnobMenu (pc::filterCutoff).getNumItems() > 0);
    adv.applyKnobMenu (*knob, base + ui::AdvancedPage::kAmountBase + 1); // +50 %
    CHECK (std::fabs (e.preset().data.sound.matrix[3].depth - 0.5f) < 1e-6f);
    adv.applyKnobMenu (*knob, base + ui::AdvancedPage::kPolarityBase + (int) RoutePolarity::Unipolar);
    CHECK (e.preset().data.sound.matrix[3].polarity == RoutePolarity::Unipolar);
    r = ring();
    CHECK (r.shown && std::fabs (r.low) < 1e-6f && std::fabs (r.high - 0.5f) < 1e-6f); // unipolar: one way
    adv.applyKnobMenu (*knob, base + ui::AdvancedPage::kAmountBase + 6);                 // -50 %
    r = ring();
    CHECK (r.shown && std::fabs (r.low + 0.5f) < 1e-6f && std::fabs (r.high) < 1e-6f);
    adv.applyKnobMenu (*knob, base + ui::AdvancedPage::kToggleOn);
    CHECK (! e.preset().data.sound.matrix[3].enabled);
    CHECK (! ring().shown); // a route that is off: no ring
    adv.applyKnobMenu (*knob, base + ui::AdvancedPage::kToggleOn);
    CHECK (e.preset().data.sound.matrix[3].enabled && ring().shown);
    for (int j = 0; j < kNumModRoutes; ++j)
        if (j != 3) CHECK (ui::modui::routeIsEmpty (e.preset().data.sound.matrix[(size_t) j]));
    adv.applyKnobMenu (*knob, base + ui::AdvancedPage::kShowInMatrix);
    CHECK (adv.tabs.getCurrentTabIndex() == ui::AdvancedPage::filterModTab && adv.modulationTab().page() == ui::ModulationTab::matrixPage);
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    knob = findKnob (adv, pc::filterCutoff);
    if (knob == nullptr) { CHECK (false); return; }
    adv.applyKnobMenu (*knob, base + ui::AdvancedPage::kRemove);
    CHECK (ui::modui::routeIsEmpty (e.preset().data.sound.matrix[3]));
    CHECK (! ring().shown);
    // a knob that is not a modulation destination gets no ring (Phase is not one)
    e.show (ui::AdvancedPage::operatorsTab);
    if (auto* phase = findKnob (adv, pc::op (0, kOpPhaseOffset))) CHECK (! phase->isModDestination() && ! phase->ring().shown);
}

FM_TEST ("modui", "Reasons a route does nothing: off, loop, an operator that is off, Amount 0, a macro without assignments")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto set = [] (Preset& p, int j, ModSource s, int t, float d, bool on = true) {
        auto& m = p.data.sound.matrix[(size_t) j];
        m = ModSlot {}; m.source = s; m.target = (int16_t) t; m.depth = d; m.enabled = on;
    };
    Preset p = e.preset();
    clearRoutes (p);
    set (p, 0, ModSource::LFO1, pc::filterCutoff, 0.3f);
    set (p, 1, ModSource::LFO1, pc::filterCutoff, 0.3f, false);
    set (p, 2, ModSource::Macro1, pc::macroDest (1), 0.3f);
    set (p, 3, ModSource::LFO1, pc::filterCutoff, 0.0f);
    p.data.sound.engine.operators[5].enabled = false;
    set (p, 4, ModSource::LFO1, pc::op (5, kOpLevel), 0.3f);
    p.data.sound.macros[6].numMappings = 0;
    set (p, 5, ModSource::LFO1, pc::macroDest (6), 0.3f);
    const HostParams host;
    CHECK (ui::modui::routeProblem (p, host, 0).isEmpty());
    CHECK (ui::modui::routeProblem (p, host, 1) == "Off");
    CHECK (ui::modui::routeProblem (p, host, 2).startsWith ("Loop"));
    CHECK (ui::modui::routeProblem (p, host, 3) == "Amount is 0");
    CHECK (ui::modui::routeProblem (p, host, 4) == "Operator 6 is off");
    CHECK (ui::modui::routeProblem (p, host, 5).isNotEmpty());
    // the model itself switches a loop off; the reason still says why
    e.edit ([&p] (Preset& q) { q.data.sound.matrix = p.data.sound.matrix; });
    const auto stored = e.preset();
    CHECK (! stored.data.sound.matrix[2].enabled);
    CHECK (ui::modui::routeProblem (stored, host, 2).startsWith ("Loop"));
}

FM_TEST ("state", "Mod Matrix in a project state: 16 routes, polarity, Mod Envelope 2 and macro destinations restore to the same sound")
{
    const auto render = [] (FmlumeAudioProcessor& p) {
        p.prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> buffer (2, 256), all (2, 256 * 120);
        for (int b = 0; b < 120; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), 0);
            if (b == 80) midi.addEvent (juce::MidiMessage::noteOff (1, 57), 0);
            buffer.clear();
            p.processBlock (buffer, midi);
            for (int ch = 0; ch < 2; ++ch) all.copyFrom (ch, b * 256, buffer, ch, 0, 256);
        }
        return all;
    };
    FmlumeAudioProcessor a;
    a.withModel ([] (PatchController& c) {
        return c.edit ([] (Preset& p) {
            const ModSource sources[] = { ModSource::LFO1, ModSource::LFO2, ModSource::ModEnv, ModSource::ModEnv2 };
            const int targets[] = { pc::filterCutoff, pc::op (0, kOpFeedback), pc::filterDrive, pc::macroDest (1) };
            for (int j = 0; j < kNumModRoutes; ++j)
            {
                auto& m = p.data.sound.matrix[(size_t) j];
                m = ModSlot {};
                m.source = sources[j % 4];
                m.target = (int16_t) (j < 4 ? targets[j] : pc::op (j % kNumOps, kOpLevel));
                m.depth = (j % 2 == 0 ? 0.05f : -0.04f) * (float) (1 + j % 3);
                m.polarity = (RoutePolarity) (j % 3);
                m.enabled = j != 13;
            }
            p.data.sound.engine.modEnv2 = { 0.2f, 0.7f, 0.3f, 0.5f };
        });
    });
    juce::MemoryBlock state;
    a.getStateInformation (state);
    FmlumeAudioProcessor b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    const auto pa = a.withModel ([] (PatchController& c) { return c.preset(); });
    const auto pb = b.withModel ([] (PatchController& c) { return c.preset(); });
    for (int j = 0; j < kNumModRoutes; ++j)
    {
        const auto &x = pa.data.sound.matrix[(size_t) j], &y = pb.data.sound.matrix[(size_t) j];
        CHECK (x.source == y.source && x.target == y.target && x.depth == y.depth && x.polarity == y.polarity && x.enabled == y.enabled);
    }
    CHECK (pa.data.sound.engine.modEnv2.a == pb.data.sound.engine.modEnv2.a
           && pa.data.sound.engine.modEnv2.r == pb.data.sound.engine.modEnv2.r);
    const auto ra = render (a), rb = render (b);
    double diff = 0.0, peak = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < ra.getNumSamples(); ++i)
        {
            diff = std::max (diff, (double) std::fabs (ra.getSample (ch, i) - rb.getSample (ch, i)));
            peak = std::max (peak, (double) std::fabs (ra.getSample (ch, i)));
        }
    CHECK (peak > 0.01);
    CHECK (diff == 0.0);
    // saved again: the same bytes
    juce::MemoryBlock again;
    b.getStateInformation (again);
    CHECK (again == state);
}

FM_TEST ("modui", "Voice sources: a chip makes a per-note route on an operator, a newest-note route on the filter; the Matrix says which")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    e.edit (clearRoutes);
    e.show (ui::AdvancedPage::operatorsTab);
    CHECK (adv.canDropSource (pc::op (0, kOpLevel), ModSource::VoiceVelocity));
    adv.dropSource (pc::op (0, kOpLevel), ModSource::VoiceVelocity);
    adv.dropSource (pc::filterCutoff, ModSource::VoiceModEnv);
    auto p = e.preset();
    CHECK (p.data.sound.matrix[0].source == ModSource::VoiceVelocity && ui::modui::routeRunsPerVoice (p.data.sound.matrix[0]));
    CHECK (p.data.sound.matrix[1].source == ModSource::VoiceModEnv && ! ui::modui::routeRunsPerVoice (p.data.sound.matrix[1]));
    CHECK (ui::modui::routeEffect (p.data.sound.matrix[1]).contains ("newest note"));
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::matrixPage);
    adv.refresh (e.preset());
    auto scopeOf = [&] (int j) {
        juce::String text;
        for (auto* c : adv.modulationTab().matrix().rowComponent (j).getChildren())
            if (auto* l = dynamic_cast<juce::Label*> (c); l != nullptr && (l->getText() == "Voice" || l->getText() == "Global")) text = l->getText();
        return text;
    };
    CHECK (scopeOf (0) == "Voice");
    CHECK (scopeOf (1) == "Global");
    CHECK (scopeOf (2).isEmpty()); // an empty route
    // the knob menu groups the sources: Global, Voice (here: each note), Macros
    e.show (ui::AdvancedPage::operatorsTab);
    const auto menu = adv.buildKnobMenu (pc::op (1, kOpLevel));
    bool voiceHeading = false;
    for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
        voiceHeading = voiceHeading || it.getItem().text == "Voice: each note by itself";
    CHECK (voiceHeading);
}

FM_TEST ("modui", "Indirect loops are refused on screen and explained (LFO 1 -> LFO 2 Rate while LFO 2 -> LFO 1 Rate)")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    e.edit ([] (Preset& p) {
        clearRoutes (p);
        auto& m = p.data.sound.matrix[0];
        m.source = ModSource::LFO2; m.target = (int16_t) pc::lfo1Rate; m.depth = 0.2f; m.enabled = true;
        p.data.sound.engine.lfo[0].sync = p.data.sound.engine.lfo[1].sync = false;
    });
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    CHECK (! adv.canDropSource (pc::lfo2Rate, ModSource::LFO1));
    CHECK (adv.canDropSource (pc::lfo2Rate, ModSource::ModWheel));
    adv.dropSource (pc::lfo2Rate, ModSource::LFO1);
    CHECK (ui::modui::usedRoutes (e.preset()) == 1);
    // the same route arriving in data (a file) is kept, switched off, with the reason
    Preset p = e.preset();
    auto& m = p.data.sound.matrix[5];
    m.source = ModSource::LFO1; m.target = (int16_t) pc::lfo2Rate; m.depth = 0.2f; m.enabled = true;
    CHECK (ui::modui::routeProblem (p, {}, 5).startsWith ("Loop"));
    CHECK (ui::modui::routeProblem (p, {}, 0).isEmpty());
}

FM_TEST ("modui", "Voice Sources page: the Voice LFO and Voice Mod Envelope settings, no chips, no scrolling at the smallest window")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    for (const auto size : { juce::Point<int> (1200, 800), juce::Point<int> (960, 660) })
    {
        e.ed->setSize (size.x, size.y);
        pump();
        e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::voicePage);
        CHECK (! adv.sourceBar().isVisible());
        CHECK (! hasViewport (adv));
        CHECK (findShownButton (adv, "Retrigger") != nullptr); // the Voice LFO's (LFO 1 / 2 are on Global Sources)
        CHECK (adv.modulationTab().voiceNowLabel().isVisible());
        CHECK (adv.getLocalBounds().contains (adv.getLocalArea (&adv.modulationTab().voiceNowLabel(), adv.modulationTab().voiceNowLabel().getLocalBounds())));
    }
    auto* retrig = findShownButton (adv, "Retrigger");
    if (retrig == nullptr) return;
    const bool before = e.preset().data.sound.engine.voiceLfo.retrig;
    retrig->triggerClick();
    pump();
    CHECK (e.preset().data.sound.engine.voiceLfo.retrig != before);
}

FM_TEST ("state", "Voice routes and the voice source settings restore from a project state to the same sound")
{
    const auto render = [] (FmlumeAudioProcessor& p) {
        p.prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> buffer (2, 256), all (2, 256 * 100);
        for (int b = 0; b < 100; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0) { midi.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 30), 0); midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 120), 0); }
            if (b == 70) { midi.addEvent (juce::MidiMessage::noteOff (1, 57), 0); midi.addEvent (juce::MidiMessage::noteOff (1, 64), 0); }
            buffer.clear();
            p.processBlock (buffer, midi);
            for (int ch = 0; ch < 2; ++ch) all.copyFrom (ch, b * 256, buffer, ch, 0, 256);
        }
        return all;
    };
    FmlumeAudioProcessor a;
    a.withModel ([] (PatchController& c) {
        return c.edit ([] (Preset& p) {
            clearRoutes (p);
            const ModSource src[] = { ModSource::VoiceVelocity, ModSource::VoiceKeytrack, ModSource::VoiceLFO, ModSource::VoiceModEnv };
            for (int j = 0; j < 4; ++j)
            {
                auto& m = p.data.sound.matrix[(size_t) (j * 4)];
                m.source = src[j];
                m.target = (int16_t) (j == 3 ? pc::filterCutoff : pc::op (j, kOpLevel));
                m.depth = -0.2f;
                m.enabled = true;
            }
            p.data.sound.engine.voiceLfo = { LfoShape::Triangle, false, 7.0f, 9, 0.3f, true };
            p.data.sound.engine.voiceModEnv = { 0.05f, 0.4f, 0.2f, 0.3f };
        });
    });
    juce::MemoryBlock state;
    a.getStateInformation (state);
    FmlumeAudioProcessor b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    const auto pb = b.withModel ([] (PatchController& c) { return c.preset(); });
    CHECK (pb.data.sound.matrix[8].source == ModSource::VoiceLFO && pb.data.sound.engine.voiceLfo.rateHz == 7.0f);
    CHECK (pb.data.sound.engine.voiceModEnv.d == 0.4f);
    const auto ra = render (a), rb = render (b);
    double diff = 0.0, peak = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < ra.getNumSamples(); ++i)
        {
            diff = std::max (diff, (double) std::fabs (ra.getSample (ch, i) - rb.getSample (ch, i)));
            peak = std::max (peak, (double) std::fabs (ra.getSample (ch, i)));
        }
    CHECK (peak > 0.01);
    CHECK (diff == 0.0);
}

FM_TEST ("modui", "While a chip is dragged: knobs a drop would add a route to are marked, the others dimmed with the reason; JUCE finds the knob as the drop target")
{
    Editor e;
    CHECK (e.ed != nullptr);
    if (e.ed == nullptr) return;
    auto& adv = e.adv();
    e.edit ([] (Preset& p) { clearRoutes (p); });
    e.show (ui::AdvancedPage::operatorsTab);
    auto* level = findKnob (adv, pc::op (0, kOpLevel));
    auto* attack = findKnob (adv, pc::op (0, kOpEnvA));
    CHECK (level != nullptr && attack != nullptr);
    if (level == nullptr || attack == nullptr) return;
    adv.updateDragHints ((int) ModSource::LFO1);
    CHECK (adv.dragHintFor (*level) == 1);
    CHECK (adv.dragHintFor (*attack) == 2); // envelope times are not destinations
    CHECK (ui::modui::dropProblem (e.preset(), ModSource::LFO1, pc::op (0, kOpEnvA)).contains ("not a modulation destination"));
    // the way JUCE looks for a drop target: the component under the point, then its parents
    auto targetAt = [&] (ui::ModelKnob& k) -> juce::DragAndDropTarget* {
        const auto at = adv.getLocalArea (&k, k.slider.getBounds()).getCentre();
        const juce::DragAndDropTarget::SourceDetails details (ui::modSourceDragPrefix + juce::String ((int) ModSource::LFO1), nullptr, {});
        for (auto* c = adv.getComponentAt (at); c != nullptr; c = c->getParentComponent())
            if (auto* t = dynamic_cast<juce::DragAndDropTarget*> (c); t != nullptr && t->isInterestedInDragSource (details)) return t;
        return nullptr;
    };
    CHECK (targetAt (*level) == level);
    CHECK (targetAt (*attack) == nullptr);
    adv.updateDragHints (-1);
    CHECK (adv.dragHintFor (*level) == 0);
    // all 16 routes used: every knob is dimmed, and the reason says so
    e.edit ([] (Preset& p) {
        for (auto& m : p.data.sound.matrix) { m = ModSlot {}; m.source = ModSource::LFO2; m.target = (int16_t) pc::filterCutoff; m.depth = 0.1f; m.enabled = true; }
    });
    pump();
    adv.updateDragHints ((int) ModSource::LFO1);
    CHECK (adv.dragHintFor (*level) == 2);
    CHECK (ui::modui::dropProblem (e.preset(), ModSource::LFO1, pc::op (0, kOpLevel)).contains ("16 routes"));
    adv.updateDragHints (-1);
}

FM_TEST ("modui", "Ring handles: each route has a handle at the end of its amount; dragging it up or down changes only that route (Shift = fine); the knob itself still turns elsewhere")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    e.edit ([] (Preset& p) {
        clearRoutes (p);
        auto& a = p.data.sound.matrix[3];
        a.source = ModSource::LFO1; a.target = (int16_t) pc::filterCutoff; a.depth = 0.2f; a.enabled = true;
        auto& b = p.data.sound.matrix[5];
        b.source = ModSource::LFO2; b.target = (int16_t) pc::filterCutoff; b.depth = -0.3f; b.enabled = true;
    });
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    auto* knob = findKnob (adv, pc::filterCutoff);
    if (knob == nullptr) { CHECK (false); return; }
    adv.refresh (e.preset());
    // no source selected: a knob with several routes shows the count badge, not stacked handles (PS-002 R32)
    CHECK (knob->ring().shown && knob->ring().handles.empty() && knob->ring().routeCount == 2 && knob->routeBadgeShown());
    // a selected source: its route's handle
    adv.selectSource (ModSource::LFO2);
    CHECK (knob->ring().handles.size() == 1 && knob->ring().handles[0].route == 5 && std::fabs (knob->ring().handles[0].depth + 0.3f) < 1e-6f);
    adv.selectSource (ModSource::LFO1);
    const auto& r = knob->ring();
    CHECK (r.shown && r.handles.size() == 1);
    if (r.handles.size() != 1) return;
    CHECK (r.handles[0].route == 3 && std::fabs (r.handles[0].depth - 0.2f) < 1e-6f);

    // the handle is found where it is drawn, and the mouse there reaches the handle layer, not the slider
    const auto at = knob->handlePoint (3);
    CHECK (knob->handleAt (at) == 3);
    auto* hit = adv.getComponentAt (adv.getLocalPoint (knob, at).roundToInt());
    CHECK (hit != nullptr && hit != &knob->slider && hit->getParentComponent() == knob);
    // the knob's centre still belongs to the slider
    const auto centre = knob->slider.getBounds().getCentre();
    CHECK (knob->handleAt (centre.toFloat()) == -1);
    CHECK (adv.getComponentAt (adv.getLocalPoint (knob, centre)) != hit);
    if (hit == nullptr) return;

    // a real press and drag on the layer: 40 px up = +20 %
    const auto event = [&] (juce::Point<float> pos, juce::ModifierKeys mods) {
        const auto now = juce::Time::getCurrentTime();
        const auto local = hit->getLocalPoint (knob, pos), down = hit->getLocalPoint (knob, at);
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), local, mods, juce::MouseInputSource::defaultPressure,
                                 juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                 juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, hit, hit, now, down, now, 1, true);
    };
    const double valueBefore = knob->slider.getValue();
    hit->mouseDown (event (at, juce::ModifierKeys::leftButtonModifier));
    CHECK (knob->activeHandle() == 3);
    hit->mouseDrag (event (at.translated (0.0f, -40.0f), juce::ModifierKeys::leftButtonModifier));
    CHECK (std::fabs (e.preset().data.sound.matrix[3].depth - 0.4f) < 1e-4f);
    // Shift: 10 px more = +1 %
    hit->mouseDrag (event (at.translated (0.0f, -50.0f), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier)));
    CHECK (std::fabs (e.preset().data.sound.matrix[3].depth - 0.41f) < 1e-4f);
    hit->mouseUp (event (at.translated (0.0f, -50.0f), juce::ModifierKeys::leftButtonModifier));
    CHECK (knob->activeHandle() == -1 || knob->activeHandle() == 3); // (hover may stay)
    CHECK (std::fabs (e.preset().data.sound.matrix[3].depth - 0.41f) < 1e-4f);
    CHECK (std::fabs (e.preset().data.sound.matrix[5].depth + 0.3f) < 1e-6f); // the other route is untouched
    CHECK (knob->slider.getValue() == valueBefore);                            // and so is the knob's value
    CHECK (adv.routeHandleText (*knob, 3).contains ("LFO 1") && adv.routeHandleText (*knob, 3).contains ("+41 %"));
    adv.refresh (e.preset());
    CHECK (std::fabs (knob->ring().handles[0].depth - 0.41f) < 1e-4f);

    // the amount stops at -100 % .. +100 %
    adv.selectSource (ModSource::LFO2);
    knob->beginHandleDrag (5);
    knob->handleDragged (1000.0f, false);
    knob->endHandleDrag();
    CHECK (std::fabs (e.preset().data.sound.matrix[5].depth + 1.0f) < 1e-6f);

    // a route that is off has no handle (and no ring), so nothing to grab
    e.edit ([] (Preset& p) { p.data.sound.matrix[3].enabled = false; p.data.sound.matrix[5].enabled = false; });
    adv.refresh (e.preset());
    CHECK (knob->ring().handles.empty() && knob->handleAt (at) == -1);
}

FM_TEST ("modui", "The live dot: only while the audio runs and something moves the value (a note, or the value off the knob's); held 0.3 s; none when the audio stops")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    e.edit ([] (Preset& p) {
        clearRoutes (p);
        auto& m = p.data.sound.matrix[0];
        m.source = ModSource::ModWheel; m.target = (int16_t) pc::filterCutoff; m.depth = 0.5f; m.enabled = true;
    });
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    auto* knob = findKnob (adv, pc::filterCutoff);
    if (knob == nullptr) { CHECK (false); return; }
    adv.refresh (e.preset());
    const auto block = [&] (juce::MidiBuffer midi = {}) {
        juce::AudioBuffer<float> buffer (2, 512);
        buffer.clear();
        e.processor.processBlock (buffer, midi);
    };
    juce::uint32 now = 1000;
    adv.updateLive (now);
    CHECK (knob->ring().shown && ! knob->ring().liveShown); // no audio: a ring, no dot
    // the audio runs, no note, the wheel at 0: nothing moves the value
    block(); now += 40; adv.updateLive (now);
    CHECK (! knob->ring().liveShown);
    // a note sounds: the dot
    {
        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        block (on);
    }
    now += 40; adv.updateLive (now);
    CHECK (knob->ring().liveShown);
    // the audio stops (no blocks for more than 0.5 s): no dot, though the note is held
    now += 600; adv.updateLive (now);
    CHECK (! knob->ring().liveShown);
    // the audio again, no note but the wheel up: the value is off the knob's, so the dot shows
    {
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        off.addEvent (juce::MidiMessage::allSoundOff (1), 1);
        off.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 2);
        block (off);
    }
    for (int i = 0; i < 200 && e.processor.getActiveVoiceCount() > 0; ++i) block();
    CHECK (e.processor.getActiveVoiceCount() == 0);
    block(); now += 40; adv.updateLive (now);
    CHECK (knob->ring().liveShown && knob->ring().live > 0.1f);
    // the wheel back to 0: the dot stays 0.3 s, then goes
    {
        juce::MidiBuffer wheel;
        wheel.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0);
        block (wheel);
    }
    for (int i = 0; i < 40; ++i) block(); // (past any smoothing)
    now += 40; adv.updateLive (now);
    CHECK (knob->ring().liveShown);
    block(); now += 400; adv.updateLive (now);
    CHECK (! knob->ring().liveShown);
}

FM_TEST ("modui", "Source focus: a clicked chip shows and edits only its routes; ALL, the same chip again and Escape release it; it is not part of the state")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    e.edit ([] (Preset& p) {
        clearRoutes (p);
        auto& a = p.data.sound.matrix[0];
        a.source = ModSource::LFO1; a.target = (int16_t) pc::filterCutoff; a.depth = 0.3f; a.enabled = true; a.polarity = RoutePolarity::Bipolar;
        auto& b = p.data.sound.matrix[1];
        b.source = ModSource::Velocity; b.target = (int16_t) pc::filterCutoff; b.depth = -0.2f; b.enabled = true; b.polarity = RoutePolarity::Unipolar;
        auto& c = p.data.sound.matrix[2];
        c.source = ModSource::Velocity; c.target = (int16_t) pc::filterRes; c.depth = 0.4f; c.enabled = true; c.polarity = RoutePolarity::Unipolar;
    });
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    adv.refresh (e.preset());
    auto* cutoff = findKnob (adv, pc::filterCutoff);
    auto* res = findKnob (adv, pc::filterRes);
    if (cutoff == nullptr || res == nullptr) { CHECK (false); return; }
    juce::MemoryBlock stateBefore;
    e.processor.getStateInformation (stateBefore);
    const bool dirtyBefore = e.processor.isPresetDirty();
    auto& bar = adv.sourceBar();
    const auto chipOf = [&bar] (ModSource s) {
        for (int i = 0; i < bar.numChips(); ++i)
            if (bar.chipSource (i) == s) return i;
        return -1;
    };

    // no source selected: the single route has its handle, the knob with two shows the count
    CHECK (adv.focusedSource() == ModSource::None && bar.focusSource() == ModSource::None);
    CHECK (res->ring().handles.size() == 1 && ! res->routeBadgeShown() && ! res->ring().dimmed && ! res->ring().focused);
    CHECK (cutoff->ring().shown && cutoff->ring().handles.empty() && cutoff->routeBadgeShown());

    // LFO 1: Cutoff stands out (its route's range and handle), Resonance is dimmed and has no handle
    bar.clickChip (chipOf (ModSource::LFO1));
    CHECK (adv.focusedSource() == ModSource::LFO1 && bar.focusSource() == ModSource::LFO1);
    CHECK (cutoff->ring().focused && ! cutoff->ring().dimmed && cutoff->ring().handles.size() == 1 && cutoff->ring().handles[0].route == 0);
    CHECK (std::fabs (cutoff->ring().focusHigh - 0.3f) < 1e-6f && std::fabs (cutoff->ring().focusLow + 0.3f) < 1e-6f);
    CHECK (std::fabs (cutoff->ring().low + 0.5f) < 1e-6f); // the whole range is still known (drawn dim)
    CHECK (res->ring().dimmed && ! res->ring().focused && res->ring().handles.empty());
    CHECK (cutoff->routeBadgeShown()); // the count stays: the list shows every route whatever is selected

    // the handle changes only the selected source's route
    cutoff->beginHandleDrag (0);
    cutoff->handleDragged (-20.0f, false);
    cutoff->endHandleDrag();
    CHECK (std::fabs (e.preset().data.sound.matrix[0].depth - 0.4f) < 1e-4f);
    CHECK (std::fabs (e.preset().data.sound.matrix[1].depth + 0.2f) < 1e-6f);
    e.edit ([] (Preset& p) { p.data.sound.matrix[0].depth = 0.3f; });
    adv.refresh (e.preset());
    CHECK (adv.focusedSource() == ModSource::LFO1); // an edit of the sound keeps the focus

    // another source, the same again (released), ALL, Escape
    bar.clickChip (chipOf (ModSource::Velocity));
    CHECK (adv.focusedSource() == ModSource::Velocity && res->ring().focused && cutoff->ring().handles.size() == 1 && cutoff->ring().handles[0].route == 1);
    bar.clickChip (chipOf (ModSource::Velocity));
    CHECK (adv.focusedSource() == ModSource::None && ! res->ring().focused && cutoff->ring().handles.empty());
    bar.clickChip (chipOf (ModSource::LFO1));
    static_cast<juce::Component&> (bar.allChip()).mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                                               &bar.allChip(), &bar.allChip(), juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false));
    CHECK (adv.focusedSource() == ModSource::None);
    const juce::KeyPress escape (juce::KeyPress::escapeKey);
    CHECK (! e.ed->keyPressed (escape)); // nothing selected: Escape is the host's
    CHECK (! e.ed->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    bar.clickChip (chipOf (ModSource::LFO1));
    CHECK (! e.ed->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey))); // other keys stay the host's
    CHECK (e.ed->keyPressed (escape) && adv.focusedSource() == ModSource::None);

    // a right-click on a chip is the destinations list: it does not select
    int menus = 0;
    const auto menuBefore = bar.onChipMenu;
    bar.onChipMenu = [&menus] (ModSource, juce::Component&) { ++menus; };
    bar.clickChip (chipOf (ModSource::LFO2), true);
    CHECK (menus == 1 && adv.focusedSource() == ModSource::None);
    bar.onChipMenu = menuBefore;

    // screen state only: the saved state and the edited mark are as before; SIMPLE releases it
    bar.clickChip (chipOf (ModSource::LFO1));
    juce::MemoryBlock stateAfter;
    e.processor.getStateInformation (stateAfter);
    CHECK (stateBefore == stateAfter && e.processor.isPresetDirty() == dirtyBefore);
    juce::Image image (juce::Image::ARGB, e.ed->getWidth(), e.ed->getHeight(), true);
    {
        juce::Graphics g (image);
        e.ed->paintEntireComponent (g, true);
    }
    e.ed->getHeader().viewSwitch.button (0).triggerClick(); // SIMPLE
    pump();
    CHECK (adv.focusedSource() == ModSource::None);
}

FM_TEST ("modui", "Route list: the count badge opens every route of the knob; each row edits its own route, also with the same source and destination twice")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    e.edit ([] (Preset& p) {
        clearRoutes (p);
        auto set = [&p] (int j, ModSource s, int target, float depth, bool on) {
            auto& m = p.data.sound.matrix[(size_t) j];
            m.source = s; m.target = (int16_t) target; m.depth = depth; m.enabled = on;
        };
        set (1, ModSource::LFO1, pc::filterCutoff, 0.3f, true);
        set (2, ModSource::Velocity, pc::filterRes, 0.4f, true);
        set (4, ModSource::LFO1, pc::filterCutoff, 0.1f, false); // the same pair again, switched off
        set (7, ModSource::ModWheel, pc::filterCutoff, -0.5f, true);
    });
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    adv.refresh (e.preset());
    auto* cutoff = findKnob (adv, pc::filterCutoff);
    if (cutoff == nullptr) { CHECK (false); return; }
    CHECK (cutoff->routeBadgeShown() && cutoff->ring().routeCount == 3);

    // the badge belongs to the handle layer; a press and release there opens the list and changes nothing
    const auto badge = cutoff->routeBadgeCentre();
    auto* hit = adv.getComponentAt (adv.getLocalPoint (cutoff, badge).roundToInt());
    CHECK (hit != nullptr && hit != &cutoff->slider && hit->getParentComponent() == cutoff);
    if (hit == nullptr) return;
    const auto event = [&] (juce::ModifierKeys mods) {
        const auto now = juce::Time::getCurrentTime();
        const auto pos = hit->getLocalPoint (cutoff, badge);
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, mods, juce::MouseInputSource::defaultPressure,
                                 juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                 juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, hit, hit, now, pos, now, 1, false);
    };
    const auto matrixOf = [&e] { return e.preset().data.sound.matrix; };
    const auto sameRoute = [] (const ModSlot& a, const ModSlot& b) {
        return a.source == b.source && a.target == b.target && a.depth == b.depth && a.enabled == b.enabled && a.polarity == b.polarity && a.curve == b.curve;
    };
    const auto before = matrixOf();
    hit->mouseDown (event (juce::ModifierKeys::leftButtonModifier));
    hit->mouseUp (event (juce::ModifierKeys::leftButtonModifier));
    for (int j = 0; j < kNumModRoutes; ++j) CHECK (sameRoute (matrixOf()[(size_t) j], before[(size_t) j]));
    auto* popup = adv.routePopup().get();
    CHECK (popup != nullptr);
    if (popup == nullptr) return;

    // every route into the knob, whatever source is selected (also the one that is off)
    adv.selectSource (ModSource::ModWheel);
    popup = adv.routePopup().get();
    CHECK (popup != nullptr && popup->numRows() == 3);
    if (popup == nullptr || popup->numRows() != 3) return;
    CHECK (popup->routeOfRow (0) == 1 && popup->routeOfRow (1) == 4 && popup->routeOfRow (2) == 7);
    CHECK (adv.getLocalBounds().contains (popup->cardBounds())); // inside the page: nothing scrolls
    CHECK (popup->onButton (1)->getButtonText() == "Off" && popup->polarityButton (0)->getButtonText() == "Auto" && popup->polarityButton (2)->getButtonText() == "Auto");
    CHECK (popup->polarityButton (0)->getTooltip().contains ("both ways") && popup->polarityButton (2)->getTooltip().contains ("one way")); // what Auto does here
    CHECK (popup->goButton (0) == nullptr || ! popup->goButton (0)->isVisible()); // a knob's own list: nowhere to go

    // the second row (the second LFO 1 > Cutoff): only that route
    popup->amountSlider (1)->setValue (-35.0, juce::sendNotificationSync);
    CHECK (std::fabs (matrixOf()[4].depth + 0.35f) < 1e-6f);
    CHECK (std::fabs (matrixOf()[1].depth - 0.3f) < 1e-6f);  // the first route of the same pair
    CHECK (std::fabs (matrixOf()[2].depth - 0.4f) < 1e-6f);  // a route into another knob
    CHECK (std::fabs (matrixOf()[7].depth + 0.5f) < 1e-6f);

    // on / off and polarity
    popup = adv.routePopup().get();
    popup->onButton (1)->onClick();
    pump();
    popup = adv.routePopup().get();
    popup->polarityButton (2)->onClick();
    pump();
    CHECK (matrixOf()[4].enabled && matrixOf()[7].polarity == RoutePolarity::Unipolar && matrixOf()[1].polarity == RoutePolarity::Auto && matrixOf()[1].enabled);
    // Auto > Uni > Bi > Auto, on that route only
    popup = adv.routePopup().get();
    CHECK (popup->polarityButton (2)->getButtonText() == "Uni");
    popup->polarityButton (2)->onClick();
    pump();
    popup = adv.routePopup().get();
    CHECK (matrixOf()[7].polarity == RoutePolarity::Bipolar && popup->polarityButton (2)->getButtonText() == "Bi");
    popup->polarityButton (2)->onClick();
    pump();
    popup = adv.routePopup().get();
    CHECK (matrixOf()[7].polarity == RoutePolarity::Auto && popup->polarityButton (2)->getButtonText() == "Auto" && matrixOf()[1].polarity == RoutePolarity::Auto);
    popup->polarityButton (2)->onClick();
    pump();
    popup = adv.routePopup().get();

    // remove the first row: the other routes keep their numbers, and the next edit goes to the right one
    popup = adv.routePopup().get();
    popup->removeButton (0)->onClick();
    pump();
    popup = adv.routePopup().get();
    CHECK (ui::modui::routeIsEmpty (matrixOf()[1]) && matrixOf()[4].source == ModSource::LFO1 && matrixOf()[7].source == ModSource::ModWheel);
    CHECK (popup != nullptr && popup->numRows() == 2);
    if (popup == nullptr || popup->numRows() != 2) return;
    CHECK (popup->routeOfRow (0) == 4 && popup->routeOfRow (1) == 7);
    popup->amountSlider (1)->setValue (20.0, juce::sendNotificationSync);
    CHECK (std::fabs (matrixOf()[7].depth - 0.2f) < 1e-6f && std::fabs (matrixOf()[4].depth + 0.35f) < 1e-6f && std::fabs (matrixOf()[2].depth - 0.4f) < 1e-6f);

    // a change made elsewhere shows in the open list
    e.edit ([] (Preset& p) { p.data.sound.matrix[4].depth = 0.9f; });
    adv.refresh (e.preset());
    popup = adv.routePopup().get();
    CHECK (popup != nullptr && std::fabs (popup->amountSlider (0)->getValue() - 90.0) < 1e-4);

    // Matrix: closes, and shows the Matrix page
    popup->matrixButton (1)->onClick();
    pump();
    CHECK (! adv.routePopup().isOpen());
    CHECK (adv.tabs.getCurrentTabIndex() == ui::AdvancedPage::filterModTab && adv.modulationTab().page() == ui::ModulationTab::matrixPage);

    // Escape closes it; so does leaving the page
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    adv.refresh (e.preset());
    cutoff = findKnob (adv, pc::filterCutoff);
    if (cutoff == nullptr) { CHECK (false); return; }
    adv.showKnobRoutes (*cutoff);
    popup = adv.routePopup().get();
    CHECK (popup != nullptr);
    if (popup == nullptr) return;
    CHECK (! popup->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey))); // other keys stay the host's
    CHECK (popup->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && ! adv.routePopup().isOpen());
    adv.showKnobRoutes (*cutoff);
    CHECK (adv.routePopup().isOpen());
    juce::Image image (juce::Image::ARGB, e.ed->getWidth(), e.ed->getHeight(), true);
    {
        juce::Graphics g (image);
        e.ed->paintEntireComponent (g, true);
    }
    e.ed->getHeader().viewSwitch.button (0).triggerClick(); // SIMPLE
    pump();
    CHECK (! adv.routePopup().isOpen());
}

FM_TEST ("modui", "About: the logo opens it inside the editor; version and build kind come from the build; nothing is fetched until the button is pressed")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    const auto info = FmlumeAudioProcessorEditor::productInfo (juce::AudioProcessor::wrapperType_VST3);
    CHECK (info.id == "fmlume" && info.name == "FMLUME" && info.format == "VST3");
    CHECK (info.version == juce::String (FMLUME_TEST_VERSION)); // the CMake project version
    CHECK (info.kind != ui::kit::BuildKind::release);           // a development build never calls itself a release
    CHECK (info.commit.isNotEmpty() && ui::kit::isAllowedLink (info.productUrl) && ui::kit::isAllowedLink (info.guideUrl));
    CHECK (ui::kit::versionInfoText (info).contains ("FMLUME " + info.version));

    auto* logo = &e.ed->getHeader().kitHeader().logoButton();
    CHECK (logo != nullptr && logo->isVisible() && logo->getTooltip() == "About FMLUME");
    CHECK (! e.ed->aboutLauncher().isOpen());
    if (logo != nullptr && logo->onClick) logo->onClick();
    CHECK (e.ed->aboutLauncher().isOpen());
    e.ed->aboutLauncher().close();

    auto fetches = std::make_shared<std::atomic<int>> (0);
    const ui::kit::FetchFunction slow = [fetches] (const juce::String&, int, int, ui::kit::FetchCancel& cancel) {
        ++*fetches;
        for (int i = 0; i < 100 && ! cancel.cancelled(); ++i) juce::Thread::sleep (10);
        return ui::kit::FetchResponse {};
    };
    e.ed->showAbout (slow);
    auto* panel = e.ed->aboutLauncher().get();
    CHECK (panel != nullptr && fetches->load() == 0);
    if (panel == nullptr) return;
    CHECK (panel->updateResult().state == ui::kit::UpdateState::notChecked);
    juce::Image image (juce::Image::ARGB, e.ed->getWidth(), e.ed->getHeight(), true);
    {
        juce::Graphics g (image);
        e.ed->paintEntireComponent (g, true);
    }
    pump();
    CHECK (fetches->load() == 0); // opening and drawing fetch nothing

    // this product's entry in versions.json: a newer release, the release of this version, no entry
    const auto json = [] (const juce::String& version) {
        return juce::String (R"({"schemaVersion":1,"products":{"fmlume":{"name":"FMLUME","version":")") + version
             + R"(","releaseDate":"2027-01-01","minimumMacOS":"12.0","architectures":["arm64","x86_64"],)"
               R"("productUrl":"https://cheebow.info/AudioPlugins/fmlume/","downloadUrl":"https://cheebow.info/AudioPlugins/fmlume/",)"
               R"("releaseNotesUrl":"https://github.com/cheebow/FMLUME/releases/tag/v1"}}})";
    };
    const ui::kit::SystemInfo system { "14.0", "arm64" };
    CHECK (ui::kit::evaluateVersions (json ("9.0.0"), info, system).state == ui::kit::UpdateState::updateAvailable);
    CHECK (ui::kit::evaluateVersions (json (info.version), info, system).state == ui::kit::UpdateState::releaseOfThisVersion); // never "up to date" for a Dev / Trial build
    CHECK (ui::kit::evaluateVersions (R"({"schemaVersion":1,"products":{}})", info, system).state == ui::kit::UpdateState::productMissing);

    // closing while it checks (Escape, or the editor going) is safe and leaves the state alone
    juce::MemoryBlock stateBefore, stateAfter;
    e.processor.getStateInformation (stateBefore);
    panel->checkNow();
    CHECK (panel->updateResult().state == ui::kit::UpdateState::checking);
    CHECK (! panel->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (panel->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && ! e.ed->aboutLauncher().isOpen());
    CHECK (fetches->load() <= 1);
    {
        Editor other;
        if (other.ed != nullptr)
        {
            other.ed->showAbout (slow);
            other.ed->aboutLauncher().get()->checkNow();
        }
    }
    pump();
    e.processor.getStateInformation (stateAfter);
    CHECK (stateBefore == stateAfter);
}

// ---- The routes of a source: the count on its chip and the list it opens (D-090) ------------------------------------
namespace
{
void setRoute (Preset& p, int j, ModSource src, int target, float depth, bool on = true, RoutePolarity pol = RoutePolarity::Auto)
{
    auto& m = p.data.sound.matrix[(size_t) j];
    m = ModSlot {};
    m.source = src; m.target = (int16_t) target; m.depth = depth; m.enabled = on; m.polarity = pol;
}

int chipOf (ui::AdvancedPage& adv, ModSource s)
{
    for (int i = 0; i < adv.sourceBar().numChips(); ++i)
        if (adv.sourceBar().chipSource (i) == s) return i;
    return -1;
}

juce::MouseEvent chipEvent (juce::Component& chip, juce::Point<int> pos, juce::Point<int> downPos, bool moved)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos.toFloat(), juce::ModifierKeys::leftButtonModifier,
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &chip, &chip, now, downPos.toFloat(), now, 1, moved);
}

bool sameMatrix (const Preset& a, const Preset& b)
{
    for (int j = 0; j < kNumModRoutes; ++j)
    {
        const auto& x = a.data.sound.matrix[(size_t) j];
        const auto& y = b.data.sound.matrix[(size_t) j];
        if (x.source != y.source || x.target != y.target || x.depth != y.depth || x.enabled != y.enabled || x.polarity != y.polarity || x.curve != y.curve) return false;
    }
    return true;
}

// the sound of the routes used below: one source into many destinations, many sources into one, the same pair twice,
// a route that is off, a destination without a knob, destinations on other tabs, a voice route
void sourceListSound (Preset& p)
{
    clearRoutes (p);
    p.data.fx.proc[(size_t) FxType::Chorus].enabled = true;
    setRoute (p, 0, ModSource::LFO1, pc::filterCutoff, 0.3f);
    setRoute (p, 2, ModSource::LFO1, pc::op (2, kOpLevel), -0.2f, true, RoutePolarity::Unipolar);
    setRoute (p, 3, ModSource::LFO1, pc::fx (FxType::Chorus, 1), 0.4f, false);          // off, on another tab
    setRoute (p, 5, ModSource::LFO1, pc::filterCutoff, 0.1f, true, RoutePolarity::Bipolar); // the same pair again
    setRoute (p, 6, ModSource::LFO1, pc::macroDest (2), 0.25f);
    p.data.sound.engine.operators[5].enabled = false;
    setRoute (p, 8, ModSource::LFO1, pc::op (5, kOpLevel), 0.2f);                         // an operator that is off: no knob, Matrix only
    setRoute (p, 9, ModSource::Velocity, pc::filterCutoff, 0.5f);
    setRoute (p, 10, ModSource::ModWheel, pc::filterCutoff, -0.4f, false);
    setRoute (p, 12, ModSource::VoiceLFO, pc::op (1, kOpLevel), 0.3f);
}
} // namespace

FM_TEST ("modui", "Source chips: the count of a source's routes (also off ones, on any page), none at zero; the count and the name fit at every size")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    auto& bar = adv.sourceBar();
    e.edit ([] (Preset& p) { clearRoutes (p); });
    e.show (ui::AdvancedPage::operatorsTab);
    adv.refresh (e.preset());
    for (int i = 0; i < bar.numChips(); ++i) CHECK (bar.chipRouteCount (i) == 0 && bar.chipCountArea (i).isEmpty());

    e.edit (sourceListSound);
    adv.refresh (e.preset());
    const int lfo1 = chipOf (adv, ModSource::LFO1), vel = chipOf (adv, ModSource::Velocity), wheel = chipOf (adv, ModSource::ModWheel);
    const int vlfo = chipOf (adv, ModSource::VoiceLFO), lfo2 = chipOf (adv, ModSource::LFO2), macro3 = chipOf (adv, ModSource::Macro3);
    CHECK (lfo1 >= 0 && vel >= 0 && wheel >= 0 && vlfo >= 0 && lfo2 >= 0 && macro3 >= 0);
    if (lfo1 < 0 || vel < 0 || wheel < 0 || vlfo < 0 || lfo2 < 0 || macro3 < 0) return;
    CHECK (bar.chipRouteCount (lfo1) == 6);  // every one: off, on other tabs, without a knob, the same pair twice
    CHECK (bar.chipRouteCount (vel) == 1 && bar.chipRouteCount (wheel) == 1 && bar.chipRouteCount (vlfo) == 1);
    CHECK (bar.chipRouteCount (lfo2) == 0 && bar.chipRouteCount (macro3) == 0); // a destination is not a source
    // the same numbers on every page that shows the chips
    e.show (ui::AdvancedPage::fxTab);
    adv.refresh (e.preset());
    CHECK (bar.chipRouteCount (lfo1) == 6 && bar.chipRouteCount (vel) == 1);

    // many routes: the number still fits in the chip, at the smallest, the default and a large window
    e.edit ([] (Preset& p) {
        for (int j = 0; j < kNumModRoutes; ++j) setRoute (p, j, ModSource::Macro8, pc::filterCutoff, 0.01f * (float) (j + 1), j % 2 == 0);
    });
    const int macro8 = chipOf (adv, ModSource::Macro8);
    for (const auto size : { juce::Point<int> (960, 660), juce::Point<int> (1200, 800), juce::Point<int> (1920, 1240) })
    {
        e.ed->setSize (size.x, size.y);
        pump();
        adv.refresh (e.preset());
        CHECK (bar.chipRouteCount (macro8) == kNumModRoutes);
        auto& chip = bar.chip (macro8);
        const auto area = bar.chipCountArea (macro8);
        const auto badge = ui::kit::modChipBadge::bounds (chip.getLocalBounds(), kNumModRoutes);
        CHECK (! area.isEmpty() && chip.getLocalBounds().contains (area) && area.getWidth() <= chip.getWidth() / 2 + 1);
        CHECK (! badge.isEmpty() && chip.getLocalBounds().toFloat().contains (badge));
        CHECK (bar.getLocalBounds().contains (chip.getBounds()));
        juce::Image image (juce::Image::ARGB, e.ed->getWidth(), e.ed->getHeight(), true);
        juce::Graphics g (image);
        e.ed->paintEntireComponent (g, true);
    }
}

FM_TEST ("modui", "Source chips: the body selects, the count lists the routes, a press on the count that moves drags; right-click and Escape as before")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    auto& bar = adv.sourceBar();
    e.edit (sourceListSound);
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    adv.refresh (e.preset());
    const int lfo1 = chipOf (adv, ModSource::LFO1), lfo2 = chipOf (adv, ModSource::LFO2);
    auto& chip = bar.chip (lfo1);
    const auto before = e.preset();
    const auto onCount = bar.chipCountArea (lfo1).getCentre();
    const juce::Point<int> onBody (6, chip.getHeight() / 2);
    CHECK (! bar.chipCountArea (lfo1).contains (onBody));

    // the body: the focus, and again to release it; no list
    chip.mouseDown (chipEvent (chip, onBody, onBody, false));
    chip.mouseUp (chipEvent (chip, onBody, onBody, false));
    CHECK (adv.focusedSource() == ModSource::LFO1 && ! adv.routePopup().isOpen());
    chip.mouseDown (chipEvent (chip, onBody, onBody, false));
    chip.mouseUp (chipEvent (chip, onBody, onBody, false));
    CHECK (adv.focusedSource() == ModSource::None && ! adv.routePopup().isOpen());

    // the count: the list, and the focus stays as it was
    chip.mouseDown (chipEvent (chip, onCount, onCount, false));
    chip.mouseUp (chipEvent (chip, onCount, onCount, false));
    CHECK (adv.routePopup().isOpen() && adv.focusedSource() == ModSource::None);
    CHECK (sameMatrix (before, e.preset()));
    adv.routePopup().close();

    // pressed on the count and moved: not a click (the drag belongs to the chip); nothing opens, nothing is selected
    chip.mouseDown (chipEvent (chip, onCount, onCount, false));
    chip.mouseUp (chipEvent (chip, onCount + juce::Point<int> (0, -30), onCount, true));
    CHECK (! adv.routePopup().isOpen() && adv.focusedSource() == ModSource::None);
    // pressed on the count, released on the body without a drag: neither
    chip.mouseDown (chipEvent (chip, onCount, onCount, false));
    chip.mouseUp (chipEvent (chip, onBody, onCount, false));
    CHECK (! adv.routePopup().isOpen());

    // a chip without routes has no count: the same place is the body
    auto& empty = bar.chip (lfo2);
    const juce::Point<int> right (empty.getWidth() - 5, 6);
    empty.mouseDown (chipEvent (empty, right, right, false));
    empty.mouseUp (chipEvent (empty, right, right, false));
    CHECK (adv.focusedSource() == ModSource::LFO2 && ! adv.routePopup().isOpen());
    bar.clickChipCount (lfo2);
    CHECK (! adv.routePopup().isOpen());

    // the existing ways stay: a drop adds a route, right-click is the menu's (no focus change, no list)
    CHECK (adv.canDropSource (pc::filterRes, ModSource::LFO2));
    adv.dropSource (pc::filterRes, ModSource::LFO2);
    adv.refresh (e.preset());
    CHECK (bar.chipRouteCount (lfo2) == 1);

    // Escape: the list first, then the focus
    bar.clickChipCount (lfo1);
    CHECK (adv.routePopup().isOpen() && adv.focusedSource() == ModSource::LFO2);
    CHECK (e.ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (! adv.routePopup().isOpen() && adv.focusedSource() == ModSource::LFO2);
    CHECK (e.ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (adv.focusedSource() == ModSource::None);
    CHECK (! e.ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (! e.ed->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
}

FM_TEST ("modui", "Source route list: every destination of the source with its place; each row edits its own route; Polarity goes Auto, Uni, Bi and back")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    auto& bar = adv.sourceBar();
    e.edit (sourceListSound);
    e.show (ui::AdvancedPage::operatorsTab);
    adv.refresh (e.preset());
    const auto matrixOf = [&e] { return e.preset().data.sound.matrix; };
    const int lfo1 = chipOf (adv, ModSource::LFO1);

    // one route: a list of one row
    bar.clickChipCount (chipOf (adv, ModSource::VoiceLFO));
    auto* popup = adv.routePopup().get();
    CHECK (popup != nullptr && popup->numRows() == 1 && popup->routeOfRow (0) == 12);
    if (popup != nullptr) CHECK (popup->detailOfRow (0).contains ("Operators > OP 2") && popup->detailOfRow (0).contains ("each note")); // a voice route

    bar.clickChipCount (lfo1);
    popup = adv.routePopup().get();
    CHECK (popup != nullptr && popup->numRows() == 6);
    if (popup == nullptr || popup->numRows() != 6) return;
    const int routes[] = { 0, 2, 3, 5, 6, 8 };
    for (int r = 0; r < 6; ++r) CHECK (popup->routeOfRow (r) == routes[r]);
    CHECK (popup->detailOfRow (0) == "Filter & Mod > Sources" && popup->detailOfRow (1) == "Operators > OP 3" && popup->detailOfRow (2) == "FX > Chorus");
    CHECK (popup->detailOfRow (4) == "Filter & Mod > Macros" && popup->detailOfRow (5).contains ("Matrix only"));
    for (int r = 0; r < 5; ++r) CHECK (popup->goButton (r) != nullptr && popup->goButton (r)->isEnabled());
    CHECK (popup->goButton (5) == nullptr || ! popup->goButton (5)->isEnabled() || ! popup->goButton (5)->isVisible()); // no knob: only the Matrix
    CHECK (popup->matrixButton (5) != nullptr);
    CHECK (popup->onButton (2)->getButtonText() == "Off");
    CHECK (popup->polarityButton (0)->getButtonText() == "Auto" && popup->polarityButton (1)->getButtonText() == "Uni" && popup->polarityButton (3)->getButtonText() == "Bi");
    CHECK (popup->polarityButton (0)->getTooltip().contains ("Auto") && popup->polarityButton (0)->getTooltip().contains ("both ways"));
    CHECK (adv.getLocalBounds().contains (popup->cardBounds()));

    // Amount: the second Cutoff route only (the same source and destination as row 0)
    popup->amountSlider (3)->setValue (-45.0, juce::sendNotificationSync);
    CHECK (std::fabs (matrixOf()[5].depth + 0.45f) < 1e-6f && std::fabs (matrixOf()[0].depth - 0.3f) < 1e-6f);
    CHECK (std::fabs (matrixOf()[9].depth - 0.5f) < 1e-6f); // another source into the same knob
    CHECK (e.processor.withModel ([] (PatchController& c) { return c.isModelDirty(); }));

    // Polarity: Auto > Uni > Bi > Auto
    const RoutePolarity cycle[] = { RoutePolarity::Unipolar, RoutePolarity::Bipolar, RoutePolarity::Auto };
    const char* const texts[] = { "Uni", "Bi", "Auto" };
    for (int step = 0; step < 3; ++step)
    {
        popup = adv.routePopup().get();
        popup->polarityButton (0)->onClick();
        pump();
        popup = adv.routePopup().get();
        CHECK (popup != nullptr && matrixOf()[0].polarity == cycle[step] && popup->polarityButton (0)->getButtonText() == texts[step]);
        CHECK (matrixOf()[5].polarity == RoutePolarity::Bipolar && matrixOf()[2].polarity == RoutePolarity::Unipolar);
    }

    // On / Off
    popup = adv.routePopup().get();
    popup->onButton (2)->onClick();
    pump();
    CHECK (matrixOf()[3].enabled && matrixOf()[0].enabled && ! matrixOf()[10].enabled);
    popup = adv.routePopup().get();
    popup->onButton (0)->onClick();
    pump();
    CHECK (! matrixOf()[0].enabled && matrixOf()[5].enabled);
    CHECK (bar.chipRouteCount (lfo1) == 6); // off is still counted

    // remove one of the pair: the other stays, with its number; the count follows
    popup = adv.routePopup().get();
    popup->removeButton (0)->onClick();
    pump();
    popup = adv.routePopup().get();
    CHECK (ui::modui::routeIsEmpty (matrixOf()[0]) && matrixOf()[5].source == ModSource::LFO1 && matrixOf()[5].target == pc::filterCutoff);
    CHECK (popup != nullptr && popup->numRows() == 5 && popup->routeOfRow (0) == 2 && popup->routeOfRow (2) == 5);
    CHECK (bar.chipRouteCount (lfo1) == 5);
    CHECK (matrixOf()[9].source == ModSource::Velocity && matrixOf()[12].source == ModSource::VoiceLFO);

    // a route that now belongs to another source: the row is gone, and a late action on it does nothing
    const auto callbacks = adv.sourcePopupCallbacks (ModSource::LFO1);
    e.edit ([] (Preset& p) { p.data.sound.matrix[2].source = ModSource::LFO2; });
    adv.refresh (e.preset());
    const auto held = e.preset();
    callbacks.setAmount (2, 0.9f);
    callbacks.cyclePolarity (2);
    callbacks.setOn (2, false);
    callbacks.remove (2);
    callbacks.remove (0); // empty now
    callbacks.remove (99);
    CHECK (sameMatrix (held, e.preset()));
    popup = adv.routePopup().get();
    CHECK (popup != nullptr && popup->numRows() == 4);

    // the last routes go: the list closes itself, the chip loses its count
    for (int guard = 0; guard < 8 && adv.routePopup().isOpen(); ++guard)
    {
        adv.routePopup().get()->removeButton (0)->onClick();
        pump();
    }
    CHECK (! adv.routePopup().isOpen() && bar.chipRouteCount (lfo1) == 0);
    CHECK (matrixOf()[9].source == ModSource::Velocity && matrixOf()[2].source == ModSource::LFO2);
}

FM_TEST ("modui", "Source route list: the same routes as the knob's list and the Matrix (many sources into one knob); safe when the sound changes under it")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    auto& bar = adv.sourceBar();
    e.edit (sourceListSound);
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    adv.refresh (e.preset());
    const auto matrixOf = [&e] { return e.preset().data.sound.matrix; };

    // the knob's list: four routes from three sources; the source's list shows the two of them that are its own
    auto* cutoff = findKnob (adv, pc::filterCutoff);
    if (cutoff == nullptr) { CHECK (false); return; }
    adv.showKnobRoutes (*cutoff);
    auto* popup = adv.routePopup().get();
    CHECK (popup != nullptr && popup->numRows() == 4);
    if (popup == nullptr) return;
    popup->amountSlider (0)->setValue (60.0, juce::sendNotificationSync);
    bar.clickChipCount (chipOf (adv, ModSource::LFO1));
    popup = adv.routePopup().get();
    CHECK (popup != nullptr && popup->numRows() == 6 && std::fabs (popup->amountSlider (0)->getValue() - 60.0) < 1e-4);
    if (popup == nullptr) return;
    popup->amountSlider (0)->setValue (-10.0, juce::sendNotificationSync);
    CHECK (std::fabs (matrixOf()[0].depth + 0.1f) < 1e-6f);
    adv.showKnobRoutes (*cutoff);
    popup = adv.routePopup().get();
    CHECK (popup != nullptr && std::fabs (popup->amountSlider (0)->getValue() + 10.0) < 1e-4);

    // "Matrix": closes and shows that route in the Matrix
    bar.clickChipCount (chipOf (adv, ModSource::LFO1));
    popup = adv.routePopup().get();
    if (popup == nullptr) { CHECK (false); return; }
    popup->matrixButton (5)->onClick();
    pump();
    CHECK (! adv.routePopup().isOpen() && adv.tabs.getCurrentTabIndex() == ui::AdvancedPage::filterModTab && adv.modulationTab().page() == ui::ModulationTab::matrixPage);

    // the sound is replaced while the list is open (a preset, a project): the list shows the new routes or closes
    e.show (ui::AdvancedPage::operatorsTab);
    adv.refresh (e.preset());
    bar.clickChipCount (chipOf (adv, ModSource::LFO1));
    CHECK (adv.routePopup().isOpen());
    juce::MemoryBlock withRoutes;
    e.processor.getStateInformation (withRoutes);
    Preset other = e.preset();
    clearRoutes (other);
    setRoute (other, 4, ModSource::LFO1, pc::filterRes, 0.2f);
    e.processor.withModel ([&] (PatchController& c) { c.loadPreset (other); return 0; });
    adv.refresh (e.preset());
    pump();
    popup = adv.routePopup().get();
    CHECK (popup != nullptr && popup->numRows() == 1 && popup->routeOfRow (0) == 4);
    Preset none = e.preset();
    clearRoutes (none);
    e.processor.withModel ([&] (PatchController& c) { c.loadPreset (none); return 0; });
    adv.refresh (e.preset());
    pump();
    CHECK (! adv.routePopup().isOpen());
    CHECK (bar.chipRouteCount (chipOf (adv, ModSource::LFO1)) == 0);

    // the saved state has neither the focus nor the list: the same bytes with them and without
    e.processor.setStateInformation (withRoutes.getData(), (int) withRoutes.getSize());
    pump();
    adv.refresh (e.preset());
    juce::MemoryBlock plain, shown;
    e.processor.getStateInformation (plain);
    adv.selectSource (ModSource::LFO1);
    bar.clickChipCount (chipOf (adv, ModSource::LFO1));
    CHECK (adv.routePopup().isOpen());
    e.processor.getStateInformation (shown);
    CHECK (plain == shown);
    // restoring a state with the list open is safe, and the editor made afterwards starts with neither
    e.processor.setStateInformation (plain.getData(), (int) plain.getSize());
    pump();
    adv.refresh (e.preset());
    CHECK (bar.chipRouteCount (chipOf (adv, ModSource::LFO1)) == 6);
    Editor second;
    if (second.ed != nullptr)
    {
        second.processor.setStateInformation (shown.getData(), (int) shown.getSize());
        pump();
        CHECK (second.adv().focusedSource() == ModSource::None && ! second.adv().routePopup().isOpen());
    }
    // leaving the page closes it
    e.ed->getHeader().viewSwitch.button (0).triggerClick(); // SIMPLE
    pump();
    CHECK (! adv.routePopup().isOpen());
}

FM_TEST ("modui", "Source route list: Go to opens the destination's page and marks its knob for a moment; no value changes and the focus stays")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    auto& bar = adv.sourceBar();
    e.edit (sourceListSound);
    e.show (ui::AdvancedPage::filterModTab, ui::ModulationTab::sourcesPage);
    adv.refresh (e.preset());
    const int lfo1 = chipOf (adv, ModSource::LFO1);
    adv.selectSource (ModSource::LFO1);
    juce::MemoryBlock before;
    e.processor.getStateInformation (before);
    const bool dirtyBefore = e.processor.withModel ([] (PatchController& c) { return c.isModelDirty(); });
    const auto unchanged = [&] {
        juce::MemoryBlock now;
        e.processor.getStateInformation (now);
        return now == before && dirtyBefore == e.processor.withModel ([] (PatchController& c) { return c.isModelDirty(); });
    };
    const auto go = [&] (int row) {
        bar.clickChipCount (lfo1);
        auto* popup = adv.routePopup().get();
        if (popup == nullptr || popup->goButton (row) == nullptr) { CHECK (false); return; }
        popup->goButton (row)->onClick();
        pump();
    };

    // another tab, another operator than the one shown: Operators, OP 3, its Level knob
    go (1);
    CHECK (! adv.routePopup().isOpen() && adv.tabs.getCurrentTabIndex() == ui::AdvancedPage::operatorsTab);
    auto* target = adv.jumpHighlight().target();
    auto* knob = dynamic_cast<ui::ModelKnob*> (target);
    CHECK (adv.jumpHighlight().isActive() && knob != nullptr && knob->getCode() == pc::op (2, kOpLevel) && knob->isVisible() && ! knob->getBounds().isEmpty());
    CHECK (adv.focusedSource() == ModSource::LFO1); // the focus stays
    CHECK (unchanged());
    // the mark is inside the editor and goes away by itself
    if (auto* overlay = adv.jumpHighlight().overlayForTests())
    {
        CHECK (overlay->isVisible() && ! overlay->getBounds().isEmpty());
        CHECK (e.ed->getLocalBounds().contains (e.ed->getLocalArea (overlay, overlay->getLocalBounds())));
    }
    else CHECK (false);
    adv.jumpHighlight().advanceForTests (ui::kit::ModJumpHighlight::durationMs / 2);
    CHECK (adv.jumpHighlight().isActive());
    adv.jumpHighlight().advanceForTests (ui::kit::ModJumpHighlight::durationMs);
    CHECK (! adv.jumpHighlight().isActive() && adv.jumpHighlight().overlayForTests() == nullptr);

    // the FX tab, an effect that is not the one shown
    go (2);
    knob = dynamic_cast<ui::ModelKnob*> (adv.jumpHighlight().target());
    CHECK (adv.tabs.getCurrentTabIndex() == ui::AdvancedPage::fxTab && knob != nullptr && knob->getCode() == pc::fx (FxType::Chorus, 1) && knob->isVisible() && ! knob->getBounds().isEmpty());
    CHECK (unchanged() && adv.focusedSource() == ModSource::LFO1);

    // a knob on a page of Filter & Mod
    go (0);
    knob = dynamic_cast<ui::ModelKnob*> (adv.jumpHighlight().target());
    CHECK (adv.tabs.getCurrentTabIndex() == ui::AdvancedPage::filterModTab && adv.modulationTab().page() == ui::ModulationTab::sourcesPage);
    CHECK (knob != nullptr && knob->getCode() == pc::filterCutoff && unchanged());

    // a macro: its page, with that macro chosen
    go (4);
    CHECK (adv.tabs.getCurrentTabIndex() == ui::AdvancedPage::filterModTab && adv.modulationTab().page() == ui::ModulationTab::macrosPage);
    CHECK (adv.jumpHighlight().isActive() && adv.jumpHighlight().target() == &adv.modulationTab().macroSelector());
    CHECK (dynamic_cast<juce::ComboBox&> (adv.modulationTab().macroSelector()).getSelectedItemIndex() == 2 && unchanged());

    // a new jump replaces the mark; leaving the Advanced view removes it
    go (1);
    CHECK (adv.jumpHighlight().isActive());
    e.ed->getHeader().viewSwitch.button (0).triggerClick(); // SIMPLE
    pump();
    CHECK (! adv.jumpHighlight().isActive());
    e.ed->getHeader().viewSwitch.button (1).triggerClick();
    pump();

    // no knob for the destination: the Matrix instead, with nothing marked
    CHECK (! adv.goToDestination (8));
    CHECK (adv.tabs.getCurrentTabIndex() == ui::AdvancedPage::filterModTab && adv.modulationTab().page() == ui::ModulationTab::matrixPage && ! adv.jumpHighlight().isActive());
    CHECK (! adv.goToDestination (1) && ! adv.goToDestination (-1) && ! adv.goToDestination (99)); // an empty route, no route
    CHECK (unchanged());

    // an operator that is switched off has no knob to show: "Matrix only" in the list; a connection that is not there too
    const auto place = adv.placeOf (e.preset(), pc::op (5, kOpLevel));
    CHECK (! place.hasKnob && place.text.contains ("Matrix only"));
    CHECK (place.text.contains ("OP 6"));
    CHECK (adv.placeOf (e.preset(), pc::op (2, kOpLevel)).hasKnob && adv.placeOf (e.preset(), pc::filterCutoff).hasKnob && ! adv.placeOf (e.preset(), -1).hasKnob);
}

FM_TEST ("modui", "Source route list: inside the editor at the smallest, the default and a large window, from the first and the last chip")
{
    Editor e;
    if (e.ed == nullptr) { CHECK (false); return; }
    auto& adv = e.adv();
    auto& bar = adv.sourceBar();
    e.edit ([] (Preset& p) {
        clearRoutes (p);
        for (int j = 0; j < 8; ++j) setRoute (p, j, ModSource::LFO1, j % 2 == 0 ? pc::filterCutoff : pc::op (j % kNumOps, kOpLevel), 0.1f * (float) (j + 1));
        for (int j = 8; j < kNumModRoutes; ++j) setRoute (p, j, ModSource::Macro8, pc::fx (FxType::Chorus, 1), 0.05f * (float) (j - 7), j % 2 == 0);
    });
    for (const auto size : { juce::Point<int> (960, 660), juce::Point<int> (1200, 800), juce::Point<int> (1920, 1240) })
    {
        e.ed->setSize (size.x, size.y);
        for (const int tab : { (int) ui::AdvancedPage::operatorsTab, (int) ui::AdvancedPage::fxTab })
        {
            e.show (tab);
            adv.refresh (e.preset());
            for (const auto source : { ModSource::LFO1, ModSource::Macro8 })
            {
                bar.clickChipCount (chipOf (adv, source));
                auto* popup = adv.routePopup().get();
                CHECK (popup != nullptr && popup->numRows() == 8);
                if (popup == nullptr) continue;
                CHECK (adv.getLocalBounds().contains (popup->cardBounds()));
                CHECK (e.ed->getLocalBounds().contains (e.ed->getLocalArea (popup, popup->cardBounds())));
                CHECK (! hasViewport (*popup));
                juce::Image image (juce::Image::ARGB, e.ed->getWidth(), e.ed->getHeight(), true);
                juce::Graphics g (image);
                e.ed->paintEntireComponent (g, true);
                adv.routePopup().close();
            }
        }
    }
}
