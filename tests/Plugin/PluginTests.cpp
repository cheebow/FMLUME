// Plug-in level regression tests of the maintenance update (processor + JUCE, no host needed):
// host notification outside the model lock, state consistency, on-screen keys, typed parameter
// values, export. No test pumps a message loop: everything must be complete when a call returns.
#include "TestFramework.h"
#include "TestOs.h"
#include "Core/Utf8Path.h"
#include "Plugin/PluginEditor.h"
#include "Core/Templates.h"
#include "Presets/PresetSerializer.h"
#include "Presets/SafeFileFaults.h"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <map>
#include <thread>

using namespace fmlume;
namespace fs = std::filesystem;

namespace
{
juce::MemoryBlock stateOf (FmlumeAudioProcessor& p)
{
    juce::MemoryBlock data;
    p.getStateInformation (data);
    return data;
}
juce::String jsonIn (const juce::MemoryBlock& data)
{
    return juce::ValueTree::readFromData (data.getData(), data.getSize()).getProperty ("json").toString();
}
juce::String jsonOf (FmlumeAudioProcessor& p) { return jsonIn (stateOf (p)); }
juce::MemoryBlock blobFromJson (const juce::String& json, const char* type = "FMLUME_STATE")
{
    juce::ValueTree tree (type);
    tree.setProperty ("version", 1, nullptr);
    tree.setProperty ("json", json, nullptr);
    juce::MemoryBlock data;
    juce::MemoryOutputStream out (data, false);
    tree.writeToStream (out);
    return data;
}
// A project state made from a template (no arpeggiator, so a held key simply sustains).
juce::MemoryBlock blobFor (Category c, const std::function<void (Preset&, HostParams&)>& tweak = nullptr)
{
    PatchController pc;
    Preset p = makeCategoryPreset (c);
    HostParams h = p.data.host;
    h.arpEnabled = false;
    if (tweak) tweak (p, h);
    pc.loadPreset (p);
    std::string json;
    stateToJson (pc.presetForSave (h), h, json);
    return blobFromJson (juce::String (juce::CharPointer_UTF8 (json.c_str())));
}
void restore (FmlumeAudioProcessor& p, const juce::MemoryBlock& b) { p.setStateInformation (b.getData(), (int) b.getSize()); }

struct Event
{
    enum Kind { begin, changed, end, other } kind;
    int index;
    float value;
    std::thread::id thread;
};
struct Listener final : public juce::AudioProcessorListener
{
    std::vector<Event> events;
    std::function<void (const Event&)> onEvent;
    std::mutex m;
    void add (Event e)
    {
        e.thread = std::this_thread::get_id();
        { std::lock_guard<std::mutex> lock (m); events.push_back (e); }
        if (onEvent) onEvent (e);
    }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int i, float v) override { add ({ Event::changed, i, v, {} }); }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override { add ({ Event::other, -1, 0.0f, {} }); }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int i) override { add ({ Event::begin, i, 0.0f, {} }); }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int i) override { add ({ Event::end, i, 0.0f, {} }); }
    int count (Event::Kind k) const { int n = 0; for (auto& e : events) n += e.kind == k ? 1 : 0; return n; }
    // Per announcing thread: every gesture that was begun is ended, and a value only arrives inside
    // its gesture. (Two threads may announce the same parameter at the same time, as with JUCE itself.)
    bool wellFormed() const
    {
        std::map<std::pair<std::thread::id, int>, int> open;
        for (auto& e : events)
        {
            const auto key = std::make_pair (e.thread, e.index);
            if (e.kind == Event::begin) { if (open[key]++ != 0) return false; }
            else if (e.kind == Event::end) { if (--open[key] != 0) return false; }
            else if (e.kind == Event::changed && open[key] != 1) return false;
        }
        for (auto& o : open) if (o.second != 0) return false;
        return true;
    }
};

// The factory preset whose load changes the most host parameters, seen from the start-up sound.
int busiestPreset (int* notifications = nullptr, int skip = -1)
{
    int best = -1, bestCount = -1;
    FmlumeAudioProcessor probe;
    const int count = (int) probe.presetManager().entries().size();
    for (int i = 1; i < count && i < 60; ++i)
    {
        if (i == skip) continue;
        FmlumeAudioProcessor p;
        Listener l;
        p.addListener (&l);
        p.loadPresetIndex (i);
        p.removeListener (&l);
        if (l.count (Event::changed) > bestCount) { bestCount = l.count (Event::changed); best = i; }
    }
    if (notifications != nullptr) *notifications = bestCount;
    return best;
}

struct TempDir
{
    explicit TempDir (const char* tag)
    {
        const char* base = std::getenv ("FMLUME_TEST_TEMP_DIR");
        path = utf8FromPath ((base != nullptr && base[0] != 0 ? fs::path (base) : fs::temp_directory_path()) / (std::string ("fmlume-plugin-") + tag + "-" + makePatchId()));
        fs::create_directories (pathFromUtf8 (path));
    }
    ~TempDir() { files::fileFaults().reset(); std::error_code ec; fs::remove_all (pathFromUtf8 (path), ec); }
    juce::File file (const juce::String& name) const { return juce::File (juce::String::fromUTF8 (path.c_str())).getChildFile (name); }
    std::string path;
};

// Renders `seconds`; returns the RMS of the last 0.25 s (both channels).
double run (FmlumeAudioProcessor& p, double seconds, juce::MidiBuffer* first = nullptr, int block = 512, std::vector<float>* capture = nullptr)
{
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    const int blocks = juce::jmax (1, (int) (seconds * 48000.0 / block));
    double sum = 0.0;
    int n = 0;
    for (int i = 0; i < blocks; ++i)
    {
        buffer.clear();
        midi.clear();
        if (i == 0 && first != nullptr) midi.swapWith (*first);
        p.processBlock (buffer, midi);
        if (capture != nullptr) capture->insert (capture->end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
        if (i >= blocks - juce::jmax (1, (int) (0.25 * 48000.0 / block)))
            for (int s = 0; s < block; ++s) { sum += (double) buffer.getSample (0, s) * buffer.getSample (0, s) + (double) buffer.getSample (1, s) * buffer.getSample (1, s); ++n; }
    }
    return std::sqrt (sum / juce::jmax (1, n));
}
std::unique_ptr<FmlumeAudioProcessor> sustaining()
{
    auto p = std::make_unique<FmlumeAudioProcessor>();
    restore (*p, blobFor (Category::Pad));
    p->setPlayConfigDetails (0, 2, 48000.0, 512);
    p->prepareToPlay (48000.0, 512);
    return p;
}
const double kSilent = 1.0e-6, kSounding = 1.0e-4;
} // namespace

// ================================================================================ host notification
FM_TEST ("hostnotify", "A preset load tells the host everything, in order, on the calling thread, and not while the model is locked")
{
    int expected = 0;
    const int target = busiestPreset (&expected);
    CHECK (target > 0 && expected >= 3);
    juce::String reference;
    {
        FmlumeAudioProcessor q;
        q.loadPresetIndex (target);
        reference = jsonOf (q);
    }
    FmlumeAudioProcessor p;
    Listener l;
    p.addListener (&l);
    // The host model of R-1: inside a notification the host waits for another of its threads that
    // is reading the plug-in state. If the plug-in still held its model lock here, that thread
    // could never finish.
    int waits = 0, finished = 0, wholeSound = 0;
    std::vector<std::future<juce::String>> pending;
    l.onEvent = [&] (const Event& e) {
        if (e.kind != Event::changed || waits >= 4) return;
        ++waits;
        auto f = std::async (std::launch::async, [&p] { return jsonOf (p); });
        if (f.wait_for (std::chrono::seconds (3)) == std::future_status::ready)
        {
            ++finished;
            if (f.get() == reference) ++wholeSound; // and what it reads is the new sound, complete
        }
        else pending.push_back (std::move (f)); // (would be a deadlock in a real host; here it ends when the load returns)
    };
    const auto caller = std::this_thread::get_id();
    CHECK (p.loadPresetIndex (target).isEmpty());
    pending.clear();
    l.onEvent = nullptr;
    CHECK (waits == 4);
    CHECK (finished == waits);
    CHECK (wholeSound == waits);
    CHECK (l.count (Event::changed) == expected);
    CHECK (l.count (Event::begin) == expected && l.count (Event::end) == expected);
    CHECK (l.wellFormed());
    bool sameThread = true, valuesMatch = true;
    for (auto& e : l.events)
    {
        sameThread = sameThread && e.thread == caller;
        if (e.kind == Event::changed) valuesMatch = valuesMatch && e.value == p.getParameters()[e.index]->getValue();
    }
    CHECK (sameThread);
    CHECK (valuesMatch);
    CHECK (jsonOf (p) == reference);
    p.removeListener (&l);
}

FM_TEST ("hostnotify", "Restoring a project state: the same, also from a thread without a message loop")
{
    const int target = busiestPreset();
    juce::MemoryBlock blob;
    juce::String reference;
    {
        FmlumeAudioProcessor q;
        q.loadPresetIndex (target);
        q.apvts.getParameter ("master.gainDb")->setValueNotifyingHost (0.25f); // session values travel with the state
        q.apvts.getParameter ("fx.bypassAll")->setValueNotifyingHost (1.0f);
        blob = stateOf (q);
        reference = jsonIn (blob);
    }
    for (int foreignThread = 0; foreignThread < 2; ++foreignThread)
    {
        FmlumeAudioProcessor p;
        Listener l;
        p.addListener (&l);
        int waits = 0, wholeSound = 0;
        std::vector<std::future<juce::String>> pending;
        l.onEvent = [&] (const Event& e) {
            if (e.kind != Event::changed || waits >= 3) return;
            ++waits;
            auto f = std::async (std::launch::async, [&p] { return jsonOf (p); });
            if (f.wait_for (std::chrono::seconds (3)) == std::future_status::ready) { if (f.get() == reference) ++wholeSound; }
            else pending.push_back (std::move (f));
        };
        if (foreignThread) { std::thread t ([&] { restore (p, blob); }); t.join(); }
        else restore (p, blob);
        pending.clear();
        l.onEvent = nullptr;
        // complete on return: nothing was left to a timer or an asynchronous call
        CHECK (jsonOf (p) == reference);
        CHECK (waits == 3 && wholeSound == 3);
        CHECK (l.count (Event::changed) >= 3);
        CHECK (l.wellFormed());
        CHECK (p.takeStateError().isEmpty());
        std::thread::id first = l.events.front().thread;
        bool oneThread = true;
        for (auto& e : l.events) oneThread = oneThread && e.thread == first;
        CHECK (oneThread);
        p.removeListener (&l);
    }
}

