#pragma once
#include "UI/Common/Bindings.h"
#include "UI/Advanced/OperatorGraphs.h"
#include "UI/Advanced/ModUi.h"

namespace ui
{
// Advanced > Filter & Mod (D-081, D-082): four pages, so nothing scrolls at any window size.
//   Global Sources: the filter, LFO 1 / 2, Mod Envelope 1 / 2 (their knobs are destinations: the source chips show here)
//   Voice Sources:  the Voice LFO and the Voice Mod Envelope (run for each note; no destinations on this page)
//   Matrix:         the 16 routes
//   Macros:         the macro assignments
class ModulationTab final : public juce::Component
{
public:
    explicit ModulationTab (Ctx&);
    ~ModulationTab() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh (const fmlume::Preset&);

    enum Page { sourcesPage, voicePage, matrixPage, macrosPage, kNumPages };
    void showPage (int page);
    int page() const { return currentPage; }
    std::function<void()> onPageChanged;
    juce::TextButton& pageButton (int i) { return pageButtons[i]; }
    ModMatrixView& matrix() { return matrixView; }
    // The Macros page with macro `index` chosen (a route into a macro is shown there; D-090). Screen only.
    void showMacro (int index);
    juce::Component& macroSelector() { return macroSelect; }
    static constexpr int kPageBarHeight = 28;

private:
    struct LfoBox;
    struct MappingRow;
    struct Env2Knob;
    struct PlainKnob;
    struct VoiceLfoBox;
    void rebuildTargets (const fmlume::Preset&);
    Ctx& ctx;
    juce::TextButton pageButtons[kNumPages];
    juce::Label pageInfo;
    int currentPage = -1;
    std::unique_ptr<LfoBox> lfos[2];
    EnvelopeView envGraph, env2Graph;
    juce::OwnedArray<ModelKnob> envKnobs, filterKnobs;
    juce::OwnedArray<Env2Knob> env2Knobs;
    // Voice Sources (D-082)
    std::unique_ptr<VoiceLfoBox> voiceLfo;
    EnvelopeView voiceEnvGraph;
    juce::OwnedArray<PlainKnob> voiceEnvKnobs;
    juce::Label voiceInfo, voiceNow;
    std::unique_ptr<BoundCombo> filterType;
    ModMatrixView matrixView;
    juce::ComboBox macroSelect;
    juce::TextEditor macroName;
    juce::OwnedArray<MappingRow> mappings;
    juce::Label macroHint, macroRoutes;
    juce::String targetSignature, macroNameOwner;
    int selectedMacro = 0;
    juce::Rectangle<int> lfoArea, envArea, env2Area, matrixArea, macroArea, filterArea, voiceLfoArea, voiceEnvArea, voiceInfoArea;
public:
    void tickLive(); // the note the voice values are shown for (Voice Sources)
    juce::Label& voiceNowLabel() { return voiceNow; }
};
} // namespace ui
