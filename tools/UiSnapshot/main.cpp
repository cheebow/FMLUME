// Development tool: renders the plug-in editor off-screen to PNG files (no host needed).
#include "Plugin/PluginEditor.h"
#include <cstdio>
#include <functional>
#include <typeinfo>

// A picture is never written over an existing file (LEGACY-012): the tool is run with a new, empty
// output folder each time. A name that is taken is skipped and reported.
static int skippedExisting = 0;
static bool writePng (const juce::Image& image, const juce::File& file)
{
    if (file.exists())
    {
        ++skippedExisting;
        std::printf ("NOT WRITTEN (exists already): %s\n", file.getFullPathName().toRawUTF8());
        return false;
    }
    juce::FileOutputStream out (file);
    if (! out.openedOk()) { std::printf ("NOT WRITTEN (cannot create): %s\n", file.getFullPathName().toRawUTF8()); return false; }
    juce::PNGImageFormat png;
    return png.writeImageToStream (image, out);
}

static void save (juce::Component& c, const juce::File& file)
{
    writePng (c.createComponentSnapshot (c.getLocalBounds(), true, 2.0f), file);
}

static void clickButton (juce::Component& root, const juce::String& text)
{
    for (auto* child : root.getChildren())
    {
        if (auto* b = dynamic_cast<juce::Button*> (child))
            if (b->getButtonText() == text && b->isShowing()) { b->triggerClick(); return; }
        clickButton (*child, text);
    }
}

template <typename T>
static T* findOf (juce::Component& root)
{
    for (auto* child : root.getChildren())
    {
        if (auto* t = dynamic_cast<T*> (child)) return t;
        if (auto* t = findOf<T> (*child)) return t;
    }
    return nullptr;
}