FM_TEST ("hostnotify", "Re-entry from a notification on the same thread reads the finished sound; a nested restore wins")
{
    const int target = busiestPreset();
    juce::String reference;
    {
        FmlumeAudioProcessor q;
        q.loadPresetIndex (target);
        reference = jsonOf (q);
    }
    {
        FmlumeAudioProcessor p;
        Listener l;
        p.addListener (&l);
        int reads = 0, whole = 0;
        l.onEvent = [&] (const Event&) { ++reads; if (jsonOf (p) == reference) ++whole; };
        p.loadPresetIndex (target);
        CHECK (reads > 0 && whole == reads); // 0.1.0: the first reads saw the new patch with the old macros
        p.removeListener (&l);
    }
    {
        const auto other = blobFor (Category::Bell, [] (Preset&, HostParams& h) { h.macro[0] = 0.9f; h.macro[5] = 0.1f; h.unison = 3; h.detune = 33.0f; });
        juce::String otherJson;
        {
            FmlumeAudioProcessor q;
            restore (q, other);
            otherJson = jsonOf (q);
        }
        FmlumeAudioProcessor p;
        Listener l;
        p.addListener (&l);
        bool nested = false;
        size_t outerEventsAtNest = 0;
        std::map<int, float> hostCopy; // a host that keeps the values it is told (as the VST3 wrapper does)
        l.onEvent = [&] (const Event& e) {
            if (e.kind == Event::changed) hostCopy[e.index] = e.value;
            if (e.kind == Event::changed && ! nested)
            {
                nested = true;
                outerEventsAtNest = l.events.size();
                restore (p, other); // the host restores a state from inside the notification
            }
        };
        p.loadPresetIndex (target);
        l.onEvent = nullptr;
        CHECK (nested);
        CHECK (jsonOf (p) == otherJson);   // the nested restore is what remains, whole
        CHECK (l.wellFormed());            // the gesture the outer load had begun is still ended
        for (auto& kv : hostCopy) CHECK (kv.second == p.getParameters()[kv.first]->getValue()); // no older value arrived after the newer state
        p.removeListener (&l);
    }
}

FM_TEST ("hostnotify", "A restore on another thread while a load is being announced: it finishes, it wins, and no stale value follows it")
{
    const int target = busiestPreset();
    const auto other = blobFor (Category::Bass, [] (Preset&, HostParams& h) { for (auto& m : h.macro) m = 0.05f; for (auto& q : h.quick) q = 0.95f; h.polyphony = 5; h.unison = 2; h.detune = 44.0f; h.spread = 7.0f; });
    juce::String otherJson;
    {
        FmlumeAudioProcessor q;
        restore (q, other);
        otherJson = jsonOf (q);
    }
    FmlumeAudioProcessor p;
    Listener l;
    p.addListener (&l);
    const auto loader = std::this_thread::get_id();
    bool started = false, finishedInTime = false;
    int loaderChangesAfter = 0;
    std::map<int, float> hostCopy;
    std::mutex copyMutex;
    std::future<void> pending;
    l.onEvent = [&] (const Event& e) {
        if (e.kind == Event::changed) { std::lock_guard<std::mutex> lock (copyMutex); hostCopy[e.index] = e.value; }
        if (e.kind != Event::changed || e.thread != loader) return;
        if (started) { ++loaderChangesAfter; return; }
        started = true;
        auto f = std::async (std::launch::async, [&] { restore (p, other); });
        finishedInTime = f.wait_for (std::chrono::seconds (3)) == std::future_status::ready;
        if (! finishedInTime) pending = std::move (f);
    };
    p.loadPresetIndex (target);
    if (pending.valid()) pending.wait();
    l.onEvent = nullptr;
    CHECK (started);
    CHECK (finishedInTime);             // no deadlock: the restore did not have to wait for the notifications
    CHECK (jsonOf (p) == otherJson);    // the restored state is what remains, not a mixture
    // The rest of the older load is still announced (review 1, M-4: nothing is dropped), with the values
    // the parameters have now - checked below: what the host heard last is what every parameter is.
    CHECK (loaderChangesAfter > 0);
    CHECK (l.wellFormed());
    for (auto& kv : hostCopy) CHECK (kv.second == p.getParameters()[kv.first]->getValue());
    p.removeListener (&l);
}

// Independent review 1, M-4. The state restored by the other thread has the very values the preset
// being announced has just set, so that restore changes no parameter and announces nothing. Before
// this fix the loader then dropped the rest of its own calls as "stale", and the host never heard of
// those parameters at all. The host's copy starts from the values before the load, so a parameter
// that was never announced shows as a difference.
FM_TEST ("hostnotify", "M-4: a restore with the same values on another thread while a load is being announced: the host still hears every changed parameter")
{
    const int target = busiestPreset();
    juce::MemoryBlock same; // the state of the sound the preset gives
    {
        FmlumeAudioProcessor q;
        q.loadPresetIndex (target);
        same = stateOf (q);
    }
    for (const bool reenter : { false, true }) // from another thread, and from inside the notification on the same thread
    {
        FmlumeAudioProcessor p;
        std::vector<float> hostCopy;
        for (auto* parameter : p.getParameters()) hostCopy.push_back (parameter->getValue());
        const auto before = hostCopy;
        Listener l;
        p.addListener (&l);
        std::mutex copyMutex;
        bool started = false, finishedInTime = true;
        std::future<void> pending;
        l.onEvent = [&] (const Event& e) {
            if (e.kind != Event::changed) return;
            { std::lock_guard<std::mutex> lock (copyMutex); hostCopy[(size_t) e.index] = e.value; }
            if (started) return;
            started = true;
            if (reenter) { restore (p, same); return; }
            auto f = std::async (std::launch::async, [&] { restore (p, same); });
            finishedInTime = f.wait_for (std::chrono::seconds (3)) == std::future_status::ready;
            if (! finishedInTime) pending = std::move (f);
        };
        p.loadPresetIndex (target);
        if (pending.valid()) pending.wait();
        l.onEvent = nullptr;
        CHECK (started);
        CHECK (finishedInTime);
        CHECK (l.wellFormed());
        int changed = 0, differing = 0;
        for (size_t i = 0; i < hostCopy.size(); ++i)
        {
            const float now = p.getParameters()[(int) i]->getValue();
            changed += std::abs (now - before[i]) > 1.0e-5f ? 1 : 0;
            differing += std::abs (now - hostCopy[i]) > 1.0e-5f ? 1 : 0;
        }
        CHECK (changed > 1);     // the load did change more than the one parameter announced before the restore
        CHECK (differing == 0);  // and the host knows every one of them
        p.removeListener (&l);
    }
}

FM_TEST ("hostnotify", "Ordinary edits reach the host at once; listeners can come and go, also from inside a notification")
{
    FmlumeAudioProcessor p;
    Listener a, b;
    p.addListener (&a);
    p.addListener (&b);
    p.addListener (&b); // twice is once
    auto* gain = p.apvts.getParameter ("master.gainDb");
    gain->beginChangeGesture();
    CHECK (a.events.size() == 1 && a.events[0].kind == Event::begin); // already there when the call returns
    gain->setValueNotifyingHost (0.3f);
    CHECK (a.events.size() == 2 && a.events[1].kind == Event::changed && a.events[1].value == 0.3f);
    gain->endChangeGesture();
    CHECK (a.events.size() == 3 && a.wellFormed());
    CHECK (b.events.size() == 3);
    p.setLatencySamples (p.getLatencySamples() + 1);
    CHECK (a.count (Event::other) == 1);

    // a listener removes itself and another one inside a notification
    a.onEvent = [&] (const Event&) { p.removeListener (&a); p.removeListener (&b); };
    gain->setValueNotifyingHost (0.6f);
    const size_t na = a.events.size(), nb = b.events.size();
    gain->setValueNotifyingHost (0.7f);
    CHECK (a.events.size() == na && b.events.size() == nb);

    // a removed listener hears nothing of a preset load either; one added later does
    Listener c;
    p.addListener (&c);
    p.loadPresetIndex (busiestPreset());
    CHECK (a.events.size() == na && b.events.size() == nb);
    CHECK (c.count (Event::changed) > 0 && c.wellFormed());
    // the processor is destroyed with `c` still registered (a wrapper that never removes itself)
}

FM_TEST ("hostnotify", "Loading presets, restoring states, saving states and audio at the same time: every state read is one whole sound")
{
    int n1 = 0;
    const int first = busiestPreset (&n1);
    const int second = busiestPreset (nullptr, first);
    FmlumeAudioProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    Listener l; // a host that just listens
    p.addListener (&l);
    p.loadPresetIndex (first);
    const auto blobA = stateOf (p);
    const juce::String a = jsonIn (blobA);
    p.loadPresetIndex (second);
    const juce::String b = jsonOf (p);
    const auto blobC = blobFor (Category::Lead, [] (Preset&, HostParams& h) { h.macro[1] = 0.2f; h.quick[2] = 0.8f; h.unison = 4; });
    restore (p, blobC);
    const juce::String c = jsonOf (p);
    CHECK (a != b && b != c && a != c);

    // What a host that keeps the values it is told ends up with (review 1, M-4): compared with the
    // parameters after the threads have stopped.
    std::vector<float> hostCopy;
    for (auto* parameter : p.getParameters()) hostCopy.push_back (parameter->getValue());
    std::mutex copyMutex;
    l.onEvent = [&] (const Event& e) {
        if (e.kind != Event::changed) return;
        std::lock_guard<std::mutex> lock (copyMutex);
        hostCopy[(size_t) e.index] = e.value;
    };

    std::atomic<bool> stop { false };
    std::atomic<int> reads { 0 }, mixed { 0 }, loads { 0 };
    std::thread loader ([&] { while (! stop.load()) { p.loadPresetIndex (first); p.loadPresetIndex (second); loads += 2; } });
    std::thread restorer ([&] { while (! stop.load()) { restore (p, blobC); restore (p, blobA); std::this_thread::yield(); } });
    std::thread reader ([&] {
        while (! stop.load())
        {
            const juce::String s = jsonOf (p);
            ++reads;
            if (s != a && s != b && s != c) ++mixed;
        }
    });
    std::thread audio ([&] {
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        int i = 0;
        while (! stop.load())
        {
            buffer.clear();
            midi.clear();
            if (++i % 40 == 1) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 3);
            if (i % 40 == 20) midi.addEvent (juce::MidiMessage::noteOff (1, 60), 3);
            p.processBlock (buffer, midi);
        }
    });
    std::this_thread::sleep_for (std::chrono::milliseconds (1200));
    stop = true;
    loader.join(); restorer.join(); reader.join(); audio.join();
    CHECK (reads.load() > 20 && loads.load() > 20);
    CHECK (mixed.load() == 0);
    const juce::String last = jsonOf (p);
    CHECK (last == a || last == b || last == c);
    l.onEvent = nullptr;
    int differing = 0;
    for (size_t i = 0; i < hostCopy.size(); ++i)
        differing += std::abs (p.getParameters()[(int) i]->getValue() - hostCopy[i]) > 1.0e-5f ? 1 : 0;
    CHECK (differing == 0);     // the host's copy is the sound that remains, parameter by parameter
    CHECK (l.wellFormed());
    p.removeListener (&l);
}

