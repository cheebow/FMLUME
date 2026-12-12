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
    const auto& r = knob->ring();
    CHECK (r.shown && r.handles.size() == 2);
    if (r.handles.size() != 2) return;
    CHECK (r.handles[0].route == 3 && std::fabs (r.handles[0].depth - 0.2f) < 1e-6f);
    CHECK (r.handles[1].route == 5 && std::fabs (r.handles[1].depth + 0.3f) < 1e-6f);

    // the handle is found where it is drawn, and the mouse there reaches the handle layer, not the slider
    const auto at = knob->handlePoint (3);
    CHECK (knob->handleAt (at) == 3 && knob->handleAt (knob->handlePoint (5)) == 5);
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
