// Series header: the CheebowAudioKit header (cheebow::audio::ui::Header, extracted through SONOVEIL from this
// product's header) set up as FMLUME's (stage 6E-2, docs/DECISIONS.md D-071): logo mark + wordmark (+ DEV tag; the
// logo only below 1100 px), preset stepper + name (opens the browser), Save, SIMPLE / ADVANCED, OUT slider with a slim
// stereo meter and LIMIT indicator. OUT is the real master.gainDb parameter: FMLUME's value text, filled from 0 dB,
// double-click = 0 dB. FMLUME keeps its wordmark (a fixed place, cyan -> violet with a touch of pink) and the edited
// mark polled from the processor.
#pragma once
#include "UI/Common/Widgets.h"

#include <cheebow/audio/ui/Header.h>

namespace ui
{
class Header final : public juce::Component
{
public:
    explicit Header (Ctx&);
    void resized() override;
    void refresh (const fmlume::Preset&);
    void tick(); // output meter and the edited mark, 30 Hz
    void setBrowserOpen (bool open) { bar.setPresetMenuOpen (open); }
    // SIMPLE / ADVANCED (0 / 1): onChange when the user picks the other one.
    kit::SegmentedControl viewSwitch { { "SIMPLE", "ADVANCED" } };
    std::function<void()> onSave, onBrowse;
    kit::Header& kitHeader() noexcept { return bar; }

private:
    Ctx& ctx;
    kit::Header bar;
};
} // namespace ui
