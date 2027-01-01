#include "Plugin/PluginEditor.h"
#include <CheebowBuildInfo.h> // version, build kind and commit, written by CMake (cheebow_product_build_info)
#include <optional>

using namespace fmlume;

ui::kit::ProductInfo FmlumeAudioProcessorEditor::productInfo (juce::AudioProcessor::WrapperType wrapper)
{
    ui::kit::ProductInfo info;
    info.id = "fmlume";
    info.name = "FMLUME";
    info.version = CHEEBOW_BUILD_VERSION;
    info.kind = ui::kit::buildKindFromString (CHEEBOW_BUILD_KIND);
    info.commit = CHEEBOW_BUILD_COMMIT;
    info.format = ui::kit::formatName (wrapper);
    info.license = "GNU AGPL v3.0";
    info.copyright = juce::String (juce::CharPointer_UTF8 ("\xc2\xa9")) + " 2026 CHEEBOW";
    info.productUrl = "https://cheebow.info/AudioPlugins/fmlume/";
    info.guideUrl = "https://cheebow.info/AudioPlugins/fmlume/guide.html";
    // as in THIRD_PARTY_NOTICES.md (Audio Unit is a format of macOS only)
    info.thirdParty = { { "JUCE 9", "AGPL-3.0" },
                        { "CheebowAudioKit-Shared", "AGPL-3.0+" },
                        { "VST3 SDK (Steinberg)", "in JUCE" } };
   #if JUCE_MAC
    info.thirdParty.push_back ({ "Audio Unit SDK (Apple)", "in JUCE" });
   #endif
    return info;
}

// ================================================================================== editor
FmlumeAudioProcessorEditor::FmlumeAudioProcessorEditor (FmlumeAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), ctx (p), header (ctx), simple (ctx), advanced (ctx), browser (ctx)
{
    setLookAndFeel (&lookAndFeel);
    ctx.status = [this] (const juce::String& t, bool e) { setStatus (t, e); };
    ctx.refreshAll = [this] { refreshAll(); };

    addAndMakeVisible (header);
    addAndMakeVisible (simple);
    addChildComponent (advanced);
    addChildComponent (browser);
    // a press on either (also the one already shown) shows that page and closes the browser
    header.viewSwitch.onPress = [this] (int index) { showPage (index == 1); };
    header.onSave = [this] { savePresetDialog(); };
    header.onBrowse = [this] { showBrowser (! showingBrowser); };
    header.kitHeader().setOnLogoClicked ([this] { showAbout(); }); // the logo and the name: About
    browser.onClose = [this] { showBrowser (false); };
    browser.onSaveAs = [this] { savePresetDialog(); };
    browser.onImport = [this] { fileDialog (false); };
    browser.onExport = [this] { fileDialog (true); };

    keyboardState.addListener (this);
    processor.getKeyboardDisplay().start (keyboardState); // MIDI notes light the keys (shown from the timer)
    keyboard.setAvailableRange (lowestKey, highestKey);
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffd9dde6));
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, ui::col::accent.withAlpha (0.75f));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, ui::col::accent.withAlpha (0.25f));
    keyboard.setWantsKeyboardFocus (false);
    addAndMakeVisible (keyboard);
    bendWheel.setTooltip ("Pitch bend. Drag up or down; it springs back when released.");
    modWheel.setTooltip ("Mod wheel (MIDI CC 1). Stays where you leave it; double-click to reset.");
    bendWheel.onChange = [this] (float v) { processor.setUiPitchBend (v); };
    modWheel.onChange = [this] (float v) { processor.setUiModWheel (v); };
    addAndMakeVisible (bendWheel);
    addAndMakeVisible (modWheel);

    // status line as before: 12.5 px, the label's insets, shrinks to 70 % before cutting; messages in the text colour
    // (errors red with "! "), back to empty after a while
    status.fontSize = 12.5f;
    status.textInsets = juce::BorderSize<int> (1, 5, 1, 5);
    status.minimumHorizontalScale = 0.7f;
    status.show ("Ready. Hover over any control for help.", ui::kit::StatusLine::Tone::normal, 0);
    addAndMakeVisible (status);

    setResizable (true, true);
    setResizeLimits (960, 660, 1920, 1240);
    setSize (1200, 800);
    refreshAll();
    ui::releaseKeysAfterTextEntry (*this); // the guard (focusGuard) made the editor the sink
    startTimerHz (30);
}

