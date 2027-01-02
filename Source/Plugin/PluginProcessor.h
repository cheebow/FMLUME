#pragma once
#include "Core/PatchController.h"
#include "DSP/FM/SynthEngine.h"
#include "Plugin/HostNotifier.h"
#include "Plugin/KeyboardDisplayFeed.h"
#include "Presets/PresetManager.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <mutex>

// Host-facing wrapper. The audio thread only touches `engine`, the parameter atomics and the
// lock-free UI note queue; the editable model lives in `controller` behind `modelMutex`
// (message thread + state save/restore threads, never the audio thread).
//
// State rules (docs/ARCHITECTURE.md "State and host notification"):
//  - The whole sound (patch + the host parameters a preset stores) is replaced inside `modelMutex`,
//    so a state that is read (getStateInformation) is always one sound, never half of two.
//  - The host is never called while `modelMutex` is held: parameter notifications raised inside it
//    are collected by `hostNotifier` and delivered after the lock is released (HostNotifier.h).
//  - File work (presets, favourites) is never done inside `modelMutex`.
class FmlumeAudioProcessor final : public juce::AudioProcessor,
                                   private juce::Timer
{
public:
    FmlumeAudioProcessor();
    ~FmlumeAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    // The development build is a separate plug-in (docs/DECISIONS.md D-047).
   #if FMLUME_DEV_BUILD
    static constexpr bool kDevBuild = true;
    const juce::String getName() const override { return "FMLUME Dev"; }
   #else
    static constexpr bool kDevBuild = false;
    const juce::String getName() const override { return "FMLUME"; }
   #endif
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; } // longest reverb decay

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // The host's (wrapper's) listeners are kept by the relay; JUCE's own list holds only the relay.
    void addListener (juce::AudioProcessorListener* listener) override { hostNotifier.add (listener); }
    void removeListener (juce::AudioProcessorListener* listener) override { hostNotifier.remove (listener); }

    // ---- model access for the editor (message thread) -----------------------------------
    template <typename Fn>
    auto withModel (Fn&& fn)
    {
        // Declared before the lock: what `fn` makes JUCE tell the host (a preset load sets host
        // parameters) is delivered after the lock is released.
        HostNotifier::Deferral notifications (hostNotifier);
        std::lock_guard<std::recursive_mutex> lock (modelMutex);
        followPresetLevel(); // the model sees the Preset Level that is heard (D-083)
        return fn (controller);
    }
    fmlume::PresetManager& presetManager() { return presets; }
    uint32_t getModelVersion() const { return modelVersion.load(); }
    fmlume::HostParams currentHostParams() const;
    // Edited since it was loaded / saved: model edits or a moved preset-stored host parameter (macro, ...).
    bool isPresetDirty();

    // Preset operations (message thread). Return an error message, empty on success.
    juce::String loadPresetIndex (int listIndex);
    // `replacing`: nullptr = save only as a new file; otherwise the file the user agreed to replace
    // (PresetManager::saveTarget at the time of the question). `outcome` tells "exists" (a file of
    // that name is there and was not agreed on) and "changed" (it is no longer the agreed file) apart.
    juce::String savePreset (const juce::String& name, const fmlume::files::FileStamp* replacing = nullptr,
                             fmlume::PresetManager::SaveOutcome* outcome = nullptr);
    // `chosen`: the file the user picked in the save dialog (which asked before replacing exactly
    // that name). The extension is completed to ".fmlume"; if that makes it another file, that
    // file is never replaced. `written` receives the file that was written.
    juce::String exportPreset (const juce::File& chosen, juce::File* written = nullptr);
    // Adds the file to the user presets and loads it. `notice`: something the user should know (e.g. an old
    // Morph preset whose second sound was dropped).
    juce::String importPreset (const juce::File& file, juce::String* importedName = nullptr, juce::String* notice = nullptr);
    int currentPresetIndex();
    // Why the last project-state restore was refused (empty if it worked). Reading clears it.
    juce::String takeStateError();
    // Something to tell the user about the last restored project state (empty if nothing). Reading clears it.
    juce::String takeStateNotice();
    void stepPreset (int delta);

    // On-screen keyboard / audition notes (lock-free hand-over to the audio thread).
    // Call from the message thread only (one writer). Notes pressed while the audio is not running
    // are not played later; a key release is never lost (see processBlock).
    void uiNote (int note, float velocity, bool on);
    void auditionChord();
    static constexpr juce::uint32 kStaleUiNoteMs = 500;
    static constexpr int kAuditionNotes[2] = { 60, 67 }; // C4 + G4
    // On-screen wheels (bend -1..1, mod 0..1) and the values last received over MIDI (for display).
    void setUiPitchBend (float v) noexcept { uiBend.store (v); uiBendDirty.store (true); }
    void setUiModWheel (float v) noexcept { uiMod.store (v); uiModDirty.store (true); }
    bool takeMidiPitchBend (float& v) noexcept { if (! midiBendDirty.exchange (false)) return false; v = midiBend.load(); return true; }
    bool takeMidiModWheel (float& v) noexcept { if (! midiModDirty.exchange (false)) return false; v = midiMod.load(); return true; }
    // Notes received as MIDI (an external keyboard, the host), for the on-screen keyboard's display. The editor
    // starts and stops it and shows it from its timer (message thread); processBlock feeds it.
    KeyboardDisplayFeed& getKeyboardDisplay() noexcept { return keyboardDisplay; }

    // Meters
    float getPeak (int ch) const { return engine.getPeak (ch); }
    // Modulation display (D-081): what the audio thread wrote at the end of its last block.
    float getLiveDelta (int code) const { return engine.getLiveDelta (code); }
    float getLiveMacro (int macro) const { return engine.getLiveMacro (macro); }
    float getLiveSource (fmlume::ModSource s) const { return engine.getLiveSource (s); }
    int getLiveVoiceNote() const { return engine.getLiveVoiceNote(); } // the note voice values are shown for, -1 none (D-082)
    int getActiveVoiceCount() const { return engine.getActiveVoiceCount(); }
    uint32_t getLiveBlocks() const { return engine.getLiveBlocks(); } // processed blocks (display only)