// ================================================================================ state
namespace
{
// Comparing the state written again after restoring a fixture with that fixture (D-066). It must be
// the fixture, byte for byte, except for two known differences, each put back to the fixture's
// text at its one place and nowhere else:
//  - preset.pluginVersion: presetForSave stamps the running version, so a 0.1.0 state written again
//    by a later version says that version. The written value must be FMLUME_VERSION_STRING.
//  - host.gainDb, on x86_64 only: Master Gain's default (0 dB) goes through the skewed
//    NormalisableRange (setSkewForCentre), whose float pow rounds differently on arm64 and x86_64.
//    The fixtures were written on arm64 (-1.43051147e-06 dB); x86_64 writes 0. On arm64 the text
//    must be identical.
// After that, the JSON and the whole blob must be identical: every other value, the structure, the
// metadata and anything appended stay strict. The product's behaviour is not changed by this.
constexpr double kGainDbRounding = 1.5e-6; // the difference seen on x86_64: 1.43051147e-06 dB
#if defined (__x86_64__) || defined (_M_X64)
constexpr double kRestoredGainDbTolerance = kGainDbRounding;
#else
constexpr double kRestoredGainDbTolerance = 0.0;
#endif

juce::MemoryBlock blobOf (const juce::ValueTree& tree)
{
    juce::MemoryBlock data;
    juce::MemoryOutputStream out (data, false);
    tree.writeToStream (out);
    return data;
}

// The text of the one value after `key` (up to the next ',' or '}'). False unless `key` is there exactly once.
bool singleValue (const juce::String& json, const juce::String& key, int& start, int& end)
{
    start = json.indexOf (key);
    if (start < 0 || json.indexOf (start + 1, key) >= 0) return false;
    start += key.length();
    end = start;
    while (end < json.length() && json[end] != ',' && json[end] != '}') ++end;
    return end > start && end < json.length();
}

bool parseFinite (const juce::String& text, double& value)
{
    const std::string s = text.toStdString();
    if (s.find_first_not_of ("-+.0123456789eE") != std::string::npos) return false; // a JSON number, nothing else
    char* stop = nullptr;
    value = std::strtod (s.c_str(), &stop);
    return ! s.empty() && stop == s.c_str() + s.size() && std::isfinite (value);
}

// Empty when `written` is `fixture` apart from the two known differences; otherwise the reason.
std::string restoredStateDifference (const juce::MemoryBlock& written, const juce::MemoryBlock& fixture, double gainDbTolerance)
{
    if (written.isEmpty() || fixture.isEmpty()) return "empty";
    const auto w = juce::ValueTree::readFromData (written.getData(), written.getSize());
    const auto f = juce::ValueTree::readFromData (fixture.getData(), fixture.getSize());
    if (! w.isValid() || ! f.isValid()) return "not a state";
    if (blobOf (w) != written || blobOf (f) != fixture) return "does not read back to the same bytes (damaged, or extra data)";
    juce::String wj = w.getProperty ("json").toString();
    const juce::String fj = f.getProperty ("json").toString();
    int ws = 0, we = 0, fs = 0, fe = 0;

    if (! singleValue (wj, "\"pluginVersion\":", ws, we) || ! singleValue (fj, "\"pluginVersion\":", fs, fe))
        return "pluginVersion is not there exactly once";
    if (wj.substring (ws, we) != juce::String ("\"") + FMLUME_VERSION_STRING + "\"")
        return "pluginVersion is " + wj.substring (ws, we).toStdString() + ", not the running version";
    wj = wj.replaceSection (ws, we - ws, fj.substring (fs, fe));

    if (! singleValue (wj, "\"host\":{\"gainDb\":", ws, we) || ! singleValue (fj, "\"host\":{\"gainDb\":", fs, fe))
        return "host.gainDb is not there exactly once";
    const auto writtenGain = wj.substring (ws, we), fixtureGain = fj.substring (fs, fe);
    if (writtenGain != fixtureGain)
    {
        double a = 0, b = 0;
        if (! (gainDbTolerance > 0)) return "host.gainDb is " + writtenGain.toStdString() + ", not " + fixtureGain.toStdString();
        if (! parseFinite (writtenGain, a) || ! parseFinite (fixtureGain, b) || std::abs (a - b) > gainDbTolerance)
            return "host.gainDb is " + writtenGain.toStdString() + ", outside the allowed rounding of " + fixtureGain.toStdString();
        wj = wj.replaceSection (ws, we - ws, fixtureGain);
    }

    if (wj != fj) return "the JSON differs elsewhere";
    auto normalised = w.createCopy();
    normalised.setProperty ("json", wj, nullptr);
    if (blobOf (normalised) != fixture) return "the state differs outside the JSON";
    return {};
}
} // namespace

FM_TEST ("state", "States written by the 0.1.0 source restore to exactly the same state")
{
    const juce::File dir = juce::File (FMLUME_SOURCE_DIR).getChildFile ("tests/Fixtures/state-0.1.0");
    const auto fixtures = dir.findChildFiles (juce::File::findFiles, false, "*.bin");
    CHECK (fixtures.size() >= 8);
    for (const auto& f : fixtures)
    {
        juce::MemoryBlock blob;
        CHECK (f.loadFileAsData (blob));
        FmlumeAudioProcessor p;
        Listener l;
        p.addListener (&l);
        restore (p, blob);
        CHECK (p.takeStateError().isEmpty());
        // byte for byte, apart from the version stamp and, on x86_64, Master Gain's rounding (D-066)
        const auto difference = restoredStateDifference (stateOf (p), blob, kRestoredGainDbTolerance);
        fmtest::report (difference.empty(), "restoredStateDifference (stateOf (p), blob) is empty", __FILE__, __LINE__,
                        (f.getFileName() + ": ").toStdString() + difference);
        CHECK (! p.isPresetDirty());
        CHECK (l.wellFormed());
        p.removeListener (&l);
    }
}

FM_TEST ("state", "D-066: the restored-state comparison lets through only the version stamp and Master Gain's rounding")
{
    juce::MemoryBlock fixture;
    CHECK (juce::File (FMLUME_SOURCE_DIR).getChildFile ("tests/Fixtures/state-0.1.0/preset-000.bin").loadFileAsData (fixture));
    const juce::String json = jsonIn (fixture);
    CHECK (blobFromJson (json) == fixture); // the controls below are made the same way as the real states
    const juce::String gain = "\"host\":{\"gainDb\":-1.43051147e-06,";
    const juce::String version = "\"pluginVersion\":\"0.1.0\"";
    CHECK (json.indexOf (gain) > 0 && json.indexOf (version) > 0);
    const juce::String stamped = json.replace (version, juce::String ("\"pluginVersion\":\"") + FMLUME_VERSION_STRING + "\"");
    const auto withGain = [&] (const juce::String& text) { return stamped.replace (gain, "\"host\":{\"gainDb\":" + text + ","); };
    const auto accepted = [&] (const juce::MemoryBlock& b, double tolerance) { return restoredStateDifference (b, fixture, tolerance).empty(); };
    const double x86 = kGainDbRounding, strict = 0.0;

    // what must pass: the version stamp alone, and the rounding seen on x86_64 when it is allowed
    CHECK (accepted (blobFromJson (stamped), strict));
    CHECK (accepted (blobFromJson (stamped), x86));
    CHECK (accepted (blobFromJson (withGain ("0")), x86));
    CHECK (! accepted (blobFromJson (withGain ("0")), strict)); // arm64 stays exact
    if (juce::String (FMLUME_VERSION_STRING) != "0.1.0")
    {
        CHECK (! accepted (fixture, strict)); // the version must be the running one
        CHECK (! accepted (fixture, x86));
    }

    // Master Gain beyond the rounding
    for (const char* text : { "1e-06", "-3e-06", "0.001", "-0.1", "6", "-60", "\"0\"", "nan", "inf", "0x0", "" })
        CHECK (! accepted (blobFromJson (withGain (text)), x86));
    // another parameter, alone and together with the allowed rounding
    const juce::String pan = "\"pan\":";
    CHECK (stamped.indexOf (pan) > 0);
    const juce::String panAt = stamped.substring (stamped.indexOf (pan), stamped.indexOf (pan) + pan.length() + 1);
    const auto otherChanged = [&] (const juce::String& s) { return s.replaceFirstOccurrenceOf (panAt, pan + (panAt.getLastCharacter() == '1' ? "2" : "1")); };
    CHECK (! accepted (blobFromJson (otherChanged (stamped)), x86));
    CHECK (! accepted (blobFromJson (otherChanged (withGain ("0"))), x86));
    CHECK (! accepted (blobFromJson (stamped.replaceFirstOccurrenceOf ("\"ratio\":1", "\"ratio\":1.0001")), x86));
    CHECK (! accepted (blobFromJson (stamped.replace ("\"displayName\":\"", "\"displayName\":\"x")), x86));
    // a different version, Master Gain missing or there twice, broken JSON, another type
    CHECK (! accepted (blobFromJson (json.replace (version, "\"pluginVersion\":\"9.9.9\"")), x86));
    CHECK (! accepted (blobFromJson (stamped.replace (gain, "\"host\":{")), x86));
    CHECK (! accepted (blobFromJson (stamped.replace (gain, gain + "\"gainDb\":-1.43051147e-06,")), x86));
    CHECK (! accepted (blobFromJson (stamped.dropLastCharacters (1)), x86));
    CHECK (! accepted (blobFromJson (stamped, "OTHER_STATE"), x86));
    // the blob: cut short, damaged, something appended, an extra property, empty
    const auto good = blobFromJson (withGain ("0"));
    juce::MemoryBlock cut (good.getData(), good.getSize() - 8), damaged (good), appended (good), empty;
    static_cast<char*> (damaged.getData())[3] ^= 0x20;
    appended.append ("\0\0x", 3);
    CHECK (! accepted (cut, x86));
    CHECK (! accepted (damaged, x86));
    CHECK (! accepted (appended, x86));
    CHECK (! accepted (empty, x86));
    auto extra = juce::ValueTree::readFromData (good.getData(), good.getSize()).createCopy();
    extra.setProperty ("extra", 1, nullptr);
    CHECK (! accepted (blobOf (extra), x86));
}

FM_TEST ("state", "LEGACY-009 / 016: a damaged state changes nothing, tells the host nothing, and the reason reaches the editor")
{
    FmlumeAudioProcessor p;
    p.loadPresetIndex (busiestPreset());
    const auto before = stateOf (p);
    const juce::String good = jsonIn (before);
    Listener l;
    p.addListener (&l);
    const auto hostAt = good.lastIndexOf ("\"host\":");
    CHECK (hostAt > 0);
    const auto damage = [&] (const juce::String& from, const juce::String& to) {
        const juce::String host = good.substring (hostAt);
        CHECK (host.contains (from));
        return good.substring (0, hostAt) + host.replaceFirstOccurrenceOf (from, to);
    };
    const juce::String macros = good.substring (hostAt).fromFirstOccurrenceOf ("\"macros\":[", false, false).upToFirstOccurrenceOf (",", false, false);
    std::vector<juce::MemoryBlock> bad {
        blobFromJson (damage ("\"macros\":[" + macros + ",", "\"macros\":[\"" + macros + "\",")),
        blobFromJson (damage ("\"macros\":[" + macros + ",", "\"macros\":[null,")),
        blobFromJson (damage ("\"macros\":[" + macros + ",", "\"macros\":[true,")),
        blobFromJson (damage ("\"quick\":[", "\"quick\":[\"x\",")),
        blobFromJson (damage ("\"quick\":[", "\"quick\":[{},")),
        blobFromJson (good.replace ("\"fmlumeState\":1", "\"fmlumeState\":2")),
        blobFromJson (good.dropLastCharacters (20)),
        blobFromJson ("{}"),
        blobFromJson (good, "SOMETHING_ELSE"),
        juce::MemoryBlock ("not a value tree at all", 23),
    };
    for (auto& blob : bad)
    {
        restore (p, blob);
        CHECK (stateOf (p) == before);
        CHECK (l.events.empty());
        CHECK (p.takeStateError().isNotEmpty());
        CHECK (p.takeStateError().isEmpty()); // read once
    }
    p.setStateInformation (nullptr, 0);
    p.setStateInformation (before.getData(), 0);
    CHECK (stateOf (p) == before);
    // refusals from several threads while the editor polls for the reason (the text is copied under the lock)
    std::atomic<bool> stop { false };
    std::thread poll ([&] { while (! stop.load()) { p.takeStateError(); p.takeStateNotice(); p.withModel ([] (PatchController& pc) { pc.setParam (pc::level, 0.5f); return pc.lastError(); }); } });
    std::thread t1 ([&] { for (int i = 0; i < 200; ++i) restore (p, bad[(size_t) i % bad.size()]); });
    std::thread t2 ([&] { for (int i = 0; i < 200; ++i) restore (p, bad[(size_t) (i + 3) % bad.size()]); });
    t1.join(); t2.join();
    stop = true;
    poll.join();
    p.removeListener (&l);
}