FmlumeAudioProcessorEditor::~FmlumeAudioProcessorEditor()
{
    stopTimer();
    dialogs.closeAll(); // unanswered: nothing is saved after the editor has gone
    // Keys or the bend wheel may still be held on screen when the window closes.
    processor.getKeyboardDisplay().stop (keyboardState);
    keyboardState.allNotesOff (0);
    processor.setUiPitchBend (0.0f);
    keyboardState.removeListener (this);
    // An unfinished variation audition must not outlive the editor.
    processor.withModel ([] (PatchController& pc) { pc.cancelPreview(); return 0; });
    setLookAndFeel (nullptr);
}

void FmlumeAudioProcessorEditor::paint (juce::Graphics& g) { g.fillAll (ui::col::bg); }

void FmlumeAudioProcessorEditor::resized()
{
    auto r = getLocalBounds();
    header.setBounds (r.removeFromTop (54));
    auto strip = r.removeFromBottom (keyboardHeight);
    status.setBounds (r.removeFromBottom (18).reduced (14, 0));
    auto wheels = strip.removeFromLeft (wheelAreaWidth).reduced (5, 2);
    bendWheel.setBounds (wheels.removeFromLeft (wheelWidth));
    wheels.removeFromLeft (6);
    modWheel.setBounds (wheels.removeFromLeft (wheelWidth));
    keyboard.setKeyWidth ((float) strip.getWidth() / (float) whiteKeys); // 88 keys fill the strip
    keyboard.setBounds (strip);
    simple.setBounds (r);
    advanced.setBounds (r);
    browser.setBounds (r);
}

void FmlumeAudioProcessorEditor::showAbout (ui::kit::FetchFunction fetch)
{
    about.show (*this, productInfo (processor.wrapperType),
                [] (juce::Graphics& g, juce::Rectangle<float> area, const ui::kit::Theme&) { ui::drawLogoMark (g, area); }, std::move (fetch));
}

bool FmlumeAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    // Escape: an open list of routes first, then the source focus (every other key is the host's)
    if (key != juce::KeyPress::escapeKey || ! showingAdvanced || showingBrowser) return false;
    return advanced.closeRoutePopup() || advanced.releaseFocus();
}

void FmlumeAudioProcessorEditor::showPage (bool adv)
{
    if (! adv) advanced.releaseFocus(); // the focus belongs to the Advanced page's editing
    showingAdvanced = adv;
    showBrowser (false);
}

void FmlumeAudioProcessorEditor::showBrowser (bool show)
{
    showingBrowser = show;
    header.setBrowserOpen (show);
    browser.setVisible (show);
    simple.setVisible (! show && ! showingAdvanced);
    advanced.setVisible (! show && showingAdvanced);
    if (show) browser.open();
    refreshAll();
}

void FmlumeAudioProcessorEditor::refreshAll()
{
    seenVersion = processor.getModelVersion();
    const Preset p = ctx.snapshot();
    header.refresh (p);
    // Every page edits the same model; only the visible one needs updating now.
    if (showingBrowser) browser.refresh (p);
    else if (showingAdvanced) advanced.refresh (p);
    else simple.refresh (p);
    const juce::String stateError = processor.takeStateError();
    if (stateError.isNotEmpty())
    {
        setStatus ("The sound saved in this project could not be restored (" + stateError + "). The current sound was kept.", true, 30); // stays for 30 s
    }
    const juce::String stateNotice = processor.takeStateNotice();
    if (stateNotice.isNotEmpty())
    {
        setStatus ("While restoring this project: " + stateNotice + ".", false, 20);
    }
}

void FmlumeAudioProcessorEditor::timerCallback()
{
    header.tick();
    processor.withModel ([] (PatchController& pc) { return pc.pollExplore(); }); // finished variations (bumps the model version)
    processor.getKeyboardDisplay().show (keyboardState);
    float wheel = 0.0f;
    if (processor.takeMidiPitchBend (wheel)) bendWheel.setDisplayValue (wheel);
    if (processor.takeMidiModWheel (wheel)) modWheel.setDisplayValue (wheel);
    // Refresh on a model change, a tab change, or a change of the host parameters that some
    // read-outs are derived from (voice budget); those do not bump the model version.
    const int tab = advanced.tabs.getCurrentTabIndex();
    const fmlume::HostParams h = processor.currentHostParams();
    const int hostKey = h.polyphony | (h.unison << 6) | (h.quality << 10) | ((h.arpEnabled ? 1 : 0) << 12) | ((h.gateEnabled ? 1 : 0) << 13);
    if (processor.getModelVersion() != seenVersion || tab != seenTab || hostKey != seenHostKey)
    {
        seenTab = tab;
        seenHostKey = hostKey;
        refreshAll();
    }
}

