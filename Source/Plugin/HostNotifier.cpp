#include "Plugin/HostNotifier.h"

void HostNotifier::soundReplaced() noexcept
{
    const std::uint64_t g = soundGeneration.fetch_add (1) + 1;
    // every collector of this owner on this thread now belongs to this replacement
    markScopes (g);
}

// The outermost Deferral of this relay on its thread is going away (it has stopped collecting: what is
// raised from here on, also by the host calling back from a notification, is delivered at once or
// collected by an enclosing one). `calls` holds its own calls and those of the nested ones, in order.
void HostNotifier::flush (const std::vector<Call>& calls, bool hasGeneration, std::uint64_t generation)
{
    bool stale = false;
    juce::Array<int> begun; // gestures the host was told about: each of them is ended, stale or not
    for (const auto& e : calls)
    {
        // Another replacement of the whole sound was settled meanwhile: it announces every
        // parameter itself. An older value must not follow it.
        stale = stale || (hasGeneration && soundGeneration.load() != generation);
        if (e.kind == Kind::gestureEnd)
        {
            if (begun.contains (e.index)) { begun.removeFirstMatchingValue (e.index); deliver (e); }
            continue;
        }
        if (stale) continue;
        if (e.kind == Kind::gestureBegin) begun.add (e.index);
        deliver (e);
    }
}