FM_TEST ("state", "Saving a preset while another thread restores a project: the restored sound keeps its own name and edited mark")
{
    TempDir t ("save-race");
    FmlumeAudioProcessor p;
    p.presetManager().setUserDirectory (t.path);
    const auto other = blobFor (Category::Bell, [] (Preset& pr, HostParams& h) { pr.meta.displayName = "From The Project"; h.macro[3] = 0.77f; });
    juce::String otherJson;
    {
        FmlumeAudioProcessor q;
        restore (q, other);
        otherJson = jsonOf (q);
    }
    // the project state arrives when the preset file is written but has not got its name yet
    bool restored = false;
    files::fileFaults().beforePublish = [&] (const std::string& target) {
        if (restored || target.find ("Racing.fmlume") == std::string::npos) return;
        restored = true;
        std::thread host ([&] { restore (p, other); });
        host.join();
    };
    auto outcome = PresetManager::SaveOutcome::failed;
    CHECK (p.savePreset ("Racing", nullptr, &outcome).isEmpty());
    files::fileFaults().reset();
    CHECK (restored);
    CHECK (outcome == PresetManager::SaveOutcome::saved);
    CHECK (t.file ("Racing.fmlume").existsAsFile());                 // the save itself happened
    CHECK (jsonOf (p) == otherJson);                                 // ... and the current sound is the project's, untouched:
    CHECK (p.withModel ([] (PatchController& pc) { return pc.preset().meta.displayName; }) == "From The Project");

    // without a race the saved preset becomes the current one
    CHECK (p.savePreset ("Calm", nullptr, &outcome).isEmpty());
    CHECK (p.withModel ([] (PatchController& pc) { return pc.preset().meta.displayName; }) == "Calm");
    CHECK (! p.isPresetDirty());
    // a second save under that name needs the user's agreement to exactly that file
    p.withModel ([] (PatchController& pc) { return pc.setParam (pc::level, 0.4f); });
    CHECK (p.savePreset ("Calm", nullptr, &outcome).isNotEmpty());
    CHECK (outcome == PresetManager::SaveOutcome::exists);
    CHECK (p.isPresetDirty());
    const auto asked = p.presetManager().saveTarget ("Calm");
    PresetManager elsewhere; // another instance saves over it while the question is open
    elsewhere.setUserDirectory (t.path);
    CHECK (elsewhere.saveUser (makeCategoryPreset (Category::SFX), "Calm", true));
    CHECK (p.savePreset ("Calm", &asked.stamp, &outcome).isNotEmpty());
    CHECK (outcome == PresetManager::SaveOutcome::changed);
    CHECK (p.isPresetDirty());
    const auto askedAgain = p.presetManager().saveTarget ("Calm");
    CHECK (p.savePreset ("Calm", &askedAgain.stamp, &outcome).isEmpty());
    CHECK (! p.isPresetDirty());
    // import: a preset of its own, nothing replaced, and it becomes the current sound
    juce::String name;
    CHECK (p.importPreset (t.file ("Calm.fmlume"), &name).isEmpty());
    CHECK (name == "Calm 2");
    CHECK (t.file ("Calm 2.fmlume").existsAsFile());
    CHECK (p.withModel ([] (PatchController& pc) { return pc.preset().meta.displayName; }) == "Calm 2");
}

FM_TEST ("state", "A host value that is not finite does not get into the engine or make the project unsaveable")
{
    auto p = sustaining();
    for (const char* id : { "macro.1", "fx.quick.space", "master.gainDb", "master.detune", "master.pan", "master.spread" })
    {
        p->apvts.getParameter (id)->setValueNotifyingHost (std::numeric_limits<float>::quiet_NaN());
        const HostParams h = p->currentHostParams();
        CHECK (std::isfinite (h.gainDb) && std::isfinite (h.pan) && std::isfinite (h.detune) && std::isfinite (h.spread));
        for (float m : h.macro) CHECK (std::isfinite (m));
        for (float q : h.quick) CHECK (std::isfinite (q));
        const auto state = stateOf (*p);
        CHECK (state.getSize() > 0); // 0.1.0 wrote nothing at all: the project lost its sound
        FmlumeAudioProcessor q;
        restore (q, state);
        CHECK (q.takeStateError().isEmpty());
    }
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    std::vector<float> out;
    const double level = run (*p, 1.0, &midi, 512, &out);
    bool finite = true;
    for (float v : out) finite = finite && std::isfinite (v);
    CHECK (finite);
    CHECK (level > kSounding); // (0.1.0: silence for good, the smoothers had become NaN)
}

// ================================================================================ parameters as text
FM_TEST ("params", "LEGACY-004: text that is not a number leaves a parameter exactly where it is; numbers work as before")
{
    FmlumeAudioProcessor p;
    const char* const invalid[] = { "", " ", "abc", "12abc34", "12abc", "nan", "NaN", "inf", "-inf", "1e999", "1,5", "0x10", "--3", "5 5", "50 Hz" };
    for (auto* raw : p.getParameters())
    {
        auto* q = dynamic_cast<juce::RangedAudioParameter*> (raw);
        if (q == nullptr || dynamic_cast<juce::AudioParameterBool*> (q) != nullptr || dynamic_cast<juce::AudioParameterChoice*> (q) != nullptr) continue;
        for (float at : { 0.0f, 0.3141f, 0.62f, 1.0f })
        {
            q->setValueNotifyingHost (at);
            const float current = q->getValue();
            for (const char* text : invalid)
            {
                const float got = q->getValueForText (text);
                if (got != current) std::printf ("    %s: \"%s\" -> %f (is %f)\n", q->getParameterID().toRawUTF8(), text, got, current);
                CHECK (got == current); // bit for bit: a host that writes this back changes nothing
            }
            // its own text, with and without the unit, is itself
            const juce::String shown = q->getText (current, 32);
            CHECK (std::abs (q->getValueForText (shown) - current) < 0.02f);
            if (q->getLabel().isNotEmpty()) CHECK (std::abs (q->getValueForText (shown + " " + q->getLabel()) - current) < 0.02f);
        }
    }
    const auto norm = [&p] (const char* id, const char* text) { return p.apvts.getParameter (id)->getValueForText (text); };
    const auto plain = [&p] (const char* id, const char* text) { auto* q = p.apvts.getParameter (id); return q->convertFrom0to1 (q->getValueForText (text)); };
    CHECK_NEAR (plain ("master.gainDb", "-6"), -6.0, 1e-4);
    CHECK_NEAR (plain ("master.gainDb", "-6 dB"), -6.0, 1e-4);
    CHECK_NEAR (plain ("master.gainDb", " +3.5db "), 3.5, 1e-4);
    CHECK_NEAR (plain ("master.gainDb", "999"), 12.0, 1e-4);   // beyond the range: the end of the range, as before
    CHECK_NEAR (plain ("master.gainDb", "-999"), -60.0, 1e-4);
    CHECK_NEAR (norm ("macro.1", "50"), 0.5, 1e-6);            // shown in percent
    CHECK_NEAR (norm ("macro.1", "50 %"), 0.5, 1e-6);
    CHECK_NEAR (norm ("macro.1", "12.5%"), 0.125, 1e-6);
    CHECK_NEAR (norm ("macro.1", "150"), 1.0, 1e-6);
    CHECK_NEAR (norm ("macro.1", "-6"), 0.0, 1e-6);
    CHECK_NEAR (norm ("fx.quick.echo", "1e1"), 0.1, 1e-6);
    CHECK_NEAR (plain ("master.polyphony", "12"), 12.0, 1e-4);
    CHECK_NEAR (plain ("master.polyphony", "12.9"), 12.0, 1e-4); // decimals are cut, as before
    CHECK_NEAR (plain ("master.polyphony", "0"), 1.0, 1e-4);
    CHECK_NEAR (plain ("master.polyphony", "99"), 32.0, 1e-4);
    CHECK_NEAR (plain ("master.unison", "3"), 3.0, 1e-4);
    CHECK_NEAR (plain ("master.detune", "25 ct"), 25.0, 1e-4);
    CHECK_NEAR (plain ("master.spread", "40 %"), 40.0, 1e-4);
    CHECK_NEAR (plain ("master.pan", "-0.5"), -0.5, 1e-4);
}

FM_TEST ("numberinput", "Every value box of the editor: invalid text changes nothing and tells nobody; the shown text reads back as the value")
{
    FmlumeAudioProcessor p;
    p.prepareToPlay (48000.0, 512);
    Listener l;
    p.addListener (&l);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    CHECK (editor != nullptr);
    std::vector<ui::ValueSlider*> sliders;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c) {
        if (auto* s = dynamic_cast<ui::ValueSlider*> (&c)) sliders.push_back (s);
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*> (&c))
            for (int i = 0; i < tabs->getNumTabs(); ++i)
                if (auto* content = tabs->getTabContentComponent (i)) if (content->getParentComponent() == nullptr) walk (*content);
        for (auto* child : c.getChildren()) walk (*child);
    };
    walk (*editor);
    CHECK (sliders.size() > 30);
    const uint32_t versionBefore = p.getModelVersion();
    const auto stateBefore = stateOf (p);
    int boxes = 0, roundTrips = 0;
    for (auto* s : sliders)
    {
        if (s->getTextBoxPosition() == juce::Slider::NoTextBox) continue;
        ++boxes;
        const double current = s->getValue();
        for (const char* text : { "", "abc", "12abc34", "nan", "inf", "1e999", "1,5", "5 parsecs", "--1" })
        {
            const double got = s->getValueFromText (text);
            if (got != current) std::printf ("    slider \"%s\": \"%s\" -> %f (is %f)\n", s->getTooltip().toRawUTF8(), text, got, current);
            CHECK (got == current); // JUCE then sees "no change": no setValue, no gesture, no notification
        }
        // what the box shows is accepted and means the value it shows
        const juce::String shown = s->getTextFromValue (current);
        const double back = s->getValueFromText (shown);
        const double span = s->getMaximum() - s->getMinimum();
        if (std::abs (back - current) <= 0.02 * span + 1.0e-9) ++roundTrips;
        else std::printf ("    slider \"%s\": shows \"%s\", reads %f (is %f)\n", s->getTooltip().toRawUTF8(), shown.toRawUTF8(), back, current);
    }
    CHECK (boxes > 30);
    CHECK (roundTrips == boxes);
    CHECK (l.events.empty());
    CHECK (p.getModelVersion() == versionBefore);
    CHECK (stateOf (p) == stateBefore);
    editor.reset();
    p.removeListener (&l);
}