void FmlumeAudioProcessorEditor::setStatus (const juce::String& text, bool error, int seconds)
{
    if (seconds <= 0) seconds = error ? 8 : 5;
    status.show ((error ? "! " : "") + text, error ? ui::kit::StatusLine::Tone::error : ui::kit::StatusLine::Tone::info, seconds * 1000);
}

// Keys played on screen. A key lit for a MIDI note (KeyboardDisplayFeed::show) is not played again.
void FmlumeAudioProcessorEditor::handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity)
{
    auto& display = processor.getKeyboardDisplay();
    if (display.isShowing()) return;
    display.screenKeyDown (channel, note);
    processor.uiNote (note, velocity, true);
}

void FmlumeAudioProcessorEditor::handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float)
{
    auto& display = processor.getKeyboardDisplay();
    if (display.isShowing()) return;
    display.screenKeyUp (channel, note);
    processor.uiNote (note, 0.0f, false);
}

void FmlumeAudioProcessorEditor::savePresetDialog()
{
    const Preset p = ctx.snapshot();
    // Owned by the editor (dialogs): in the editor's theme, and closed unanswered when the editor goes.
    dialogs.askText ("Save Preset", "Saved to your user preset folder. Factory presets are never overwritten.", ui::utf8 (p.meta.displayName), "Save", "Cancel",
                     [this] (const juce::String& typed) {
        const juce::String name = typed.trim();
        if (name.isEmpty()) return;
        // `replacing`: the file the user agreed to replace (as it was when the question was asked).
        // If another instance saves over it, or removes it, before the answer comes, nothing is
        // written: the user is told and can save again (LEGACY-006).
        auto doSave = [this, name] (std::optional<fmlume::files::FileStamp> replacing) {
            auto outcome = fmlume::PresetManager::SaveOutcome::failed;
            const juce::String err = processor.savePreset (name, replacing.has_value() ? &*replacing : nullptr, &outcome);
            if (outcome == fmlume::PresetManager::SaveOutcome::exists)
                setStatus ("Not saved: a user preset named \"" + name + "\" has appeared in the meantime. Save again to replace it or choose another name.", true);
            else if (outcome == fmlume::PresetManager::SaveOutcome::changed)
                setStatus ("Not saved: \"" + name + "\" was changed by another FMLUME after you were asked. Save again to decide.", true);
            else if (err.isNotEmpty()) setStatus ("Save failed: " + err, true);
            else setStatus ("Saved \"" + name + "\".", false);
            refreshAll(); // also after a refusal: the folder is not what the list showed
        };
        const auto target = processor.presetManager().saveTarget (name.toStdString());
        if (target.stamp.exists)
            dialogs.confirm ("Overwrite preset?", "A user preset named \"" + name + "\" already exists.", "Overwrite", "Cancel",
                             [doSave, stamp = target.stamp] (bool overwrite) { if (overwrite) doSave (stamp); });
        else doSave (std::nullopt);
    }, "Name");
}

void FmlumeAudioProcessorEditor::fileDialog (bool save)
{
    const juce::File userDir (processor.presetManager().getUserDirectory());
    chooser = std::make_unique<juce::FileChooser> (save ? "Export preset" : "Import preset", userDir.exists() ? userDir : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.fmlume");
    const int flags = save ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting)
                           : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
    juce::Component::SafePointer<FmlumeAudioProcessorEditor> safe (this);
    chooser->launchAsync (flags, [safe, save] (const juce::FileChooser& fc) {
        if (safe == nullptr) return;
        juce::File f = fc.getResult();
        if (f == juce::File()) return;
        juce::String imported, notice;
        juce::File exported;
        // Export completes the extension itself and never replaces a file the dialog did not ask about.
        const juce::String err = save ? safe->processor.exportPreset (f, &exported) : safe->processor.importPreset (f, &imported, &notice);
        if (save) f = exported;
        if (err.isNotEmpty()) safe->setStatus ((save ? "Export failed: " : "Import refused: ") + err, true);
        else
        {
            safe->setStatus (save ? "Exported " + f.getFileName()
                                  : "Imported as user preset \"" + imported + "\"." + (notice.isNotEmpty() ? " Note: " + notice + "." : juce::String()), false);
            safe->refreshAll(); // the browser stays open and shows the new user preset
        }
    });
}
