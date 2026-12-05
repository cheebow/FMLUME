// Stage 6E-2: FMLUME's UI on the CheebowAudioKit common UI (docs/DECISIONS.md D-071). What the move must keep (the
// colours, the header's places, OUT's text and typed values, the keys staying with the host) and what is new (the
// dialogs belong to their window and close with it, each editor is on its own).
// The dialogs open real windows on the desktop; AppKit then keeps threads of its own running, which the heap watch
// of the realtime tests would see. So they run in a child process (FMLUMEPluginTests --ui-dialogs-child).
#include "TestFramework.h"
#include "Plugin/PluginEditor.h"
#include <juce_events/juce_events.h>
#include <CoreFoundation/CoreFoundation.h>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
// the plug-in is built without modal loops (JUCE_MODAL_LOOPS_PERMITTED=0): run the main run loop directly
void pump (int ms = 60) { CFRunLoopRunInMode (kCFRunLoopDefaultMode, ms / 1000.0, false); }

template <typename Condition>
bool pumpUntil (Condition done, int ms = 3000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (! done() && juce::Time::getMillisecondCounter() < end) pump (20);
    return done();
}

int modals() { return juce::ModalComponentManager::getInstance()->getNumModalComponents(); }

template <typename T>
T* findOf (juce::Component& root)
{
    if (auto* t = dynamic_cast<T*> (&root)) return t;
    for (auto* child : root.getChildren())
        if (auto* t = findOf<T> (*child)) return t;
    return nullptr;
}

juce::Button* findButton (juce::Component& root, const juce::String& text)
{
    if (auto* b = dynamic_cast<juce::Button*> (&root); b != nullptr && b->getButtonText() == text) return b;
    for (auto* child : root.getChildren())
        if (auto* b = findButton (*child, text)) return b;
    return nullptr;
}