// Kit stage 6E-3 (SDK 0.7.0): a disabled value control does nothing. Before, a double-click opened its text box, Option-click
// set the default and a right-click opened the menu, although JUCE's own slider ignores a disabled one. In FMLUME: the depth
// of the connection while none is selected (Advanced > Operators) and the amount of the empty macro mapping row
// (Advanced > Modulation). Kit stage 6F-4.
FM_TEST ("uikit", "A disabled value control: double-click, Option-click and right-click change nothing, open nothing and tell nobody")
{
    FmlumeAudioProcessor p;
    p.prepareToPlay (48000.0, 512);
    Listener l;
    p.addListener (&l);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<FmlumeAudioProcessorEditor*> (editor.get());
    CHECK (ed != nullptr);
    if (ed == nullptr) return;
    // show every page once: a page refreshes its rows (and disables the empty ones) when it is shown. The refresh comes from the
    // editor's timer, so one short wait is not always enough on a busy machine (a CI run saw no disabled mapping row): the
    // pages are shown again, each for longer, until the rows this test is about are disabled (Kit stage 6H-1)
    double wait = 0.1;
    const auto pump = [&wait] { fmtest::os::runMessageLoopFor ((int) (wait * 1000.0)); };
    ed->getHeader().viewSwitch.button (1).triggerClick();
    pump();
    std::vector<ui::ValueSlider*> sliders;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c) {
        if (auto* s = dynamic_cast<ui::ValueSlider*> (&c)) sliders.push_back (s);
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*> (&c))
            for (int i = 0; i < tabs->getNumTabs(); ++i)
            {
                tabs->setCurrentTabIndex (i);
                pump();
            }
        for (auto* child : c.getChildren()) walk (*child);
    };
    std::function<void (juce::Component&)> gather = [&] (juce::Component& c) {
        if (auto* s = dynamic_cast<ui::ValueSlider*> (&c)) sliders.push_back (s);
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*> (&c))
            for (int i = 0; i < tabs->getNumTabs(); ++i)
                if (auto* content = tabs->getTabContentComponent (i)) if (content->getParentComponent() == nullptr) gather (*content);
        for (auto* child : c.getChildren()) gather (*child);
    };
    const auto rowsAreDisabled = [&sliders] {
        bool depthKnob = false, amountRow = false;
        for (auto* s : sliders)
            if (! s->isEnabled())
            {
                depthKnob = depthKnob || dynamic_cast<ui::ModelKnob*> (s->getParentComponent()) != nullptr;
                amountRow = amountRow || dynamic_cast<ui::BoundSlider*> (s->getParentComponent()) != nullptr;
            }
        return depthKnob && amountRow;
    };
    // Filter & Mod has three pages (Sources, Matrix, Macros; D-081): each is shown once, so its controls are refreshed
    const auto showModPages = [&] {
        auto& adv = ed->getAdvanced();
        adv.tabs.setCurrentTabIndex (ui::AdvancedPage::filterModTab);
        pump();
        for (int i = ui::ModulationTab::kNumPages; --i >= 0;) { adv.modulationTab().showPage (i); pump(); }
    };
    for (int attempt = 0; attempt < 6; ++attempt, wait *= 2.0)
    {
        sliders.clear();
        showModPages();
        walk (*editor);
        sliders.clear();
        gather (*editor);
        if (rowsAreDisabled()) break;
    }
    const auto event = [] (juce::Slider& s, juce::ModifierKeys mods, int clicks) {
        const auto at = s.getLocalBounds().toFloat().getCentre();
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, mods, juce::MouseInputSource::defaultPressure,
                                 juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                 juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &s, &s, now, at, now, clicks, false);
    };
    const auto editing = [] (juce::Slider& s) {
        for (auto* c : s.getChildren())
            if (auto* box = dynamic_cast<juce::Label*> (c); box != nullptr && box->getCurrentTextEditor() != nullptr) return true;
        return false;
    };
    using MK = juce::ModifierKeys;
    const uint32_t versionBefore = p.getModelVersion();
    const auto stateBefore = stateOf (p);
    int disabled = 0, depth = 0, amount = 0;
    for (auto* s : sliders)
    {
        if (s->isEnabled()) continue;
        ++disabled;
        if (dynamic_cast<ui::ModelKnob*> (s->getParentComponent()) != nullptr) ++depth;   // a model knob without a parameter
        if (dynamic_cast<ui::BoundSlider*> (s->getParentComponent()) != nullptr) ++amount; // a mapping row without a mapping
        const double value = s->getValue();
        s->mouseDown (event (*s, MK (MK::leftButtonModifier | MK::altModifier), 1)); // Option-click: the default value
        s->mouseUp (event (*s, MK (MK::altModifier), 1));
        s->mouseDown (event (*s, MK (MK::leftButtonModifier), 1));                  // double-click: the text box
        s->mouseUp (event (*s, {}, 1));
        s->mouseDown (event (*s, MK (MK::leftButtonModifier), 2));
        s->mouseDoubleClick (event (*s, MK (MK::leftButtonModifier), 2));
        s->mouseUp (event (*s, {}, 2));
        CHECK (! editing (*s));
        s->hideTextBox (true);
        s->mouseDown (event (*s, MK (MK::rightButtonModifier), 1));                  // right-click: the menu
        s->mouseUp (event (*s, {}, 1));
        CHECK (! juce::PopupMenu::dismissAllActiveMenus());
        CHECK (s->getValue() == value);
    }
    std::printf ("    disabled value controls: %d (connection depth %d, macro amount %d)\n", disabled, depth, amount);
    CHECK (depth >= 1 && amount >= 1);
    CHECK (l.events.empty());
    CHECK (p.getModelVersion() == versionBefore);
    CHECK (stateOf (p) == stateBefore);
    CHECK (! p.isPresetDirty());
    editor.reset();
    p.removeListener (&l);
}

// ================================================================================ on-screen keys
FM_TEST ("uikeys", "A click shorter than one audio block does not leave the note sounding")
{
    for (int block : { 64, 512, 4096 })
    {
        auto p = sustaining();
        p->prepareToPlay (48000.0, block);
        run (*p, 0.1, nullptr, block);
        p->uiNote (60, 0.8f, true);
        p->uiNote (60, 0.0f, false); // both are waiting when the next block starts
        CHECK (run (*p, 14.0, nullptr, block) < kSilent);
    }
    // a held key sustains and ends when it is released
    auto p = sustaining();
    p->uiNote (60, 0.8f, true);
    CHECK (run (*p, 2.0) > kSounding);
    p->uiNote (60, 0.0f, false);
    CHECK (run (*p, 14.0) < kSilent);
}

FM_TEST ("uikeys", "Keys pressed while the audio is stopped are not played late; a release is never lost, also when the queue overflows")
{
    {
        auto p = sustaining();
        run (*p, 0.1);
        p->uiNote (62, 0.8f, true);                        // the device is stopped ...
        std::this_thread::sleep_for (std::chrono::milliseconds ((int) FmlumeAudioProcessor::kStaleUiNoteMs + 150));
        std::vector<float> out;
        run (*p, 1.0, nullptr, 512, &out);                 // ... and comes back
        float peak = 0.0f;
        for (float v : out) peak = juce::jmax (peak, std::abs (v));
        CHECK (peak == 0.0f);
        p->uiNote (62, 0.0f, false);
        CHECK (run (*p, 0.5) < kSilent);
    }
    {
        auto p = sustaining();
        p->uiNote (64, 0.8f, true);
        CHECK (run (*p, 1.0) > kSounding);
        p->uiNote (64, 0.0f, false);                       // released while the device is stopped
        std::this_thread::sleep_for (std::chrono::milliseconds ((int) FmlumeAudioProcessor::kStaleUiNoteMs + 150));
        CHECK (run (*p, 14.0) < kSilent);                  // an old note-off still ends its note
    }
    {
        auto p = sustaining();
        p->uiNote (60, 0.8f, true);
        p->uiNote (67, 0.8f, true);
        CHECK (run (*p, 1.0) > kSounding);
        // the audio stops; the user keeps clicking until the queue is full, then lets go of both keys
        for (int i = 0; i < 400; ++i) { p->uiNote (70 + i % 12, 0.5f, true); p->uiNote (70 + i % 12, 0.0f, false); }
        p->uiNote (60, 0.0f, false);                       // lost: the queue is full
        p->uiNote (67, 0.0f, false);
        CHECK (run (*p, 16.0) < kSilent);
        // and the keyboard works again afterwards
        p->uiNote (60, 0.8f, true);
        CHECK (run (*p, 1.0) > kSounding);
        p->uiNote (60, 0.0f, false);
        CHECK (run (*p, 14.0) < kSilent);
    }
    {
        // the audition button: its automatic release survives an overflow as well
        auto p = sustaining();
        p->auditionChord();
        CHECK (run (*p, 0.5) > kSounding);
        CHECK (run (*p, 16.0) < kSilent);
        for (int i = 0; i < 200; ++i) p->auditionChord();
        CHECK (run (*p, 16.0) < kSilent);
    }
}

FM_TEST ("uikeys", "On-screen key releases without their key press do not end a note held on an external keyboard")
{
    const auto externalOn = [] (int note) { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0); return m; };
    const auto external = [] (const juce::MidiMessage& msg) { juce::MidiBuffer m; m.addEvent (msg, 0); return m; };
    {
        auto p = sustaining();
        auto on = externalOn (60);
        CHECK (run (*p, 0.5, &on) > kSounding);
        p->uiNote (60, 0.0f, false);                       // a release whose press was never handed on
        CHECK (run (*p, 14.0) > kSounding); // (longer than the release: a released note would be gone)
        // the press was too old to be played; its release must not end the external note either
        p->uiNote (60, 0.8f, true);
        std::this_thread::sleep_for (std::chrono::milliseconds ((int) FmlumeAudioProcessor::kStaleUiNoteMs + 150));
        p->uiNote (60, 0.0f, false);
        CHECK (run (*p, 14.0) > kSounding); // (longer than the release: a released note would be gone)
        auto off = external (juce::MidiMessage::noteOff (1, 60));
        CHECK (run (*p, 14.0, &off) < kSilent);
    }
    {
        // All Notes Off, and a restart of the audio device, end the on-screen notes: later releases are strays
        for (int how = 0; how < 3; ++how)
        {
            auto p = sustaining();
            p->uiNote (60, 0.8f, true);
            CHECK (run (*p, 0.5) > kSounding);
            if (how == 0) { auto m = external (juce::MidiMessage::allNotesOff (1)); run (*p, 0.1, &m); }
            if (how == 1) { auto m = external (juce::MidiMessage::allSoundOff (1)); run (*p, 0.1, &m); }
            if (how == 2) p->prepareToPlay (48000.0, 512);
            auto on = externalOn (60);
            CHECK (run (*p, 0.5, &on) > kSounding);
            p->uiNote (60, 0.0f, false);                   // the mouse button comes up now
            CHECK (run (*p, 14.0) > kSounding); // (longer than the release: a released note would be gone)
        }
    }
    {
        // bypass: the engine is silenced when processing resumes, and so is the bookkeeping
        auto p = sustaining();
        p->uiNote (60, 0.8f, true);
        CHECK (run (*p, 0.5) > kSounding);
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        p->processBlockBypassed (buffer, midi);
        auto on = externalOn (60);
        CHECK (run (*p, 0.5, &on) > kSounding);
        p->uiNote (60, 0.0f, false);
        CHECK (run (*p, 14.0) > kSounding); // (longer than the release: a released note would be gone)
    }
}

