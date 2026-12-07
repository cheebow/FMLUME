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
//
// Nothing is dropped (independent review 1, M-4). Before this fix the rest was dropped once another
// replacement of the whole sound had been settled, on the grounds that it announces every parameter
// itself. It does not: setParam announces only the parameters whose value it changes, so a parameter
// that the later replacement left at the value this one had set was never announced at all.
// Now every collected call is made, in order. A value collected for an older replacement is passed
// as the parameter's value at that moment, and after the last value of each parameter the value is
// read once more and passed again if it differs - so whichever way this thread and the thread of the
// later replacement interleave, the host ends with the value the parameter has (the Kit's
// HostNotifierBase::deliverSettling). Gestures are passed as collected: every begin has its end and
// every value stays inside its gesture.
void HostNotifier::flush (const std::vector<Call>& calls, bool hasGeneration, std::uint64_t generation)
{
    deliverSettling (calls, [this, hasGeneration, generation] (const Call&)
    {
        return hasGeneration && soundGeneration.load() != generation;
    });
}
