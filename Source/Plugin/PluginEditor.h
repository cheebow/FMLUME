#pragma once
#include "Plugin/PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "UI/Advanced/AdvancedPage.h"
#include "UI/Browser/PresetBrowser.h"
#include "UI/Common/Header.h"
#include "UI/Simple/SimplePage.h"

#include <cheebow/audio/ui/About.h>
#include <cheebow/audio/ui/Popups.h>

class FmlumeAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                         private juce::Timer,
                                         private juce::MidiKeyboardState::Listener
{
public:
    explicit FmlumeAudioProcessorEditor (FmlumeAudioProcessor&);
    ~FmlumeAudioProcessorEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    // Where keyboard focus must move when `focused` receives it (nullptr = leave it there):
    // anything in this editor that is neither a text field nor the sink hands it to the sink.
    juce::Component* focusTargetFor (juce::Component* focused) const { return focusGuard.targetFor (focused); }
    // Test access: the dialogs this editor has open (closed unanswered with the editor), the status line, the header.
    ui::kit::DialogOwner& getDialogs() noexcept { return dialogs; }
    ui::kit::StatusLine& getStatusLine() noexcept { return status; }
    ui::Header& getHeader() noexcept { return header; }
    ui::AdvancedPage& getAdvanced() noexcept { return advanced; }
    juce::MidiKeyboardState& getKeyboardState() noexcept { return keyboardState; }
    void openSaveDialog() { savePresetDialog(); }
    // About (a click on the logo or the product name): version, build kind (Release / Trial / Dev), format, licences
    // and the manual update check (nothing is fetched until its button is pressed).
    static ui::kit::ProductInfo productInfo (juce::AudioProcessor::WrapperType);
    void showAbout (ui::kit::FetchFunction fetch = ui::kit::fetchHttps);
    ui::kit::AboutLauncher& aboutLauncher() noexcept { return about; }
    // Escape releases the source focus (taken only while a source is selected; every other key is the host's).
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void refreshAll();
    void showPage (bool advanced);
    void showBrowser (bool show);
    void savePresetDialog();
    void fileDialog (bool save);
    void setStatus (const juce::String& text, bool error, int seconds = 0); // 0: 8 s for errors, 5 s otherwise
    void handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float velocity) override;

    FmlumeAudioProcessor& processor;
    ui::LumeLookAndFeel lookAndFeel;
    ui::Ctx ctx;
    juce::TooltipWindow tooltips { this, 600 };
    ui::Header header;
    ui::SimplePage simple;
    ui::AdvancedPage advanced;
    ui::PresetBrowser browser;
    juce::MidiKeyboardState keyboardState;
    juce::MidiKeyboardComponent keyboard { keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard };
    ui::PerformanceWheel bendWheel { ui::PerformanceWheel::Kind::pitchBend, "BEND" };
    ui::PerformanceWheel modWheel { ui::PerformanceWheel::Kind::modulation, "MOD" };
    // Keyboard strip as in POLYBRISK: 88 keys (A0..C8) filling the width, wheels on the left.
    static constexpr int keyboardHeight = 84, wheelWidth = 34, wheelAreaWidth = 2 * wheelWidth + 16;
    static constexpr int lowestKey = 21, highestKey = 108, whiteKeys = 52;
    ui::kit::StatusLine status;
    ui::kit::DialogOwner dialogs { *this }; // Save Preset, Overwrite preset?: closed unanswered when the editor goes
    std::unique_ptr<juce::FileChooser> chooser;
    ui::kit::AboutLauncher about;
    // The host keeps its keys (docs/DECISIONS.md D-043, D-049): only text fields hold the keyboard. The editor itself
    // is the sink: it accepts focus but handles no key, so keys go to the host. Declared last: removed first.
    ui::kit::KeyboardFocusGuard focusGuard { *this, *this };
    uint32_t seenVersion = 0;
    int seenTab = -1, seenHostKey = -1;
    bool showingAdvanced = false, showingBrowser = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FmlumeAudioProcessorEditor)
};
