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
// Nothing is left out, with one exception: when another replacement of the whole sound has been
// settled since (by another thread, or by the host re-entering from one of these calls), the rest
// is dropped, because that replacement announces every parameter itself and an older value must
// not reach the host after a newer state. Gestures that were already begun are still ended.
//
// The processor forwards addListener / removeListener to this object and registers only the relay
// with JUCE (both functions are virtual in JUCE 9.0.6). Calls from threads that are not collecting
// (ordinary edits, automation) pass straight through, as before.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cstdint>
#include <vector>

class HostNotifier final : public juce::AudioProcessorListener
{
public:
    HostNotifier() = default;

    void add (juce::AudioProcessorListener* listener);
    void remove (juce::AudioProcessorListener* listener);

    // While one of these is alive, parameter notifications raised on this thread are collected;
    // they are delivered when the outermost one on this thread goes away. Create it BEFORE taking
    // the model lock (in an enclosing scope), so that delivery happens after the lock is released.
    class Deferral final
    {
    public:
        explicit Deferral (HostNotifier& owner);
        ~Deferral();

    private:
        friend class HostNotifier;
        enum class Kind : uint8_t { gestureBegin, changed, gestureEnd };
        struct Entry { juce::AudioProcessor* processor; int index; float value; Kind kind; };

        HostNotifier& owner;
        Deferral* previous = nullptr; // the enclosing one on this thread (any owner)
        Deferral* outer = nullptr;    // the enclosing one of the same owner: it delivers
        std::vector<Entry> pending;
        uint64_t generation = 0;
        bool hasGeneration = false;

        JUCE_DECLARE_NON_COPYABLE (Deferral)
    };

    // Call inside the model lock, after the whole sound was replaced and its parameter values set.
    // Notifications collected for older replacements are not delivered any more.
    void soundReplaced() noexcept;

    void audioProcessorParameterChanged (juce::AudioProcessor*, int parameterIndex, float newValue) override;
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int parameterIndex) override;
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int parameterIndex) override;

private:
    juce::AudioProcessorListener* listenerAt (int index) const;
    int numListeners() const;
    Deferral* collecting() const noexcept;
    void deliver (const Deferral::Entry&);

    mutable juce::CriticalSection listenerLock; // only while the list is touched, never during a call
    juce::Array<juce::AudioProcessorListener*> listeners;
    std::atomic<uint64_t> soundGeneration { 0 };

    JUCE_DECLARE_NON_COPYABLE (HostNotifier)
};