std::string slurp (const std::filesystem::path& p)
{
    std::ifstream in (p, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

struct Editor
{
    FmlumeAudioProcessor processor;
    std::unique_ptr<juce::AudioProcessorEditor> owned;
    FmlumeAudioProcessorEditor* editor = nullptr;
    Editor()
    {
        processor.prepareToPlay (48000.0, 512);
        owned.reset (processor.createEditor());
        editor = dynamic_cast<FmlumeAudioProcessorEditor*> (owned.get());
    }
};
} // namespace

FM_TEST ("uikit", "Theme: the series chassis is the Kit's; cyan -> violet, orange -> pink knobs, the meter colours and the DEV tag are FMLUME's as before")
{
    namespace col = ui::col;
    const auto& t = ui::fmlumeTheme();
    const ui::kit::Theme series; // the Kit's defaults: the series chassis
    CHECK (t.productName == "FMLUME");
    for (const auto* theme : { &t, &series })
    {
        CHECK (theme->background == col::bg);
        CHECK (theme->panel == col::panel);
        CHECK (theme->panelRaised == col::panelHi);
        CHECK (theme->outline == col::outline);
        CHECK (theme->text == col::text);
        CHECK (theme->textSecondary == col::textDim);
        CHECK (theme->onAccent == col::onAccent);
        CHECK (theme->meterLow == col::good && theme->meterMid == col::warm && theme->meterHigh == col::bad);
        CHECK (theme->devTag == col::accentB);
        CHECK (theme->switchOff == juce::Colour (0xff5a5e78));
        CHECK (theme->controlRadius == 5.0f && theme->panelRadius == 8.0f && theme->tabRadius == 6.0f);
        CHECK (theme->disabledAlpha == 0.35f);
    }
    CHECK (t.accent == col::accent && t.accentGradientStart == col::accent && t.accentPartner == col::violet);
    CHECK (t.gradientEndFor (col::accentB) == col::hot);
    CHECK (t.gradientEndFor (col::good) == col::good.brighter (0.3f));
}

FM_TEST ("uikit", "Header: SIMPLE / ADVANCED, the browser, the logo's place, OUT in FMLUME's way (dB text, typed values, 0 dB on double-click)")
{
    Editor e;
    CHECK (e.editor != nullptr);
    if (e.editor == nullptr) return;
    auto& ed = *e.editor;
    auto& header = ed.getHeader();
    auto& bar = header.kitHeader();
    ed.setSize (1200, 800);
    CHECK (bar.logoBounds().getWidth() == (FmlumeAudioProcessor::kDevBuild ? 190 : 152));
    ed.setSize (1000, 700);
    CHECK (bar.logoBounds().getWidth() == 38); // the logo mark only
    CHECK (header.viewSwitch.button (0).getWidth() == 76 && header.viewSwitch.button (1).getWidth() == 92);
    ed.setSize (1200, 800);
    CHECK (header.viewSwitch.button (0).getWidth() == 90 && header.viewSwitch.button (1).getWidth() == 108);

    auto* simple = findOf<ui::SimplePage> (ed);
    auto* advanced = findOf<ui::AdvancedPage> (ed);
    auto* browser = findOf<ui::PresetBrowser> (ed);
    CHECK (simple != nullptr && advanced != nullptr && browser != nullptr);
    if (simple == nullptr || advanced == nullptr || browser == nullptr) return;
    CHECK (header.viewSwitch.getSelectedIndex() == 0 && simple->isVisible() && ! advanced->isVisible());
    header.viewSwitch.button (1).triggerClick();
    pump();
    CHECK (header.viewSwitch.getSelectedIndex() == 1 && advanced->isVisible() && ! simple->isVisible());
    bar.presetNameButton().triggerClick(); // the preset name opens the browser
    pump();
    CHECK (browser->isVisible() && ! advanced->isVisible());
    header.viewSwitch.button (1).triggerClick(); // the page already chosen: closes the browser (as before)
    pump();
    CHECK (! browser->isVisible() && advanced->isVisible());
    header.viewSwitch.button (0).triggerClick();
    pump();
    CHECK (simple->isVisible() && ! advanced->isVisible());

    auto* out = bar.outputSlider();
    auto* gain = e.processor.apvts.getParameter ("master.gainDb");
    CHECK (out != nullptr && gain != nullptr);
    if (out == nullptr || gain == nullptr) return;
    CHECK (out->getTextFromValue (0.0) == "0.0 dB");
    CHECK (out->getTextFromValue (-0.04) == "0.0 dB"); // never "-0.0"
    CHECK (out->getTextFromValue (-6.26) == "-6.3 dB");
    CHECK ((bool) out->getProperties()["bipolar"]);
    const double now = out->getValue();
    for (const char* junk : { "", "abc", "-6 dBx", "6 dB dB", "nan", "1e999" }) CHECK (out->getValueFromText (junk) == now);
    CHECK_NEAR (out->getValueFromText ("-6 dB"), -6.0, 1e-9);
    CHECK_NEAR (out->getValueFromText (" -6 db "), -6.0, 1e-9);
    CHECK_NEAR (out->getValueFromText ("-6"), -6.0, 1e-9);
    gain->setValueNotifyingHost (gain->convertTo0to1 (-12.0f));
    CHECK (out->onDoubleClick != nullptr);
    if (out->onDoubleClick) out->onDoubleClick();
    CHECK_NEAR (gain->convertFrom0to1 (gain->getValue()), 0.0, 1e-3);
    gain->setValueNotifyingHost (gain->convertTo0to1 (-12.0f));
    if (out->onReset) out->onReset();
    CHECK_NEAR (gain->getValue(), gain->getDefaultValue(), 1e-6);
}

FM_TEST ("uikit", "Two editors: each has its own look and feel, page, status line and dialogs")
{
    Editor a, b;
    CHECK (a.editor != nullptr && b.editor != nullptr);
    if (a.editor == nullptr || b.editor == nullptr) return;
    CHECK (&a.editor->getLookAndFeel() != &b.editor->getLookAndFeel());
    CHECK (&a.editor->getDialogs() != &b.editor->getDialogs());
    a.editor->getHeader().viewSwitch.button (1).triggerClick();
    pump();
    CHECK (a.editor->getHeader().viewSwitch.getSelectedIndex() == 1);
    CHECK (b.editor->getHeader().viewSwitch.getSelectedIndex() == 0);
    auto* rescan = findButton (*a.editor, "Rescan");
    CHECK (rescan != nullptr);
    if (rescan != nullptr) rescan->triggerClick();
    pump();
    CHECK (a.editor->getStatusLine().getText() == "User presets rescanned.");
    CHECK (a.editor->getStatusLine().getTone() == ui::kit::StatusLine::Tone::info);
    CHECK (b.editor->getStatusLine().getText() == "Ready. Hover over any control for help.");
    a.editor->getStatusLine().expireIfDue (juce::Time::getMillisecondCounter() + 6000);
    CHECK (a.editor->getStatusLine().getText().isEmpty()); // back to empty after a while, as before
}

FM_TEST ("uikit", "Keys stay with the host: everything but text fields hands the keyboard to the editor, on every page")
{
    Editor e;
    if (e.editor == nullptr) return;
    auto& ed = *e.editor;
    CHECK (ui::isFocusSink (ed));
    int texts = 0, others = 0, problems = 0;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c) {
        if (dynamic_cast<juce::TextEditor*> (&c) != nullptr)
        {
            ++texts;
            if (ed.focusTargetFor (&c) != nullptr) ++problems;
            return;
        }
        ++others;
        if (ed.focusTargetFor (&c) != &ed) ++problems;
        for (auto* child : c.getChildren()) walk (*child);
    };
    for (auto* child : ed.getChildren()) walk (*child);
    ed.getHeader().viewSwitch.button (1).triggerClick();
    pump();
    if (auto* tabs = findOf<juce::TabbedComponent> (ed))
        for (int i = 0; i < tabs->getNumTabs(); ++i)
        {
            tabs->setCurrentTabIndex (i);
            pump (20);
            for (auto* child : ed.getChildren()) walk (*child);
        }
    CHECK (texts > 0 && others > 500);
    CHECK (problems == 0);
    CHECK (ed.focusTargetFor (nullptr) == nullptr && ed.focusTargetFor (&ed) == nullptr);
}