FM_TEST ("uikeys", "MIDI notes light the on-screen keys (chords, repeats, channels, All Notes Off), are not played twice, and leave no key lit")
{
    // The editor shows the received notes from its timer; the tests call the same show() instead of a message loop.
    auto p = sustaining();
    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    auto* ed = dynamic_cast<FmlumeAudioProcessorEditor*> (editor.get());
    CHECK (ed != nullptr);
    if (ed == nullptr) return;
    auto& keys = ed->getKeyboardState();
    auto& display = p->getKeyboardDisplay();
    // the keys the editor's timer would show the notes on: none while the editor is closed (its keys are gone)
    juce::MidiKeyboardState* shownKeys = &keys;
    const auto play = [&] (std::initializer_list<juce::MidiMessage> messages, double seconds = 0.05) {
        juce::MidiBuffer m;
        int t = 0;
        for (const auto& message : messages) m.addEvent (message, t++);
        const double level = run (*p, seconds, &m);
        if (shownKeys != nullptr) display.show (*shownKeys);
        return level;
    };
    const auto anyLit = [&] { for (int c = 1; c <= 16; ++c) for (int n = 0; n < 128; ++n) if (keys.isNoteOn (c, n)) return true; return false; };

    // a note on channel 2 sounds and lights its key; its Note Off clears it
    CHECK (play ({ juce::MidiMessage::noteOn (2, 64, (juce::uint8) 100) }, 0.5) > kSounding);
    CHECK (keys.isNoteOn (2, 64));
    // the key was lit, not played on screen: had it been, the Note Off below would leave the screen's copy sounding
    play ({ juce::MidiMessage::noteOff (2, 64) });
    CHECK (! keys.isNoteOn (2, 64));
    CHECK (run (*p, 14.0) < kSilent);

    // a chord, one key released, repeated strikes (a Note On again before its Note Off, then velocity-0 Note Off)
    play ({ juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90), juce::MidiMessage::noteOn (1, 67, (juce::uint8) 90) });
    CHECK (keys.isNoteOn (1, 60) && keys.isNoteOn (1, 64) && keys.isNoteOn (1, 67));
    play ({ juce::MidiMessage::noteOff (1, 64), juce::MidiMessage::noteOn (1, 67, (juce::uint8) 70) });
    CHECK (keys.isNoteOn (1, 60) && ! keys.isNoteOn (1, 64) && keys.isNoteOn (1, 67));
    play ({ juce::MidiMessage::noteOn (1, 67, (juce::uint8) 0), juce::MidiMessage::noteOff (1, 67) });
    CHECK (! keys.isNoteOn (1, 67));
    // All Notes Off and All Sound Off clear their channel only
    play ({ juce::MidiMessage::noteOn (3, 50, (juce::uint8) 90) });
    play ({ juce::MidiMessage::allNotesOff (1) });
    CHECK (! keys.isNoteOn (1, 60) && keys.isNoteOn (3, 50));
    play ({ juce::MidiMessage::allSoundOff (3) });
    CHECK (! anyLit());
    CHECK (run (*p, 14.0) < kSilent);

    // a key held on screen stays down through MIDI for the same key, and its release still ends its note
    keys.noteOn (1, 72, 0.8f);
    CHECK (run (*p, 0.5) > kSounding);
    play ({ juce::MidiMessage::noteOn (1, 72, (juce::uint8) 90), juce::MidiMessage::noteOff (1, 72), juce::MidiMessage::allNotesOff (1) });
    CHECK (keys.isNoteOn (1, 72));
    keys.noteOff (1, 72, 0.0f);
    CHECK (! keys.isNoteOn (1, 72));
    CHECK (run (*p, 14.0) < kSilent);

    // bypassed: the keys still follow the MIDI (no key stays lit because its Note Off came while bypassed)
    play ({ juce::MidiMessage::noteOn (1, 55, (juce::uint8) 90) });
    {
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOff (1, 55), 0);
        p->processBlockBypassed (buffer, m);
        display.show (keys);
    }
    CHECK (! keys.isNoteOn (1, 55));

    // more than the queue holds between two timer calls: what was dropped may be a Note Off, so nothing stays lit
    {
        juce::MidiBuffer flood;
        for (int i = 0; i < 1500; ++i) flood.addEvent (juce::MidiMessage::noteOn (1, 30 + i % 60, (juce::uint8) 90), i % 512);
        for (int i = 0; i < 60; ++i) flood.addEvent (juce::MidiMessage::noteOff (1, 30 + i), 511);
        run (*p, 0.01, &flood);
        display.show (keys);
        CHECK (! anyLit());
        CHECK (run (*p, 16.0) < kSilent);
    }

    // with the display running, processBlock still allocates nothing
    {
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer m;
        m.ensureSize (1024);
        int allocations = 0;
        for (int i = 0; i < 16; ++i)
        {
            m.clear();
            m.addEvent (i % 2 == 0 ? juce::MidiMessage::noteOn (1, 60 + i, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, 59 + i), 3);
            m.addEvent (juce::MidiMessage::allNotesOff (1), 400);
            fmtest::AllocationScope scope;
            p->processBlock (buffer, m);
            allocations += scope.count();
        }
        CHECK (allocations == 0);
        display.show (keys);
    }

    // the wheels follow MIDI pitch bend and CC 1 (shown from the same timer)
    {
        play ({ juce::MidiMessage::pitchWheel (1, 16383), juce::MidiMessage::controllerEvent (1, 1, 127) });
        float bend = 0.0f, mod = 0.0f;
        CHECK (p->takeMidiPitchBend (bend) && bend > 0.99f);
        CHECK (p->takeMidiModWheel (mod) && mod > 0.99f);
        play ({ juce::MidiMessage::pitchWheel (1, 8192), juce::MidiMessage::controllerEvent (1, 1, 0) });
    }

    // closing the editor clears the lit keys; notes that arrive while it is closed are not queued for the next one
    play ({ juce::MidiMessage::noteOn (1, 48, (juce::uint8) 90) });
    CHECK (keys.isNoteOn (1, 48));
    shownKeys = nullptr; // `keys` belongs to the editor closed here: not touched after this
    editor.reset();
    play ({ juce::MidiMessage::noteOn (1, 49, (juce::uint8) 90) });
    editor.reset (p->createEditor());
    ed = dynamic_cast<FmlumeAudioProcessorEditor*> (editor.get());
    CHECK (ed != nullptr);
    if (ed == nullptr) return;
    shownKeys = &ed->getKeyboardState();
    display.show (ed->getKeyboardState());
    CHECK (! ed->getKeyboardState().isNoteOn (1, 48) && ! ed->getKeyboardState().isNoteOn (1, 49));
    play ({ juce::MidiMessage::noteOn (1, 50, (juce::uint8) 90) });
    display.show (ed->getKeyboardState());
    CHECK (ed->getKeyboardState().isNoteOn (1, 50));
    editor.reset();
}

FM_TEST ("uikeys", "The display of MIDI notes and keys played on screen, from two threads at once: no stuck note, no key left lit")
{
    auto p = sustaining();
    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    auto* ed = dynamic_cast<FmlumeAudioProcessorEditor*> (editor.get());
    CHECK (ed != nullptr);
    if (ed == nullptr) return;
    auto& keys = ed->getKeyboardState();
    std::atomic<bool> stop { false };
    std::thread audio ([&] {
        juce::AudioBuffer<float> buffer (2, 128);
        juce::MidiBuffer m;
        m.ensureSize (256);
        for (int i = 0;; ++i) // Note On in even blocks, its Note Off in the next; ends after a Note Off
        {
            m.clear();
            m.addEvent (i % 2 == 0 ? juce::MidiMessage::noteOn (2, 80 + i % 8, (juce::uint8) 60) : juce::MidiMessage::noteOff (2, 80 + (i - 1) % 8), 5);
            buffer.clear();
            p->processBlock (buffer, m);
            if (i % 2 == 1 && i >= 400 && stop.load()) break;
        }
    });
    juce::Random random (7);
    for (int i = 0; i < 4000; ++i)
    {
        const int note = 36 + random.nextInt (24);
        keys.noteOn (1, note, 0.6f);
        p->getKeyboardDisplay().show (keys);
        keys.noteOff (1, note, 0.0f);
    }
    stop = true;
    audio.join();
    // the last block played Note Off for its note: after one more show(), no key is lit and nothing sounds
    p->getKeyboardDisplay().show (keys);
    bool lit = false;
    for (int c = 1; c <= 16; ++c) for (int n = 0; n < 128; ++n) lit = lit || keys.isNoteOn (c, n);
    CHECK (! lit);
    juce::MidiBuffer off;
    off.addEvent (juce::MidiMessage::allNotesOff (2), 0);
    run (*p, 0.01, &off);
    CHECK (run (*p, 16.0) < kSilent);
    editor.reset();
}

// ================================================================================ audio thread
FM_TEST ("realtime", "processBlock: long SysEx, a flood of events and odd block sizes neither allocate nor leave notes on")
{
    {
        auto p = sustaining();
        auto q = sustaining();
        std::vector<juce::uint8> sysex (200000, 0x11);
        juce::MidiBuffer withSysex, plain;
        withSysex.ensureSize (300000);
        withSysex.addEvent (juce::MidiMessage::createSysExMessage (sysex.data(), (int) sysex.size()), 0);
        withSysex.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 10);
        withSysex.addEvent (juce::MidiMessage::createSysExMessage (sysex.data(), 5000), 20);
        withSysex.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 30);
        plain.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 10);
        plain.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 30);
        juce::AudioBuffer<float> a (2, 512), b (2, 512);
        a.clear(); b.clear();
        int allocations = 0;
        {
            fmtest::AllocationScope scope;
            p->processBlock (a, withSysex);
            allocations = scope.count();
        }
        q->processBlock (b, plain);
        CHECK (allocations == 0);
        bool same = true;
        for (int i = 0; i < 512; ++i) same = same && a.getSample (0, i) == b.getSample (0, i) && a.getSample (1, i) == b.getSample (1, i);
        CHECK (same);
    }
    {
        // every block size, with notes: no allocation in any block
        auto p = sustaining();
        p->prepareToPlay (48000.0, 64);
        juce::AudioBuffer<float> buffer (2, 16384);
        juce::MidiBuffer midi;
        midi.ensureSize (4096);
        int allocations = 0, i = 0;
        for (int n : { 64, 1, 0, 3, 16384, 0, 0, 511, 4096, 2, 64, 0, 9000 })
        {
            juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 2, n);
            midi.clear();
            if (n > 0) midi.addEvent (++i % 2 ? juce::MidiMessage::noteOn (1, 60 + i, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, 59 + i), n - 1);
            p->uiNote (40 + i, 0.5f, i % 2 == 1);
            fmtest::AllocationScope scope;
            p->processBlock (view, midi);
            allocations += scope.count();
        }
        CHECK (allocations == 0);
    }
    {
        // Far more events than a block can take, with the note-offs of held keys at the end, where
        // they no longer fit: nothing may hang afterwards.
        auto p = sustaining();
        juce::MidiBuffer held;
        for (int i = 0; i < 8; ++i) held.addEvent (juce::MidiMessage::noteOn (1, 48 + 3 * i, (juce::uint8) 90), 0);
        CHECK (run (*p, 0.5, &held) > kSounding);
        juce::MidiBuffer flood;
        for (int i = 0; i < 3000; ++i) flood.addEvent (juce::MidiMessage::controllerEvent (1, 1, i % 128), i % 500);
        for (int i = 0; i < 8; ++i) flood.addEvent (juce::MidiMessage::noteOff (1, 48 + 3 * i), 511);
        run (*p, 0.1, &flood);
        CHECK (run (*p, 16.0) < kSilent);
        // and the instrument plays again
        juce::MidiBuffer again;
        again.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 0);
        CHECK (run (*p, 0.5, &again) > kSounding);
    }
}