struct SnapshotApp final : public juce::JUCEApplication
{
    const juce::String getApplicationName() override { return "fmlume-uisnap"; }
    const juce::String getApplicationVersion() override { return "1"; }
    void initialise (const juce::String& args) override
    {
        // "--icon <in.svg> <out.png> [size]": rasterise a branding SVG with a transparent background.
        const auto tokens = juce::StringArray::fromTokens (args, true);
        if (tokens.size() >= 3 && tokens[0] == "--icon")
        {
            const int size = tokens.size() > 3 ? tokens[3].getIntValue() : 1024;
            if (auto svg = juce::Drawable::createFromSVGFile (juce::File::getCurrentWorkingDirectory().getChildFile (tokens[1].unquoted())))
            {
                juce::Image image (juce::Image::ARGB, size, size, true);
                juce::Graphics g (image);
                // Scale by the SVG's own canvas size (argument 5, default 1024) so margins are kept.
                const float canvas = tokens.size() > 4 ? tokens[4].getFloatValue() : 1024.0f;
                svg->draw (g, 1.0f, juce::AffineTransform::scale ((float) size / canvas));
                const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (tokens[2].unquoted());
                writePng (image, out);
            }
            quit();
            return;
        }
        // "--check-keys": every component of every page must hand the keyboard to the sink unless it
        // is a text field, and every text field must give it back after typing (D-049).
        if (tokens.size() >= 1 && tokens[0] == "--check-keys")
        {
            auto processor = std::make_unique<FmlumeAudioProcessor>();
            processor->prepareToPlay (48000.0, 512);
            std::unique_ptr<juce::AudioProcessorEditor> ed (processor->createEditor());
            auto* editor = dynamic_cast<FmlumeAudioProcessorEditor*> (ed.get());
            ed->setVisible (true);
            ed->addToDesktop (0);
            auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (150); };
            int checked = 0, textFields = 0, problems = 0;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c) {
                ++checked;
                const bool text = dynamic_cast<juce::TextEditor*> (&c) != nullptr;
                auto* target = editor->focusTargetFor (&c);
                if (text)
                {
                    ++textFields;
                    if (target != nullptr) { std::printf ("PROBLEM: a text field would lose the keyboard\n"); ++problems; }
                    // marked by the Kit's releaseKeysAfterTextEntry (cheebow/audio/ui/Focus.h, stage 6E-2)
                    if (! c.getProperties().contains ("cheebowReleasesFocus")) { std::printf ("PROBLEM: text field '%s' never gives the keyboard back\n", c.getName().toRawUTF8()); ++problems; }
                    return;
                }
                if (target != editor) { std::printf ("PROBLEM: %s '%s' can keep the keyboard\n", typeid (c).name(), c.getName().toRawUTF8()); ++problems; }
                for (auto* child : c.getChildren()) walk (*child);
            };
            const auto walkAll = [&] { for (auto* child : ed->getChildren()) walk (*child); };
            pump(); walkAll();                                   // Simple
            if (auto* header = findOf<ui::Header> (*ed)) if (header->onBrowse) header->onBrowse();
            pump(); walkAll();                                   // browser
            clickButton (*ed, "Close");
            clickButton (*ed, "ADVANCED");
            for (int i = 0; i < 5; ++i)
            {
                if (auto* t = findOf<juce::TabbedComponent> (*ed)) t->setCurrentTabIndex (i);
                pump(); walkAll();                               // every Advanced tab
            }
            std::printf ("key handling: %d components checked (%d text fields), %d problem(s)\n", checked, textFields, problems);
            ed.reset();
            processor.reset();
            setApplicationReturnValue (problems == 0 ? 0 : 1);
            quit();
            return;
        }
        // "--check-fit": does "Fit macros 1-4 to routing" ask before it replaces the assignments?
        if (tokens.size() >= 1 && tokens[0] == "--check-fit")
        {
            auto processor = std::make_unique<FmlumeAudioProcessor>();
            processor->prepareToPlay (48000.0, 512);
            std::unique_ptr<juce::AudioProcessorEditor> ed (processor->createEditor());
            ed->setVisible (true);
            ed->addToDesktop (0);
            auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (300); };
            clickButton (*ed, "ADVANCED");
            pump();
            const auto alerts = [] {
                int n = 0;
                for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
                    if (dynamic_cast<juce::AlertWindow*> (juce::TopLevelWindow::getTopLevelWindow (i)) != nullptr) ++n;
                return n;
            };
            for (int step = 0; step < 2; ++step)
            {
                if (step == 1) processor->withModel ([] (fmlume::PatchController& pc) { return pc.addEdge (1, 2); }); // a new connection by hand (OP 2 > OP 3, both on)
                pump();
                bool enabled = false;
                std::function<void (juce::Component&)> state = [&] (juce::Component& c) {
                    if (auto* b = dynamic_cast<juce::Button*> (&c)) if (b->getButtonText() == "Fit macros 1-4 to routing") enabled = b->isEnabled();
                    for (auto* ch : c.getChildren()) state (*ch);
                };
                state (*ed);
                std::printf ("  button %s\n", enabled ? "enabled" : "disabled");
                clickButton (*ed, "Fit macros 1-4 to routing");
                pump();
                juce::String status;
                std::function<void (juce::Component&)> find = [&] (juce::Component& c) {
                    if (auto* l = dynamic_cast<juce::Label*> (&c)) if (l->getText().contains ("acros 1-4")) status = l->getText();
                    for (auto* ch : c.getChildren()) find (*ch);
                };
                find (*ed);
                std::printf ("%s: alert windows %d, modal %d, status \"%s\"\n", step == 0 ? "as loaded" : "after adding a connection", alerts(),
                             juce::ModalComponentManager::getInstance()->getNumModalComponents(), status.toRawUTF8());
                for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
                    if (auto* a = dynamic_cast<juce::AlertWindow*> (juce::TopLevelWindow::getTopLevelWindow (i))) a->exitModalState (0);
                pump();
            }
            ed.reset();
            processor.reset();
            quit();
            return;
        }
        // "--check-edited <dir>": the "*" beside the preset name follows the host parameters a preset
        // stores (macros, ...), through the real processor and editor. Writes the header before / after.
        // A project keeps the mark (D-060): an edited sound saved and restored is still edited, from the bit the
        // state stores ("edited"), not from comparing host values; an unedited one stays unedited (Kit stage 6F-4).
        if (tokens.size() >= 1 && tokens[0] == "--check-edited")
        {
            // pictures of the header only when a folder is named (nothing goes to the current directory by default)
            const bool pictures = tokens.size() > 1;
            const juce::File out (pictures ? juce::File::getCurrentWorkingDirectory().getChildFile (tokens[1].unquoted()) : juce::File());
            if (pictures) out.createDirectory();
            auto processor = std::make_unique<FmlumeAudioProcessor>();
            processor->prepareToPlay (48000.0, 512);
            std::unique_ptr<juce::AudioProcessorEditor> ed (processor->createEditor());
            ed->setVisible (true);
            ed->addToDesktop (0);
            auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (200); };
            int problems = 0;
            const auto expect = [&] (bool wanted, const char* what) {
                const bool got = processor->isPresetDirty();
                std::printf ("%s %s: edited=%d (expected %d)\n", got == wanted ? "ok     " : "PROBLEM", what, (int) got, (int) wanted);
                if (got != wanted) ++problems;
            };
            const auto setNorm = [&] (const char* id, float v) { processor->apvts.getParameter (id)->setValueNotifyingHost (v); };
            auto* header = findOf<ui::Header> (*ed);
            pump();
            expect (false, "after loading the first preset");
            if (header != nullptr && pictures) save (*header, out.getChildFile ("header_clean.png"));
            const float macro = processor->apvts.getParameter ("macro.1")->getValue();
            setNorm ("macro.1", macro > 0.5f ? macro - 0.3f : macro + 0.3f);
            pump();
            expect (true, "macro 1 moved");
            if (header != nullptr && pictures) save (*header, out.getChildFile ("header_edited.png"));
            setNorm ("macro.1", macro);
            pump();
            expect (false, "macro 1 back on the stored value");
            const float gain = processor->apvts.getParameter ("master.gainDb")->getValue();
            setNorm ("master.gainDb", gain * 0.5f);
            expect (false, "master gain moved (session setting, not in the preset)");
            setNorm ("fx.quick.space", 0.93f);
            expect (true, "quick FX Space moved");
            // the state as a host saves it, and the JSON in it (the same as a .fmlume file, plus "host" and "edited")
            const auto saved = [&] { juce::MemoryBlock b; processor->getStateInformation (b); return b; };
            const auto jsonIn = [] (const juce::MemoryBlock& b) { return juce::ValueTree::readFromData (b.getData(), b.getSize()).getProperty ("json").toString(); };
            const auto withJson = [] (const juce::String& json) {
                juce::ValueTree tree ("FMLUME_STATE");
                tree.setProperty ("version", 1, nullptr);
                tree.setProperty ("json", json, nullptr);
                juce::MemoryBlock b;
                { juce::MemoryOutputStream stream (b, false); tree.writeToStream (stream); }
                return b;
            };
            const auto restore = [&] (const juce::MemoryBlock& b) { processor->setStateInformation (b.getData(), (int) b.getSize()); pump(); };
            const auto check = [&] (bool ok, const char* what) {
                std::printf ("%s %s\n", ok ? "ok     " : "PROBLEM", what);
                if (! ok) ++problems;
            };
            const auto edited = saved();
            const auto editedJson = jsonIn (edited);
            check (editedJson.contains ("\"edited\":true") && ! editedJson.contains ("\"edited\":false"), "the saved project state says edited");
            restore (edited);
            expect (true, "project state saved and restored (an edited sound stays edited)");
            // the mark comes from the stored bit: the same host values, saved as not edited, restore unedited
            restore (withJson (editedJson.replace ("\"edited\":true", "\"edited\":false")));
            expect (false, "the same state with edited:false restored (the host values alone do not mark it)");
            processor->stepPreset (1);
            pump();
            expect (false, "next preset loaded");
            if (header != nullptr && pictures) save (*header, out.getChildFile ("header_next.png"));
            // control: an unedited sound saved and restored stays unedited
            const auto clean = saved();
            const auto cleanJson = jsonIn (clean);
            check (cleanJson.contains ("\"edited\":false") && ! cleanJson.contains ("\"edited\":true"), "the saved project state says not edited");
            restore (clean);
            expect (false, "unedited project state saved and restored");
            ed.reset();
            processor.reset();
            setApplicationReturnValue (problems == 0 ? 0 : 1);
            quit();
            return;
        }
        // "--guide <dir>": the pictures of docs/USER_GUIDE.md, with a preset that uses most operators.
        // "--modulation <dir>": the Mod Matrix pages (D-081) with a few routes, a held note (so the rings show the value
        // sounding now), at the default and the smallest size.
        if (tokens.size() >= 2 && tokens[0] == "--modulation")
        {
            const juce::File dir = juce::File::getCurrentWorkingDirectory().getChildFile (tokens[1].unquoted());
            dir.createDirectory();
            auto processor = std::make_unique<FmlumeAudioProcessor>();
            processor->prepareToPlay (48000.0, 512);
            std::unique_ptr<juce::AudioProcessorEditor> ed (processor->createEditor());
            auto* editor = dynamic_cast<FmlumeAudioProcessorEditor*> (ed.get());
            ed->setVisible (true);
            ed->addToDesktop (0);
            auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (200); };
            using namespace fmlume;
            processor->withModel ([] (PatchController& pc) {
                return pc.edit ([] (Preset& p) {
                    auto& m = p.data.sound.matrix;
                    auto set = [&m] (int j, ModSource s, int t, float d, RoutePolarity pol = RoutePolarity::Auto, bool on = true) {
                        m[(size_t) j] = ModSlot {}; m[(size_t) j].source = s; m[(size_t) j].target = (int16_t) t; m[(size_t) j].depth = d;
                        m[(size_t) j].polarity = pol; m[(size_t) j].enabled = on;
                    };
                    p.data.fx.proc[(size_t) FxType::Chorus].enabled = true;
                    set (1, ModSource::LFO2, pc::op (0, kOpLevel), -0.3f, RoutePolarity::Unipolar);
                    set (2, ModSource::ModEnv2, pc::op (0, kOpFeedback), 0.4f);
                    set (3, ModSource::LFO2, pc::macroDest (0), 0.35f);
                    set (4, ModSource::Velocity, pc::fx (FxType::Chorus, 1), 0.5f, RoutePolarity::Bipolar);
                    set (5, ModSource::LFO1, pc::filterCutoff, 0.2f);
                    set (8, ModSource::Macro2, pc::macroDest (2), 0.5f);              // a loop: refused, with the reason shown
                    set (9, ModSource::ModWheel, pc::op (5, kOpLevel), 0.4f);         // an operator that is off
                    set (10, ModSource::Keytrack, pc::lfo1Rate, 0.2f, RoutePolarity::Auto, false); // switched off
                    p.data.sound.engine.modEnv2 = { 0.6f, 1.2f, 0.4f, 0.8f };
                    // voice sources (D-082): per note into operators / pitch, the newest note into the filter
                    set (0, ModSource::VoiceVelocity, pc::op (1, kOpLevel), -0.4f);
                    set (6, ModSource::VoiceModEnv, pc::op (0, kOpRatio), 0.03f);
                    set (11, ModSource::VoiceLFO, pc::pitch, 0.02f, RoutePolarity::Bipolar);
                    set (12, ModSource::VoiceKeytrack, pc::filterRes, 0.3f);
                    set (13, ModSource::LFO2, pc::lfo1Rate, 0.2f);
                    set (14, ModSource::LFO1, pc::lfo2Rate, 0.2f);                    // closes a loop through route 14: refused
                    p.data.sound.engine.voiceLfo = { LfoShape::Triangle, false, 5.5f, 9, 0.0f, true };
                    p.data.sound.engine.voiceModEnv = { 0.002f, 0.35f, 0.1f, 0.4f };
                });
            });
            // a held note, so the audio thread writes the values the rings show
            juce::AudioBuffer<float> buffer (2, 512);
            for (int b = 0; b < 40; ++b)
            {
                juce::MidiBuffer midi;
                if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                if (b == 10) midi.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 70), 0);
                buffer.clear();
                processor->processBlock (buffer, midi);
            }
            clickButton (*ed, "ADVANCED");
            pump();
            auto& adv = editor->getAdvanced();
            for (const int w : { 1200, 960 })
            {
                ed->setSize (w, w == 1200 ? 800 : 660);
                const juce::String suffix = w == 1200 ? "" : "_min";
                adv.tabs.setCurrentTabIndex (ui::AdvancedPage::operatorsTab);
                pump(); adv.tickLive(); pump();
                save (*ed, dir.getChildFile ("mod_operators" + suffix + ".png"));
                adv.tabs.setCurrentTabIndex (ui::AdvancedPage::filterModTab);
                static const char* const names[] = { "sources", "voice", "matrix", "macros" };
                for (int page = 0; page < ui::ModulationTab::kNumPages; ++page)
                {
                    adv.modulationTab().showPage (page);
                    pump(); adv.tickLive(); pump();
                    save (*ed, dir.getChildFile (juce::String ("mod_") + names[page] + suffix + ".png"));
                }
                adv.modulationTab().showPage (0);
                adv.tabs.setCurrentTabIndex (ui::AdvancedPage::fxTab);
                pump(); adv.tickLive(); pump();
                save (*ed, dir.getChildFile ("mod_fx" + suffix + ".png"));
                adv.tabs.setCurrentTabIndex (ui::AdvancedPage::rhythmTab);
                pump();
                save (*ed, dir.getChildFile ("mod_rhythm" + suffix + ".png"));
                adv.tabs.setCurrentTabIndex (ui::AdvancedPage::performanceTab); // Preset Level as a host knob (D-083)
                pump();
                save (*ed, dir.getChildFile ("mod_performance" + suffix + ".png"));
            }
            // The source focus, the routes of one knob and About (at the smallest and the default size)
            processor->withModel ([] (PatchController& pc) {
                return pc.edit ([] (Preset& p) {
                    auto& m = p.data.sound.matrix;
                    m[7] = ModSlot {}; m[7].source = ModSource::ModEnv; m[7].target = (int16_t) pc::filterCutoff; m[7].depth = 0.3f; m[7].enabled = true;
                    m[15] = ModSlot {}; m[15].source = ModSource::Velocity; m[15].target = (int16_t) pc::filterCutoff; m[15].depth = -0.15f; m[15].enabled = false;
                });
            });
            for (const int w : { 960, 1200 })
            {
                ed->setSize (w, w == 1200 ? 800 : 660);
                const juce::String suffix = w == 1200 ? "" : "_min";
                adv.tabs.setCurrentTabIndex (ui::AdvancedPage::filterModTab);
                adv.modulationTab().showPage (ui::ModulationTab::sourcesPage);
                pump(); adv.tickLive(); pump();
                adv.selectSource (ModSource::LFO1);
                pump(); adv.tickLive(); pump();
                save (*ed, dir.getChildFile ("mod_focus" + suffix + ".png"));
                adv.releaseFocus();
                pump();
                std::function<ui::ModelKnob* (juce::Component&)> find = [&find] (juce::Component& c) -> ui::ModelKnob* {
                    if (auto* k = dynamic_cast<ui::ModelKnob*> (&c); k != nullptr && k->getCode() == pc::filterCutoff) return k;
                    for (auto* child : c.getChildren())
                        if (child->isVisible())
                            if (auto* k = find (*child)) return k;
                    return nullptr;
                };
                if (auto* cutoff = find (adv)) adv.showKnobRoutes (*cutoff);
                pump();
                save (*ed, dir.getChildFile ("mod_routes" + suffix + ".png"));
                adv.routePopup().close();
                // nothing is fetched: the check runs only when its button is pressed
                editor->showAbout ([] (const juce::String&, int, int, ui::kit::FetchCancel&) { return ui::kit::FetchResponse {}; });
                pump();
                save (*ed, dir.getChildFile ("about" + suffix + ".png"));
                editor->aboutLauncher().close();
                pump();
            }
            // The routes of a source (D-090): the counts on the chips, the list a count opens (with a destination
            // that has no knob), and the mark on the knob right after "Go to" from another tab.
            processor->withModel ([] (PatchController& pc) {
                return pc.edit ([] (Preset& p) {
                    auto& m = p.data.sound.matrix[10]; // LFO 2 into an operator that is off: no knob to go to
                    m = ModSlot {}; m.source = ModSource::LFO2; m.target = (int16_t) pc::op (5, kOpLevel); m.depth = 0.25f; m.enabled = true;
                });
            });
            for (const int w : { 960, 1200 })
            {
                ed->setSize (w, w == 1200 ? 800 : 660);
                const juce::String suffix = w == 1200 ? "" : "_min";
                auto& bar = adv.sourceBar();
                int lfo2 = 0;
                for (int i = 0; i < bar.numChips(); ++i)
                    if (bar.chipSource (i) == ModSource::LFO2) lfo2 = i;
                adv.tabs.setCurrentTabIndex (ui::AdvancedPage::operatorsTab);
                pump(); adv.tickLive(); pump();
                save (*ed, dir.getChildFile ("src_chips" + suffix + ".png"));
                save (editor->getHeader(), dir.getChildFile ("header" + suffix + ".png"));
                save (bar, dir.getChildFile ("src_chips_bar" + suffix + ".png"));
                adv.tabs.setCurrentTabIndex (ui::AdvancedPage::filterModTab);
                adv.modulationTab().showPage (ui::ModulationTab::sourcesPage);
                pump(); adv.tickLive(); pump();
                bar.clickChipCount (lfo2);
                pump();
                save (*ed, dir.getChildFile ("src_list" + suffix + ".png"));
                if (auto* list = adv.routePopup().get())
                    if (auto* go = list->goButton (0)) go->onClick(); // LFO 2 > Op 1 Level, on the Operators tab
                pump(); adv.tickLive();
                save (*ed, dir.getChildFile ("src_jump" + suffix + ".png"));
                adv.jumpHighlight().stop();
                pump();
            }
            ed.reset();
            processor.reset();
            quit();
            return;
        }
        if (tokens.size() >= 2 && tokens[0] == "--guide")
        {
            const juce::File dir (tokens[1]);
            dir.createDirectory();
            auto processor = std::make_unique<FmlumeAudioProcessor>();
            processor->prepareToPlay (48000.0, 512);
            const auto& list = processor->presetManager().entries();
            for (int i = 0; i < (int) list.size(); ++i)
                if (list[(size_t) i].name == "Classic Tines") processor->loadPresetIndex (i);
            std::unique_ptr<juce::AudioProcessorEditor> editor (processor->createEditor());
            auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (200); };
            auto tab = [&] (int i) { if (auto* t = findOf<juce::TabbedComponent> (*editor)) t->setCurrentTabIndex (i); pump(); };
            editor->setVisible (true);
            editor->addToDesktop (0);
            pump();
            save (*editor, dir.getChildFile ("simple.png"));
            clickButton (*editor, "Generate");
            for (int i = 0; i < 60; ++i)
            {
                pump();
                if (! processor->withModel ([] (fmlume::PatchController& pc) { return pc.exploreBusy(); })) break;
            }
            processor->withModel ([] (fmlume::PatchController& pc) { return pc.preview (1); });
            pump();
            save (*editor, dir.getChildFile ("variations.png"));
            clickButton (*editor, "Done");
            if (auto* header = findOf<ui::Header> (*editor); header != nullptr && header->onBrowse) header->onBrowse();
            pump();
            save (*editor, dir.getChildFile ("browser.png"));
            clickButton (*editor, "Close");
            clickButton (*editor, "ADVANCED");
            tab (0);
            save (*editor, dir.getChildFile ("operators.png"));
            clickButton (*editor, "Templates...");
            pump();
            save (*editor, dir.getChildFile ("templates.png"));
            if (auto* box = findOf<juce::CallOutBox> (*editor)) box->dismiss();
            for (int i = 0; i < 5; ++i) pump();
            clickButton (*editor, "Expand");
            pump();
            save (*editor, dir.getChildFile ("operators_expanded.png"));
            clickButton (*editor, "Collapse");
            tab (1);
            save (*editor, dir.getChildFile ("filter_mod.png"));
            tab (2);
            save (*editor, dir.getChildFile ("fx.png"));
            tab (3);
            if (auto* box = findOf<ui::GatePatternBox> (*editor))
                for (int k = 0; k < box->getNumItems(); ++k)
                    if (box->getItemText (k) == "Split Gallop") box->setSelectedItemIndex (k, juce::sendNotificationSync);
            pump();
            save (*editor, dir.getChildFile ("rhythm.png"));
            tab (4);
            save (*editor, dir.getChildFile ("performance.png"));
            {
                // Mod Matrix (D-081), last: the edit marks the preset as edited. A few routes of the kind the guide
                // describes, on top of the preset's own.
                using namespace fmlume;
                processor->withModel ([] (PatchController& pc) {
                    return pc.edit ([] (Preset& p) {
                        auto add = [&p] (ModSource s, int t, float d, RoutePolarity pol) {
                            for (auto& m : p.data.sound.matrix)
                                if (m.source == ModSource::None && m.target < 0)
                                {
                                    m = ModSlot {}; m.source = s; m.target = (int16_t) t; m.depth = d; m.polarity = pol; m.enabled = true;
                                    return;
                                }
                        };
                        add (ModSource::ModEnv2, pc::op (0, kOpLevel), 0.3f, RoutePolarity::Auto);
                        add (ModSource::LFO2, pc::op (0, kOpFeedback), 0.2f, RoutePolarity::Unipolar);
                        add (ModSource::Velocity, pc::macroDest (0), -0.4f, RoutePolarity::Auto);
                        add (ModSource::VoiceVelocity, pc::op (1, kOpLevel), -0.3f, RoutePolarity::Auto); // D-082
                    });
                });
                if (auto* ed = dynamic_cast<FmlumeAudioProcessorEditor*> (editor.get()))
                {
                    tab (1);
                    ed->getAdvanced().modulationTab().showPage (ui::ModulationTab::matrixPage);
                    pump();
                    save (*editor, dir.getChildFile ("mod_matrix.png"));
                    ed->getAdvanced().modulationTab().showPage (ui::ModulationTab::voicePage);
                    pump();
                    save (*editor, dir.getChildFile ("mod_voice.png"));
                    ed->getAdvanced().modulationTab().showPage (ui::ModulationTab::sourcesPage);
                    tab (0);
                    pump();
                    save (*editor, dir.getChildFile ("mod_rings.png"));
                }
            }
            editor.reset();
            processor.reset();
            quit();
            return;
        }
        // Pictures of every page. The output folder must be named (nothing is written to the current
        // directory by default, and "--help" or a mistyped option writes nothing).
        if (tokens.isEmpty() || tokens[0].startsWith ("-"))
        {
            std::printf ("usage: fmlume-uisnap <output folder>            pictures of every page\n"
                         "       fmlume-uisnap --guide <output folder>    pictures for docs/USER_GUIDE.md\n"
                         "       fmlume-uisnap --icon <in.svg> <out.png> [size] [canvas]\n"
                         "       fmlume-uisnap --check-keys | --check-fit | --check-edited [folder]\n"
                         "Existing files are never replaced: use a new, empty folder.\n");
            setApplicationReturnValue (2);
            quit();
            return;
        }
        const juce::File dir (args.unquoted());
        dir.createDirectory();
        auto processor = std::make_unique<FmlumeAudioProcessor>();
        processor->prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor->createEditor());
        auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (200); };
        editor->setVisible (true);
        editor->addToDesktop (0);
        pump();
        save (*editor, dir.getChildFile ("simple.png"));
        clickButton (*editor, "Generate");
        // variations are made in the background: one frame while they arrive, then the finished set
        juce::MessageManager::getInstance()->runDispatchLoopUntil (110);
        save (*editor, dir.getChildFile ("simple_variations_making.png"));
        for (int i = 0; i < 40; ++i)
        {
            pump();
            if (! processor->withModel ([] (fmlume::PatchController& pc) { return pc.exploreBusy(); })) break;
        }
        pump();
        save (*editor, dir.getChildFile ("simple_variations.png"));
        clickButton (*editor, "Done");
        auto* header = findOf<ui::Header> (*editor);
        if (header != nullptr && header->onBrowse) header->onBrowse();
        pump();
        save (*editor, dir.getChildFile ("browser.png"));
        clickButton (*editor, "Close");
        clickButton (*editor, "ADVANCED");
        pump();
        static const char* const tabs[] = { "Operators", "FilterMod", "FX", "Rhythm", "Performance" };
        for (int i = 0; i < 5; ++i)
        {
            if (auto* t = findOf<juce::TabbedComponent> (*editor)) t->setCurrentTabIndex (i);
            pump();
            save (*editor, dir.getChildFile (juce::String ("advanced_") + tabs[i] + ".png"));
            if (i == 0)
            {
                clickButton (*editor, "Expand");
                pump();
                save (*editor, dir.getChildFile ("advanced_Operators_expanded.png"));
                clickButton (*editor, "Collapse");
            }
            if (juce::String (tabs[i]) == "Rhythm")
            {
                // a stereo factory pattern with the gate switched on
                if (auto* box = findOf<ui::GatePatternBox> (*editor))
                    for (int k = 0; k < box->getNumItems(); ++k)
                        if (box->getItemText (k) == "Split Gallop") box->setSelectedItemIndex (k, juce::sendNotificationSync);
                clickButton (*editor, "Power");
                pump();
                save (*editor, dir.getChildFile ("advanced_Rhythm_stereo.png"));
                clickButton (*editor, "Power");
                clickButton (*editor, "Clear");
                clickButton (*editor, "Stereo");
            }
        }
        // other presets: is the current algorithm recognisable?
        if (auto* t = findOf<juce::TabbedComponent> (*editor)) t->setCurrentTabIndex (0);
        for (int i = 0; i < 3; ++i)
        {
            for (int k = 0; k < 13; ++k) clickButton (*editor, ">");
            pump();
            save (*editor, dir.getChildFile ("algorithm_preset_" + juce::String (i) + ".png"));
        }
        // A wide routing with feedback on a top-row operator: the loop must stay inside the diagram.
        for (int t : { 14, 15, 17 })
        {
            processor->withModel ([t] (fmlume::PatchController& pc) {
                pc.applyAlgorithmTemplate (t);
                for (int k = 0; k < fmlume::kNumOps; ++k)
                    if (pc.data().sound.engine.operators[(size_t) k].enabled && pc.data().sound.engine.operators[(size_t) k].carrierGain <= 0.0f)
                        pc.setParam (fmlume::pc::op (k, fmlume::kOpFeedback), 0.8f);
                return true;
            });
            if (auto* tc = findOf<juce::TabbedComponent> (*editor)) tc->setCurrentTabIndex (0);
            pump();
            save (*editor, dir.getChildFile ("feedback_" + juce::String (t + 1) + ".png"));
        }
        clickButton (*editor, "SIMPLE");
        editor->setSize (960, 660); // the smallest size the editor allows (setResizeLimits)
        pump();
        save (*editor, dir.getChildFile ("simple_min_size.png"));
        clickButton (*editor, "ADVANCED");
        for (int i = 0; i < 1; ++i)
        {
            if (auto* t = findOf<juce::TabbedComponent> (*editor)) t->setCurrentTabIndex (i);
            pump();
            save (*editor, dir.getChildFile (juce::String ("advanced_min_") + tabs[i] + ".png"));
            clickButton (*editor, "Expand");
            pump();
            save (*editor, dir.getChildFile ("advanced_min_Operators_expanded.png"));
            clickButton (*editor, "Collapse");
        }
        editor.reset();
        processor.reset();
        if (skippedExisting > 0) setApplicationReturnValue (1);
        quit();
    }
    void shutdown() override {}
};

START_JUCE_APPLICATION (SnapshotApp)
