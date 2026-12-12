// FMLUME synth engine: 6-operator PM voices, unison, global filter, modulation, trance gate, FX chain.
// Host independent. process() is real-time safe: no allocation, locks, I/O or logging.
#pragma once
#include "Core/Model.h"
#include "Core/Params.h"
#include "Core/PatchCompiler.h"
#include "DSP/FX/FxChain.h"
#include "DSP/Filter/Svf.h"
#include "DSP/Modulation/Lfo.h"
#include "DSP/Sequencer/Performer.h"
#include "DSP/Sequencer/TranceGate.h"
#include "DSP/Util/DspUtil.h"
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace fmlume
{
class SynthEngine
{
public:
    static constexpr int kControlInterval = 32; // host samples between control updates
    static constexpr int kMaxOversample = 4;
    static constexpr int kPatchSlots = 10;      // current + up to 9 older generations (SPEC §3.1: >= 8)

    SynthEngine();
    ~SynthEngine();

    // ---- non-realtime API -------------------------------------------------------------
    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    // Validates, compiles and hands a patch to the audio thread (lock-free mailbox, latest wins).
    // forceNewGeneration: true for preset loads / Explorer previews; false for incremental edits,
    // which update the sounding patch in place when the structure (graph, waveforms) is unchanged.
    // levelTrimDb: added to the Preset Level host value (an Explorer preview's level against the current sound's, D-083).
    bool setPatch (const PatchData& data, bool forceNewGeneration = true, std::string* error = nullptr, float levelTrimDb = 0.0f);
    // Tells the engine that the whole sound was just replaced (preset load, restored project state),
    // as opposed to an edit. Call after setPatch, from any thread. If nothing is sounding at the next
    // block (no voice, and the voice path has run out: more than 0.25 s of silence), the global
    // filter starts the new sound at its own cutoff / resonance / drive instead of gliding there from
    // the previous sound's: while idle the filter is not processed, so its glide would otherwise
    // only happen under the first note, however long after the switch (D-065). Nothing else is
    // touched: LFO and operator phases, the clock, effect tails, held keys and the pedal stay as they
    // are, and while anything sounds the call has no effect at all.
    void soundReplaced() noexcept { restartIfIdle.store (true, std::memory_order_release); }
    static int latencyForQuality (int quality); // host samples, includes the FX chain's fixed latency
    int getLatencySamples() const { return latencyForQuality (activeQuality.load()); }
    // Largest number of simultaneous notes for a polyphony / unison setting (SPEC §5.1 budget).
    static int effectiveMaxNotes (int polyphony, int unison);

    // ---- realtime API -----------------------------------------------------------------
    // Renders n frames. Events must be sorted by offset; offsets are clamped to the block.
    void process (float* left, float* right, int n, const MidiEvent* events, int numEvents,
                  const HostParams& host, const TransportInfo& transport);

    // ---- meters (any thread) ----------------------------------------------------------
    int getActiveVoiceCount() const { return meterNotes.load (std::memory_order_relaxed); }
    int getActiveSubVoiceCount() const { return meterSubs.load (std::memory_order_relaxed); }
    float getPeak (int channel) const { return meterPeak[channel & 1].load (std::memory_order_relaxed); }
    uint32_t getAppliedGeneration() const { return consumedGen.load (std::memory_order_acquire); }
    int getActiveQuality() const { return activeQuality.load(); }

    // ---- modulation display (any thread; written once per block by process()) -----------------
    // Normalised offset of a parameter from its stored value right now (macros, quick controls and the
    // Mod Matrix together); 0 when nothing moves it. The effective value of a macro (0..1) after the routes
    // that modulate it, and the current value of each modulation source (D-081).
    float getLiveDelta (int code) const { return code >= 0 && code < pc::total ? liveDelta[code].load (std::memory_order_relaxed) : 0.0f; }
    float getLiveMacro (int macro) const { return macro >= 0 && macro < kNumMacros ? liveMacro[macro].load (std::memory_order_relaxed) : 0.5f; }
    float getLiveSource (ModSource s) const { return (int) s > 0 && (int) s < (int) ModSource::Count ? liveSource[(int) s].load (std::memory_order_relaxed) : 0.0f; }
    // The note whose voice values are shown (the newest sounding note, PS-002 R6), -1 when none sounds (D-082).
    int getLiveVoiceNote() const { return liveVoiceNote.load (std::memory_order_relaxed); }
    // Counts the processed blocks (display only: the screen shows the live dot only while the audio runs, PS-002 R20).
    uint32_t getLiveBlocks() const { return liveBlocks.load (std::memory_order_relaxed); }

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    std::atomic<int> meterNotes { 0 }, meterSubs { 0 };
    std::atomic<float> meterPeak[2] { { 0.0f }, { 0.0f } };
    std::atomic<uint32_t> consumedGen { 0 };
    std::atomic<int> activeQuality { 1 };
    std::atomic<bool> restartIfIdle { false };
    std::atomic<float> liveDelta[pc::total] {};
    std::atomic<float> liveMacro[kNumMacros] {};
    std::atomic<float> liveSource[(int) ModSource::Count] {};
    std::atomic<int> liveVoiceNote { -1 };
    std::atomic<uint32_t> liveBlocks { 0 };
};
} // namespace fmlume