FM_TEST ("realtime", "N-1: more note events than the processor (2,048) and the scheduler (512) can take: nothing hangs, and it plays normally afterwards")
{
    const auto noteFlood = [] (int pairs, int block) {
        juce::MidiBuffer m;
        for (int i = 0; i < pairs; ++i)
        {
            const int pos = (i * (block - 2)) / pairs;
            m.addEvent (juce::MidiMessage::noteOn (1 + i % 16, 70 + i % 40, (juce::uint8) 90), pos);
            m.addEvent (juce::MidiMessage::noteOff (1 + i % 16, 70 + i % 40), pos + (i % 2));
        }
        return m;
    };
    const auto playsNormally = [] (FmlumeAudioProcessor& p) {
        juce::MidiBuffer on, off;
        on.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 90), 0);
        off.addEvent (juce::MidiMessage::noteOff (1, 62), 0);
        const bool sounding = run (p, 0.5, &on) > kSounding;
        run (p, 0.1, &off);
        return sounding && run (p, 16.0) < kSilent;
    };
    for (int pairs : { 600, 1000, 3000 }) // 1,200 / 2,000 events fit the processor but not the scheduler; 6,000 fit neither
        for (int withPedal = 0; withPedal < 2; ++withPedal)
        {
            auto p = sustaining();
            juce::MidiBuffer held;
            if (withPedal) held.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
            for (int i = 0; i < 4; ++i) held.addEvent (juce::MidiMessage::noteOn (1, 48 + 4 * i, (juce::uint8) 90), 1);
            CHECK (run (*p, 0.5, &held) > kSounding);
            p->uiNote (65, 0.8f, true); // an on-screen key is down as well
            CHECK (run (*p, 0.2) > kSounding);
            juce::MidiBuffer flood = noteFlood (pairs, 512);
            for (int i = 0; i < 4; ++i) flood.addEvent (juce::MidiMessage::noteOff (1, 48 + 4 * i), 511);
            if (withPedal) flood.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 511);
            run (*p, 0.1, &flood);
            p->uiNote (65, 0.0f, false); // released after the flood: whatever became of its note, nothing may sound
            const double after = run (*p, 16.0);
            if (after >= kSilent) std::printf ("    %d pairs, pedal %d: still sounding (%g)\n", pairs, withPedal, after);
            CHECK (after < kSilent);
            CHECK (playsNormally (*p));
            // the on-screen keyboard works again as well
            p->uiNote (65, 0.8f, true);
            CHECK (run (*p, 1.0) > kSounding);
            p->uiNote (65, 0.0f, false);
            CHECK (run (*p, 16.0) < kSilent);
        }
    {
        // an empty block with events first, then the flood (the processor's own All Notes Off is at
        // the very end of what it hands to the engine, where the carried events push it out)
        auto p = sustaining();
        juce::MidiBuffer held;
        held.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 0);
        CHECK (run (*p, 0.5, &held) > kSounding);
        juce::AudioBuffer<float> empty (2, 0);
        juce::MidiBuffer some;
        for (int i = 0; i < 100; ++i) some.addEvent (juce::MidiMessage::controllerEvent (1, 1, i), 0);
        p->processBlock (empty, some);
        juce::MidiBuffer flood;
        for (int i = 0; i < 3000; ++i) flood.addEvent (juce::MidiMessage::controllerEvent (1, 1, i % 128), i % 500);
        flood.addEvent (juce::MidiMessage::noteOff (1, 60), 511);
        run (*p, 0.1, &flood);
        CHECK (run (*p, 16.0) < kSilent);
        CHECK (playsNormally (*p));
    }
}

// Everything the audio thread can meet, with every heap call counted (N-3): malloc, calloc, realloc
// and free as well as operator new. Under AddressSanitizer / ThreadSanitizer only operator new is
// visible (they replace the allocator and do not call malloc_logger); the test says which it was.
FM_TEST ("realtime", "N-3: processBlock makes no heap call at all (malloc / calloc / realloc / free, operator new), stereo and mono")
{
    const bool sees = fmtest::heapWatchSeesMalloc();
    std::printf ("    heap watch: %s\n", sees ? "malloc_logger active: malloc / calloc / realloc / free and operator new are counted"
                                              : (FMTEST_SANITIZER_ALLOCATOR ? "sanitizer allocator: only operator new is counted (malloc_logger is not called)"
                                                                            : "direct malloc is NOT visible"));
    CHECK (sees || FMTEST_SANITIZER_ALLOCATOR);
    {
        // the watch notices what operator-new counting alone did not: JUCE's own malloc
        fmtest::AllocationScope scope;
        juce::HeapBlock<char> block (256);
        juce::MidiBuffer buffer;
        buffer.ensureSize (4096);
        const int heapEvents = scope.heapEvents();
        scope.stop();
        CHECK (heapEvents > 0 || ! sees);
    }
    const auto dark = blobFor (Category::Pad, [] (Preset& p, HostParams&) { p.data.sound.engine.filter.type = FilterType::LP24; p.data.sound.engine.filter.cutoffHz = 200.0f; });
    const auto bright = blobFor (Category::Bell, [] (Preset& p, HostParams& h) { p.data.sound.engine.filter.type = FilterType::LP12; p.data.sound.engine.filter.cutoffHz = 9000.0f; h.macro[0] = 0.9f; });
    for (int channels : { 2, 1 })
    {
        FmlumeAudioProcessor p;
        restore (p, dark);
        p.setPlayConfigDetails (0, channels, 48000.0, 64);
        p.prepareToPlay (48000.0, 64); // prepared for 64: most blocks below are larger
        juce::AudioBuffer<float> buffer (channels, 20000);
        juce::MidiBuffer midi;
        midi.ensureSize (600000);
        std::vector<juce::uint8> sysex (200000, 0x11);
        int total = 0, worst = 0, i = 0;
        const auto block = [&] (int n, bool bypassed = false) {
            juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), channels, n);
            int used = 0;
            {
                fmtest::AllocationScope scope;
                if (bypassed) p.processBlockBypassed (view, midi); else p.processBlock (view, midi);
                used = scope.count();
            }
            if (used != 0) std::printf ("    %d channel(s), block of %d: %d heap calls\n", channels, n, used);
            total += used;
            worst = juce::jmax (worst, used);
            midi.clear();
        };
        // variable, tiny, empty and oversized blocks, notes at the block ends, on-screen keys
        for (int n : { 64, 1, 0, 3, 16384, 0, 0, 511, 4096, 2, 64, 0, 9000, 20000, 512 })
        {
            ++i;
            if (n > 0) midi.addEvent (i % 2 ? juce::MidiMessage::noteOn (1, 60 + i, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, 59 + i), n - 1);
            if (i == 5 || i == 8) midi.addEvent (juce::MidiMessage::createSysExMessage (sysex.data(), (int) sysex.size()), 0); // long SysEx
            p.uiNote (40 + i, 0.5f, i % 2 == 1);
            if (i == 6) p.auditionChord();                                   // the Variations audition
            if (i == 11) { p.setUiPitchBend (0.3f); p.setUiModWheel (0.7f); }
            block (n, i == 12);                                              // one bypassed block, then the return from bypass
        }
        // floods: controllers (over the processor's limit), notes only (the recovery of N-1), and
        // the overflow of what an empty block can hand over
        for (int k = 0; k < 3000; ++k) midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, k % 128), k % 500);
        block (512);
        for (int k = 0; k < 3000; ++k) { midi.addEvent (juce::MidiMessage::noteOn (1, 30 + k % 60, (juce::uint8) 90), k % 500); midi.addEvent (juce::MidiMessage::noteOff (1, 30 + k % 60), k % 500); }
        block (512);
        for (int k = 0; k < 700; ++k) { midi.addEvent (juce::MidiMessage::noteOn (1, 30 + k % 60, (juce::uint8) 90), k % 500); midi.addEvent (juce::MidiMessage::noteOff (1, 30 + k % 60), k % 500 + 1); }
        block (512);
        for (int k = 0; k < 200; ++k) midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, k % 128), 0);
        block (0);
        for (int k = 0; k < 3000; ++k) midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, k % 128), k % 500);
        block (512);
        // the audition button while the queue of on-screen events overflows
        for (int k = 0; k < 100; ++k) p.auditionChord();
        block (256);
        // a preset change and a restored state while notes sound, and the blocks that take them over
        p.loadPresetIndex (7);
        for (int k = 0; k < 4; ++k) block (256);
        restore (p, bright);
        midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
        for (int k = 0; k < 4; ++k) block (256);
        // D-065: everything is released and has run out, the whole sound is replaced while idle,
        // and the block that starts the new sound with its own filter
        midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        midi.addEvent (juce::MidiMessage::allSoundOff (1), 0);
        block (256);
        for (int k = 0; k < 400; ++k) block (512); // > 4 s: no voice, the voice path has stopped
        restore (p, dark);
        block (256);
        p.loadPresetIndex (3);
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        block (256);
        for (int k = 0; k < 8; ++k) block (64);
        std::printf ("    %d channel(s): %d heap calls inside the audio callback\n", channels, total);
        CHECK (total == 0);
        CHECK (worst == 0);
    }
}

FM_TEST ("realtime", "Mono output with a block larger than the scratch buffer: events keep their positions")
{
    const auto render = [] (int block) {
        auto p = std::make_unique<FmlumeAudioProcessor>();
        restore (*p, blobFor (Category::Pluck));
        juce::AudioProcessor::BusesLayout mono;
        mono.outputBuses.add (juce::AudioChannelSet::mono());
        p->setBusesLayout (mono);
        p->setRateAndBufferSizeDetails (48000.0, 256);
        p->prepareToPlay (48000.0, 256);
        const int total = 48000;
        std::vector<float> out;
        juce::AudioBuffer<float> buffer (1, block);
        juce::MidiBuffer midi;
        for (int pos = 0; pos < total; pos += block)
        {
            const int n = juce::jmin (block, total - pos);
            juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 1, n);
            view.clear();
            midi.clear();
            for (int at : { 100, 15000, 30000 }) if (at >= pos && at < pos + n) midi.addEvent (juce::MidiMessage::noteOn (1, 60 + at / 10000, (juce::uint8) 100), at - pos);
            for (int at : { 9000, 22000, 41000 }) if (at >= pos && at < pos + n) midi.addEvent (juce::MidiMessage::noteOff (1, 60 + (at - 8000) / 10000), at - pos);
            p->processBlock (view, midi);
            out.insert (out.end(), view.getReadPointer (0), view.getReadPointer (0) + n);
        }
        return out;
    };
    const auto reference = render (256);
    const auto large = render (48000); // one block, far beyond the scratch buffer: 0.1.0 moved every later event to sample 8191
    float peak = 0.0f;
    for (float v : reference) peak = juce::jmax (peak, std::abs (v));
    CHECK (peak > 0.01f);
    CHECK (large == reference);
    CHECK (render (10000) == reference);
}

