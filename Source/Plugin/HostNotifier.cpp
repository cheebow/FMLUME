#include "Plugin/HostNotifier.h"

namespace
{
// What this thread is collecting right now (nested ones are reached through `previous`).
thread_local HostNotifier::Deferral* activeDeferral = nullptr;
} // namespace

void HostNotifier::add (juce::AudioProcessorListener* listener)
{
    const juce::ScopedLock sl (listenerLock);
    listeners.addIfNotAlreadyThere (listener);
}

void HostNotifier::remove (juce::AudioProcessorListener* listener)
{
    const juce::ScopedLock sl (listenerLock);
    listeners.removeFirstMatchingValue (listener);
}

juce::AudioProcessorListener* HostNotifier::listenerAt (int index) const
{
    const juce::ScopedLock sl (listenerLock);
    return listeners[index];
}

int HostNotifier::numListeners() const
{
    const juce::ScopedLock sl (listenerLock);
    return listeners.size();
}

HostNotifier::Deferral* HostNotifier::collecting() const noexcept
{
    for (auto* d = activeDeferral; d != nullptr; d = d->previous)
        if (&d->owner == this) return d;
    return nullptr;
}

// Same order as JUCE (last listener first). One at a time, so the list may change during a call.
void HostNotifier::deliver (const Deferral::Entry& e)
{
    for (int i = numListeners(); --i >= 0;)
        if (auto* l = listenerAt (i))
        {
            if (e.kind == Deferral::Kind::changed) l->audioProcessorParameterChanged (e.processor, e.index, e.value);
            else if (e.kind == Deferral::Kind::gestureBegin) l->audioProcessorParameterChangeGestureBegin (e.processor, e.index);
            else l->audioProcessorParameterChangeGestureEnd (e.processor, e.index);
        }
}

void HostNotifier::audioProcessorParameterChanged (juce::AudioProcessor* p, int index, float value)
{
    const Deferral::Entry e { p, index, value, Deferral::Kind::changed };
    if (auto* d = collecting()) d->pending.push_back (e); else deliver (e);
}

void HostNotifier::audioProcessorParameterChangeGestureBegin (juce::AudioProcessor* p, int index)
{
    const Deferral::Entry e { p, index, 0.0f, Deferral::Kind::gestureBegin };
    if (auto* d = collecting()) d->pending.push_back (e); else deliver (e);
}

void HostNotifier::audioProcessorParameterChangeGestureEnd (juce::AudioProcessor* p, int index)
{
    const Deferral::Entry e { p, index, 0.0f, Deferral::Kind::gestureEnd };
    if (auto* d = collecting()) d->pending.push_back (e); else deliver (e);
}

void HostNotifier::audioProcessorChanged (juce::AudioProcessor* p, const ChangeDetails& details)
{
    for (int i = numListeners(); --i >= 0;)
        if (auto* l = listenerAt (i)) l->audioProcessorChanged (p, details);
}

void HostNotifier::soundReplaced() noexcept
{
    const uint64_t g = soundGeneration.fetch_add (1) + 1;
    // every collector of this owner on this thread now belongs to this replacement
    for (auto* d = activeDeferral; d != nullptr; d = d->previous)
        if (&d->owner == this) { d->generation = g; d->hasGeneration = true; }
}

HostNotifier::Deferral::Deferral (HostNotifier& o) : owner (o)
{
    outer = owner.collecting();
    previous = activeDeferral;
    activeDeferral = this;
}

HostNotifier::Deferral::~Deferral()
{
    // Stop collecting first: whatever is raised from here on (also by the host calling back from a
    // notification) is delivered at once, or collected by the enclosing one.
    activeDeferral = previous;

    if (outer != nullptr)
    {
        // Nested inside another collector of the same owner (the model lock is recursive and may
        // still be held): hand everything to it. Nothing is delivered here.
        outer->pending.insert (outer->pending.end(), pending.begin(), pending.end());
        if (hasGeneration) { outer->generation = generation; outer->hasGeneration = true; }
        return;
    }

    bool stale = false;
    juce::Array<int> begun; // gestures the host was told about: each of them is ended, stale or not
    for (const auto& e : pending)
    {
        // Another replacement of the whole sound was settled meanwhile: it announces every
        // parameter itself. An older value must not follow it.
        stale = stale || (hasGeneration && owner.soundGeneration.load() != generation);
        if (e.kind == Kind::gestureEnd)
        {
            if (begun.contains (e.index)) { begun.removeFirstMatchingValue (e.index); owner.deliver (e); }
            continue;
        }
        if (stale) continue;
        if (e.kind == Kind::gestureBegin) begun.add (e.index);
        owner.deliver (e);
    }
}
