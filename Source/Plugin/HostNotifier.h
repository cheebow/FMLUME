// Relay for what the plug-in tells the host (the plug-in wrapper).
//
// Calling the host synchronously while holding the model lock can deadlock: a host may, inside a
// "parameter changed" call, wait for another of its threads that is saving or restoring the
// plug-in's state at that moment, and that thread waits for the model lock (the same structure as
// POLYBRISK's R-1). So:
//   1. A replacement of the whole sound (preset load, new sound, restored project state) settles
//      everything inside the model lock: the patch and the parameter values (APVTS included).
//   2. What JUCE would tell the host meanwhile (gesture begin, parameter changed, gesture end) is
//      only collected here, per thread.
//   3. After the lock is released the collected calls are made, on the same thread, in the same
//      order, with the same values.
// Nothing is left out. When another replacement of the whole sound has been settled since (by
// another thread, or by the host re-entering from one of these calls), an older value must not
// reach the host after the newer state: such a value is passed as the parameter's value now, and
// the last value of each parameter is compared with the parameter once more after it was passed
// (HostNotifier.cpp, flush). It is not dropped: a replacement announces only the parameters it
// changes, so a dropped call could be the only one that parameter gets.
//
// The processor forwards addListener / removeListener to this object and registers only the relay
// with JUCE (both functions are virtual in JUCE 9.0.6). Calls from threads that are not collecting
// (ordinary edits, automation) pass straight through, as before.
//
// The frame is CheebowAudioKit's (cheebow/audio/plugin/HostNotifier.h, HostNotifierBase): the list of
// the wrapper's listeners and its lock, the per-thread chain of Deferrals, handing a nested one's
// calls to the enclosing one, and making each call in JUCE's order. What is FMLUME's own is the policy
// in this class: which calls are collected (values and gestures; audioProcessorChanged passes straight
// through), and what happens to the calls of an older replacement (above).
#pragma once
#include <cheebow/audio/plugin/HostNotifier.h>
#include <atomic>
#include <cstdint>
#include <vector>

class HostNotifier final : public cheebow::audio::plugin::HostNotifierBase
{
public:
    // Values and gestures are collected, audioProcessorChanged is not; of nested Deferrals of this
    // relay on one thread, the outermost delivers.
    HostNotifier() noexcept : HostNotifierBase (Collect { true, false }, Nesting::outermostDelivers) {}

    // While one of these is alive, parameter notifications raised on this thread are collected;
    // they are delivered when the outermost one on this thread goes away. Create it BEFORE taking
    // the model lock (in an enclosing scope), so that delivery happens after the lock is released.
    // (Deferral is HostNotifierBase::Deferral: `HostNotifier::Deferral notifications (hostNotifier);`)

    // Call inside the model lock, after the whole sound was replaced and its parameter values set.
    // Values collected for older replacements are delivered as the parameters' current values.
    void soundReplaced() noexcept;

private:
    void flush (const std::vector<Call>& calls, bool hasGeneration, std::uint64_t generation) override;

    std::atomic<std::uint64_t> soundGeneration { 0 };
};