// ================================================================================ export
FM_TEST ("export", "Export completes the extension and never replaces a file the save dialog did not ask about")
{
    TempDir t ("export");
    FmlumeAudioProcessor p;
    const auto description = [] (const juce::File& f) { Preset pr; return PresetManager::importFrom (f.getFullPathName().toStdString(), pr) ? pr.meta.displayName : std::string ("<unreadable>"); };
    const std::string current = p.withModel ([] (PatchController& pc) { return pc.preset().meta.displayName; });
    juce::File written;
    // a new name
    CHECK (p.exportPreset (t.file ("a.fmlume"), &written).isEmpty());
    CHECK (written == t.file ("a.fmlume") && description (written) == current);
    // the same name again: the dialog asked, the file is replaced
    p.loadPresetIndex (busiestPreset());
    const std::string second = p.withModel ([] (PatchController& pc) { return pc.preset().meta.displayName; });
    CHECK (second != current);
    CHECK (p.exportPreset (t.file ("a.fmlume"), &written).isEmpty());
    CHECK (description (t.file ("a.fmlume")) == second);
    // no extension typed: completed
    CHECK (p.exportPreset (t.file ("b"), &written).isEmpty());
    CHECK (written == t.file ("b.fmlume") && written.existsAsFile() && ! t.file ("b").exists());
    // another extension typed: replaced by .fmlume, as before
    CHECK (p.exportPreset (t.file ("c.txt"), &written).isEmpty());
    CHECK (written == t.file ("c.fmlume") && written.existsAsFile() && ! t.file ("c.txt").exists());

    // The completed name belongs to an existing file the dialog never mentioned: it stays as it is.
    std::string err;
    Preset keep = makeCategoryPreset (Category::SFX);
    keep.meta.displayName = "Keep Me";
    for (const char* typed : { "d", "d.txt", "d.preset" })
    {
        CHECK (PresetManager::exportTo (t.file ("d.fmlume").getFullPathName().toStdString(), keep, &err));
        const juce::String refusal = p.exportPreset (t.file (typed), &written);
        CHECK (refusal.contains ("was not replaced"));
        CHECK (description (t.file ("d.fmlume")) == "Keep Me");
        CHECK (! t.file (typed).exists());
    }
    // Another spelling of the extension: the file is written as ".fmlume". If the disk ignores case
    // and the chosen file exists, that is the file the dialog asked about, and it is replaced.
    CHECK (p.exportPreset (t.file ("e.FMLUME"), &written).isEmpty());
    CHECK (written.getFileName() == "e.fmlume" && description (written) == second);
    CHECK (PresetManager::exportTo (t.file ("f.FMLUME").getFullPathName().toStdString(), keep, &err));
    const bool ignoresCase = t.file ("f.fmlume").existsAsFile();
    const juce::String result = p.exportPreset (t.file ("f.FMLUME"), &written);
    if (ignoresCase) { CHECK (result.isEmpty()); CHECK (description (t.file ("f.fmlume")) == second); }
    else
    {
        // a disk that tells the two names apart: "f.fmlume" is a new file, "f.FMLUME" is untouched
        std::printf ("    (case-sensitive disk)\n");
        CHECK (result.isEmpty());
        CHECK (description (t.file ("f.FMLUME")) == "Keep Me");
        CHECK (PresetManager::exportTo (t.file ("g.fmlume").getFullPathName().toStdString(), keep, &err));
        CHECK (PresetManager::exportTo (t.file ("g.FMLUME").getFullPathName().toStdString(), keep, &err));
        CHECK (p.exportPreset (t.file ("g.FMLUME"), &written).contains ("was not replaced"));
        CHECK (description (t.file ("g.fmlume")) == "Keep Me");
    }
    int temporaries = 0;
    for (auto& e : fs::directory_iterator (pathFromUtf8 (t.path))) temporaries += e.path().extension() == ".tmp" ? 1 : 0;
    CHECK (temporaries == 0);
}

// ================================================================================ sound switch
namespace
{
// A state without effects and without anything that depends on what was played before, with a
// low-pass filter at `cutoff`: what the first note sounds like is then decided by the filter alone.
juce::MemoryBlock filterBlob (float cutoff)
{
    return blobFor (Category::Pluck, [cutoff] (Preset& p, HostParams&) {
        for (auto& proc : p.data.fx.proc) proc.enabled = false;
        for (auto& m : p.data.sound.matrix) m.enabled = false;
        for (auto& op : p.data.sound.engine.operators) op.keySync = true;
        p.data.sound.engine.filter.type = FilterType::LP24;
        fmlume::setParam (p.data, pc::filterCutoff, cutoff);
        fmlume::setParam (p.data, pc::filterRes, 0.5f);
    });
}
std::vector<float> firstNote (FmlumeAudioProcessor& p, double seconds = 0.5)
{
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 110), 0);
    std::vector<float> out;
    run (p, seconds, &midi, 64, &out);
    return out;
}
double maxDiff (const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to)
{
    double m = 0.0;
    for (size_t i = from; i < to && i < a.size() && i < b.size(); ++i) m = std::max (m, (double) std::abs (a[i] - b[i]));
    return m;
}
double peakOf (const std::vector<float>& a) { double m = 0.0; for (float v : a) m = std::max (m, (double) std::abs (v)); return m; }
} // namespace

FM_TEST ("soundswitch", "A state restored before or after prepareToPlay, or while idle, gives the same first note; an edit while idle still glides")
{
    const auto bright = filterBlob (9000.0f), dark = filterBlob (180.0f);
    // the usual order: the project is opened, then the audio starts
    FmlumeAudioProcessor a;
    restore (a, bright);
    a.setPlayConfigDetails (0, 2, 48000.0, 64);
    a.prepareToPlay (48000.0, 64);
    const auto reference = firstNote (a);
    const double pk = peakOf (reference);
    CHECK (pk > 0.01);

    // the audio is prepared first, the state arrives before the first block
    FmlumeAudioProcessor b;
    b.setPlayConfigDetails (0, 2, 48000.0, 64);
    b.prepareToPlay (48000.0, 64);
    restore (b, bright);
    CHECK (firstNote (b) == reference);

    // The plug-in has been running with another sound (a closed filter), silent; then the state
    // arrives, and the first note follows at once / after a while. 0.1.0: the filter opened under
    // the note, starting from the other sound's cutoff.
    for (double wait : { 0.0, 0.05, 1.0 })
    {
        FmlumeAudioProcessor c;
        restore (c, dark);
        c.setPlayConfigDetails (0, 2, 48000.0, 64);
        c.prepareToPlay (48000.0, 64);
        run (c, 1.0, nullptr, 64);
        restore (c, bright);
        if (wait > 0.0) run (c, wait, nullptr, 64);
        const auto note = firstNote (c);
        const double diff = maxDiff (note, reference, 0, note.size());
        if (diff > 1.0e-4 * pk) std::printf ("    wait %.2f s: differs by %.3g of the peak\n", wait, diff / pk);
        CHECK (diff <= 1.0e-4 * pk);
    }
    // the same through a preset load (what the browser and the < > buttons do) is covered by the
    // engine tests; here: loading a preset while idle announces the replacement as well
    {
        FmlumeAudioProcessor c;
        restore (c, dark);
        c.setPlayConfigDetails (0, 2, 48000.0, 64);
        c.prepareToPlay (48000.0, 64);
        run (c, 1.0, nullptr, 64);
        Preset p;
        HostParams h;
        std::string err;
        CHECK (stateFromJson (jsonIn (bright).toStdString(), p, h, &err));
        c.withModel ([&p] (PatchController& pc) { pc.loadPreset (p); return 0; });
        CHECK (maxDiff (firstNote (c), reference, 0, reference.size()) <= 1.0e-4 * pk);
    }

    // An edit is not a replacement: turning the cutoff up while idle is heard as the short glide it
    // always was (and ends at the same sound).
    {
        FmlumeAudioProcessor e;
        restore (e, dark);
        e.setPlayConfigDetails (0, 2, 48000.0, 64);
        e.prepareToPlay (48000.0, 64);
        run (e, 1.0, nullptr, 64);
        CHECK (e.withModel ([] (PatchController& pc) { return pc.setParam (pc::filterCutoff, 9000.0f); }));
        const auto note = firstNote (e);
        CHECK (maxDiff (note, reference, 0, 480) > 0.01 * pk);                 // the first 10 ms differ: the glide
        CHECK (maxDiff (note, reference, 9600, note.size()) <= 2.0e-3 * pk);   // afterwards it is the same sound
    }
    // While a note sounds, a restored state crosses over as before (no jump of the filter).
    {
        std::vector<float> out[2];
        for (int i = 0; i < 2; ++i)
        {
            FmlumeAudioProcessor s;
            restore (s, dark);
            s.setPlayConfigDetails (0, 2, 48000.0, 64);
            s.prepareToPlay (48000.0, 64);
            firstNote (s, 0.3);
            if (i == 0) restore (s, bright);
            else
            {
                // the same replacement without telling the engine: only an edit of everything
                Preset p; HostParams h; std::string err;
                stateFromJson (jsonIn (bright).toStdString(), p, h, &err);
                s.withModel ([&p] (PatchController& pc) { return pc.edit ([&p] (Preset& cur) { cur.data = p.data; }, true); });
            }
            run (s, 0.3, nullptr, 64, &out[i]);
        }
        CHECK (peakOf (out[0]) > 0.001);
        CHECK (out[0] == out[1]);
    }
}

// ================================================================================ M10-RT-3A
namespace
{
// One audio callback as JUCE's VST3 and AU wrappers make it: under the callback lock, and without
// calling the processor while it is suspended (silence; the MIDI of that block is thrown away).
bool wrapperBlock (FmlumeAudioProcessor& p, juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedLock sl (p.getCallbackLock());
    const bool skipped = p.isSuspended();
    if (skipped) buffer.clear(); else p.processBlock (buffer, midi);
    midi.clear();
    return skipped;
}
// `seconds` of such callbacks; returns the RMS of the last 0.25 s.
double wrapperRun (FmlumeAudioProcessor& p, double seconds, juce::MidiBuffer* first = nullptr)
{
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    const int blocks = juce::jmax (1, (int) (seconds * 48000.0 / 512));
    double sum = 0.0;
    int n = 0;
    for (int i = 0; i < blocks; ++i)
    {
        buffer.clear();
        if (i == 0 && first != nullptr) midi.swapWith (*first);
        wrapperBlock (p, buffer, midi);
        if (i >= blocks - 23)
            for (int s = 0; s < 512; ++s) { sum += (double) buffer.getSample (0, s) * buffer.getSample (0, s) + (double) buffer.getSample (1, s) * buffer.getSample (1, s); ++n; }
    }
    return std::sqrt (sum / juce::jmax (1, n));
}
} // namespace

FM_TEST ("state", "M10-RT-3A: a Note Off that arrives in an audio block during a project-state restore is not lost (no hanging note)")
{
    // The host restores a state on one thread while the audio runs on another. To make an audio block fall
    // into the restore every time, the test holds the model (as the editor does for an edit) so that the
    // restore waits in the middle of its work.
    for (int what = 0; what < 4; ++what)
    {
        auto p = sustaining();
        const auto blob = blobFor (Category::Pad);
        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        if (what == 1) on.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 1); // held by the pedal as well
        CHECK (wrapperRun (*p, 0.5, &on) > kSounding);

        std::thread host;
        p->withModel ([&] (PatchController&) {
            host = std::thread ([&] { restore (*p, blob); });
            std::this_thread::sleep_for (std::chrono::milliseconds (200)); // the restore has started and waits for the model
            juce::AudioBuffer<float> buffer (2, 512);
            juce::MidiBuffer midi;
            if (what == 2)
            {
                // a key pressed and released inside the restore
                midi.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 3);
                midi.addEvent (juce::MidiMessage::noteOff (1, 67), 300);
            }
            // more events than can be kept for the next block, the Note Off after them: everything is released instead
            if (what == 3) for (int i = 0; i < 100; ++i) midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, i), i);
            midi.addEvent (juce::MidiMessage::noteOff (1, 60), 100);
            if (what == 1) midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 101);
            int heapCalls = 0;
            {
                fmtest::AllocationScope scope;
                wrapperBlock (*p, buffer, midi);
                heapCalls = scope.count();
            }
            CHECK (heapCalls == 0);
            // that block is silent, as it always was
            CHECK (buffer.getMagnitude (0, 512) == 0.0f);
            return 0;
        });
        host.join();
        CHECK (p->takeStateError().isEmpty());
        CHECK (wrapperRun (*p, 14.0) < kSilent); // (longer than the release)
        // and it plays normally afterwards
        juce::MidiBuffer again;
        again.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 0);
        CHECK (wrapperRun (*p, 0.5, &again) > kSounding);
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, 62), 0);
        CHECK (wrapperRun (*p, 14.0, &off) < kSilent);
    }
}