private:
    HostNotifier hostNotifier; // before every other member: created first, destroyed last

public:
    juce::AudioProcessorValueTreeState apvts;

    static constexpr const char* kMacroIds[8] = { "macro.1", "macro.2", "macro.3", "macro.4", "macro.5", "macro.6", "macro.7", "macro.8" };
    static constexpr const char* kQuickIds[4] = { "fx.quick.warmth", "fx.quick.width", "fx.quick.space", "fx.quick.echo" };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;
    void applyHostValues (const fmlume::HostParams& h);
    void setParam (const char* id, float plainValue);
    void loadFactoryPresets();

    fmlume::SynthEngine engine;
    fmlume::PatchController controller;
    fmlume::PresetManager presets;
    std::recursive_mutex modelMutex;
    std::atomic<uint32_t> modelVersion { 1 };
    juce::String stateError, stateNotice; // guarded by modelMutex

    // Parameter atomics (owned by APVTS)
    std::atomic<float>* pGain = nullptr; std::atomic<float>* pPan = nullptr; std::atomic<float>* pPoly = nullptr;
    std::atomic<float>* pUnison = nullptr; std::atomic<float>* pDetune = nullptr; std::atomic<float>* pSpread = nullptr;
    std::atomic<float>* pQuality = nullptr; std::atomic<float>* pMacro[8] {};
    std::atomic<float>* pFxBypass = nullptr; std::atomic<float>* pQuick[4] {};
    std::atomic<float>* pArp = nullptr; std::atomic<float>* pGate = nullptr;
    std::atomic<float>* pPresetLevel = nullptr; // "preset.level" (D-083)
    void followPresetLevel(); // under modelMutex: output.levelDb follows the host parameter "preset.level"
    float lastModelLevel = 0.0f;                // the output.levelDb last put on the host parameter (under modelMutex)
    uint64_t levelGeneration = 0;               // the sound generation it belongs to

    // UI -> audio note queue
    struct UiNote { uint8_t note, velocity; bool on; juce::uint32 ms; };
    bool pushUiNote (const UiNote&);
    juce::AbstractFifo uiFifo { 128 };
    UiNote uiNotes[128] {};
    std::atomic<bool> uiOverflow { false }; // an event did not fit: the audio thread releases every on-screen note
    bool uiDown[128] {};                    // audio thread: on-screen / audition notes handed to the engine, not yet released
    int auditionOffCountdown = -1;
    std::atomic<float> uiBend { 0.0f }, uiMod { 0.0f }, midiBend { 0.0f }, midiMod { 0.0f };
    std::atomic<bool> uiBendDirty { false }, uiModDirty { false }, midiBendDirty { false }, midiModDirty { false };
    std::atomic<bool> wasBypassed { false };
    std::atomic<int> restoringState { 0 };  // setStateInformation calls in the middle of their transaction: processBlock keeps the events and is silent
    KeyboardDisplayFeed keyboardDisplay;

    std::vector<fmlume::MidiEvent> eventBuffer;
    std::vector<float> scratchR;
    double currentSampleRate = 48000.0;
    int reportedLatency = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FmlumeAudioProcessor)
};