FM_TEST ("uikit", "Dialogs (in a child process): Save Preset and Overwrite preset? in the editor's theme; closing the editor answers nothing")
{
    juce::ChildProcess child;
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    CHECK (child.start (juce::StringArray { exe.getFullPathName(), "--ui-dialogs-child" }));
    const bool ended = child.waitForProcessToFinish (120000);
    const auto output = child.readAllProcessOutput();
    if (! ended) child.kill();
    std::printf ("%s\n", output.trim().replace ("\n", "\n    ").toRawUTF8());
    CHECK (ended);
    CHECK (child.getExitCode() == 0);
}

// ---------------------------------------------------------------------------------- run only in the child
FM_TEST ("uidialogs", "Save Preset: in the editor's theme; a new name is saved; the same name asks first; closing the editor then saves nothing")
{
    Editor e;
    if (e.editor == nullptr) return;
    auto& ed = *e.editor;
    ed.setVisible (true);
    ed.addToDesktop (0);
    const std::filesystem::path folder (e.processor.presetManager().getUserDirectory());
    ed.openSaveDialog();
    CHECK (ed.getDialogs().openCount() == 1);
    auto windows = ed.getDialogs().openWindows();
    CHECK (windows.size() == 1);
    if (windows.size() != 1) return;
    CHECK (windows[0]->getName() == "Save Preset");
    CHECK (&windows[0]->getLookAndFeel() == &ed.getLookAndFeel());
    CHECK (windows[0]->getTextEditor ("text") != nullptr);
    windows[0]->getTextEditor ("text")->setText ("Child Saved");
    windows[0]->exitModalState (1);
    CHECK (pumpUntil ([&] { return ed.getDialogs().openCount() == 0; }));
    const auto file = folder / "Child Saved.fmlume";
    CHECK (std::filesystem::is_regular_file (file));
    CHECK (ed.getStatusLine().getText() == "Saved \"Child Saved\".");
    const std::string saved = slurp (file);

    // the same name again: "Overwrite preset?", in the same theme
    ed.openSaveDialog();
    windows = ed.getDialogs().openWindows();
    if (windows.size() != 1) { CHECK (windows.size() == 1); return; }
    windows[0]->getTextEditor ("text")->setText ("  Child Saved  "); // trimmed, as before
    windows[0]->exitModalState (1);
    CHECK (pumpUntil ([&] { const auto w = ed.getDialogs().openWindows(); return w.size() == 1 && w[0]->getName() == "Overwrite preset?"; }));
    windows = ed.getDialogs().openWindows();
    if (windows.size() == 1) CHECK (&windows[0]->getLookAndFeel() == &ed.getLookAndFeel());
    // the sound changes, then the window closes before the answer
    e.processor.apvts.getParameter ("macro.1")->setValueNotifyingHost (0.77f);
    e.owned.reset();
    CHECK (pumpUntil ([] { return modals() == 0; }));
    CHECK (modals() == 0);
    CHECK (slurp (file) == saved); // not overwritten
}

FM_TEST ("uidialogs", "Delete preset? belongs to the browser: in the editor's theme, closed unanswered with the editor; the preset stays")
{
    Editor e;
    if (e.editor == nullptr) return;
    auto& ed = *e.editor;
    ed.setVisible (true);
    ed.addToDesktop (0);
    CHECK (e.processor.savePreset ("Keep Me").isEmpty());
    const std::filesystem::path file = std::filesystem::path (e.processor.presetManager().getUserDirectory()) / "Keep Me.fmlume";
    CHECK (std::filesystem::is_regular_file (file));
    ed.getHeader().onBrowse();
    pump();
    auto* browser = findOf<ui::PresetBrowser> (ed);
    auto* list = browser != nullptr ? findOf<juce::ListBox> (*browser) : nullptr;
    auto* del = browser != nullptr ? findButton (*browser, "Delete") : nullptr;
    CHECK (list != nullptr && del != nullptr);
    if (list == nullptr || del == nullptr) return;
    bool found = false;
    for (int row = 0; row < list->getListBoxModel()->getNumRows() && ! found; ++row)
    {
        list->selectRow (row);
        found = del->isEnabled(); // only user presets can be deleted: the one saved above
    }
    CHECK (found);
    del->triggerClick();
    CHECK (pumpUntil ([] { return modals() == 1; }));
    auto* box = dynamic_cast<juce::AlertWindow*> (juce::ModalComponentManager::getInstance()->getModalComponent (0));
    CHECK (box != nullptr && box->getName() == "Delete preset?");
    if (box != nullptr) CHECK (&box->getLookAndFeel() == &ed.getLookAndFeel());
    e.owned.reset();
    CHECK (pumpUntil ([] { return modals() == 0; }));
    CHECK (std::filesystem::is_regular_file (file));
}
