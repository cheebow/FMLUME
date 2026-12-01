// Regression tests of the maintenance update: typed numbers (LEGACY-004), state validation
// (LEGACY-009), notes that start and end at the same sample, block sizes, sound generations.
#include "TestFramework.h"
#include "TestUtil.h"
#include "Core/NumberText.h"
#include "Core/PatchController.h"
#include "Core/Templates.h"
#include "Presets/PresetSerializer.h"
#include <clocale>
#include <random>

using namespace fmlume;
using namespace fmtest;

FM_TEST ("numbertext", "LEGACY-004: a typed text is a number only as a whole")
{
    using text::parseDecimal;
    using text::parseValueText;
    for (const char* bad : { "", " ", "abc", "12abc34", "12abc", "abc12", "1,5", "1.2.3", "--1", "+-1", "nan", "NaN", "inf", "-inf", "infinity",
                             "0x10", "1e", "e5", ".", "-", "+", "1e999", "-1e999", "1e4294967296", "1e99999", "1 2", "١٢", "1_000", "12 34 dB" })
    {
        CHECK (! parseDecimal (bad).has_value());
        CHECK (! parseValueText (bad, "dB").has_value());
        CHECK (! parseValueText (bad, "").has_value());
    }
    CHECK_NEAR (*parseDecimal ("440"), 440.0, 0.0);
    CHECK_NEAR (*parseDecimal ("-6.5"), -6.5, 0.0);
    CHECK_NEAR (*parseDecimal ("+.5"), 0.5, 0.0);
    CHECK_NEAR (*parseDecimal ("5."), 5.0, 0.0);
    CHECK_NEAR (*parseDecimal ("1e3"), 1000.0, 0.0);
    CHECK_NEAR (*parseDecimal ("1.5E-2"), 0.015, 1e-15);
    // too small for a double: either no value, or zero; never anything else
    const auto tiny = parseDecimal ("1e-999");
    CHECK (! tiny.has_value() || std::fabs (*tiny) < 1.0e-300);
    CHECK (! text::parseDecimalFloat ("1e39").has_value()); // a double, but not a float
    CHECK (text::parseDecimalFloat ("3.5").has_value());

    // units: optional, not case sensitive, spaces allowed around
    CHECK_NEAR (*parseValueText ("-6 dB", "dB"), -6.0, 0.0);
    CHECK_NEAR (*parseValueText ("-6db", "dB"), -6.0, 0.0);
    CHECK_NEAR (*parseValueText ("  50 %  ", " %"), 50.0, 0.0);
    CHECK_NEAR (*parseValueText ("120", "ms"), 120.0, 0.0);
    CHECK_NEAR (*parseValueText ("1e3 Hz", "Hz"), 1000.0, 0.0);
    CHECK (! parseValueText ("-6 dB", "%").has_value());   // another unit
    CHECK (! parseValueText ("-6 dBx", "dB").has_value());
    CHECK (! parseValueText ("-6 dB", "").has_value());    // no unit expected
    CHECK (! parseValueText ("dB", "dB").has_value());

    // the decimal point is '.', whatever locale the host set for the process
    const std::string previous = std::setlocale (LC_NUMERIC, nullptr);
    if (std::setlocale (LC_NUMERIC, "de_DE.UTF-8") != nullptr)
    {
        CHECK_NEAR (*parseDecimal ("1.5"), 1.5, 0.0);
        CHECK (! parseDecimal ("1,5").has_value());
    }
    std::setlocale (LC_NUMERIC, previous.c_str());
}

namespace
{
std::string stateOf (Category c, HostParams& host)
{
    PatchController pc;
    pc.loadPreset (makeCategoryPreset (c));
    host = pc.data().host;
    host.macro[2] = 0.25f;
    host.quick[1] = 0.75f;
    std::string json;
    stateToJson (pc.presetForSave (host), host, json, nullptr, true);
    return json;
}
// Replaces the first occurrence of `from` after the position of `after`.
std::string edited (std::string s, const std::string& after, const std::string& from, const std::string& to)
{
    const auto start = s.rfind (after);
    const auto at = start == std::string::npos ? std::string::npos : s.find (from, start);
    if (at == std::string::npos) return {};
    return s.replace (at, from.size(), to);
}
} // namespace

FM_TEST ("statesafety", "LEGACY-009: a state with a damaged host array is refused as a whole, not restored with other values")
{
    HostParams saved;
    const std::string good = stateOf (Category::Pad, saved);
    Preset p;
    HostParams h;
    std::string err;
    bool wasEdited = false;
    CHECK (stateFromJson (good, p, h, &err, nullptr, &wasEdited));
    CHECK (wasEdited);
    CHECK_NEAR (h.macro[2], 0.25, 1e-6);
    CHECK_NEAR (h.quick[1], 0.75, 1e-6);

    // (the host object is the last "macros" / "quick" in the text: the preset has arrays of the same names)
    const std::string macros = "\"macros\":[0.5,0.5,0.25,", quick = "\"quick\":[0.5,0.75,";
    CHECK (good.rfind (macros) != std::string::npos && good.rfind (quick) != std::string::npos);
    struct Case { const char* key; const char* from; const char* to; };
    const Case cases[] = {
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,\"0.25\"," },   // a string
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,null," },       // null
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,true," },       // a boolean
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,{}," },         // an object
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,[0.25]," },     // an array
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,1.5," },        // out of range
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,-0.1," },
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,1e39," },       // not a float
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.25," },           // one element short
        { "\"host\":", "\"macros\":[0.5,0.5,0.25,", "\"macros\":[0.5,0.5,0.5,0.25," },   // one too many
        { "\"host\":", "\"quick\":[0.5,0.75,", "\"quick\":[0.5,\"x\"," },
        { "\"host\":", "\"quick\":[0.5,0.75,", "\"quick\":[0.5,null," },
        { "\"host\":", "\"quick\":[0.5,0.75,", "\"quick\":[0.5,false," },
        { "\"host\":", "\"quick\":[0.5,0.75,", "\"quick\":[0.5,2," },
        { "\"host\":", "\"quick\":[0.5,0.75,", "\"quick\":[0.75," },
        { "\"host\":", "\"gainDb\":0", "\"gainDb\":\"0\"" },
        { "\"host\":", "\"gainDb\":0", "\"gainDb\":null" },
        { "\"host\":", "\"polyphony\":", "\"polyphony\":1.5,\"x\":" },
        { "\"host\":", "\"arpEnabled\":false", "\"arpEnabled\":0" },
    };
    for (const auto& c : cases)
    {
        const std::string bad = edited (good, c.key, c.from, c.to);
        CHECK (! bad.empty());
        Preset q = makeCategoryPreset (Category::Bell);
        const std::string before = q.meta.displayName;
        HostParams hq;
        hq.macro[0] = 0.123f;
        err.clear();
        const bool ok = stateFromJson (bad, q, hq, &err);
        if (ok) std::printf ("    accepted: %s -> %s\n", c.from, c.to);
        CHECK (! ok);
        CHECK (! err.empty());
        // the outputs are untouched when the state is refused
        CHECK (q.meta.displayName == before);
        CHECK_NEAR (hq.macro[0], 0.123, 1e-6);
    }
    // missing containers / versions
    for (const char* bad : { "{}", "[]", "null", "{\"fmlumeState\":1}", "{\"fmlumeState\":1,\"preset\":{},\"host\":{}}",
                             "{\"fmlumeState\":\"1\",\"preset\":{},\"host\":{}}", "{\"fmlumeState\":2,\"preset\":{},\"host\":{}}" })
        CHECK (! stateFromJson (bad, p, h, &err));
    // unknown keys are still ignored (a newer version may add some), and "edited" stays optional
    const std::string extra = edited (good, "\"host\":", "\"gainDb\":", "\"addedLater\":[1,\"two\",null],\"gainDb\":");
    CHECK (stateFromJson (extra, p, h, &err));
    const auto cut = good.rfind (",\"edited\":");
    CHECK (cut != std::string::npos);
    wasEdited = true;
    CHECK (stateFromJson (good.substr (0, cut) + "}", p, h, &err, nullptr, &wasEdited));
    CHECK (! wasEdited);
}

FM_TEST ("statesafety", "A value that is not finite is never written into a state (what 0.1.0 could and could not save)")
{
    PatchController pc;
    pc.loadPreset (makeCategoryPreset (Category::EPiano));
    for (int which = 0; which < 4; ++which)
    {
        HostParams h = pc.data().host;
        const float nan = std::nanf ("");
        if (which == 0) h.macro[3] = nan;
        if (which == 1) h.quick[0] = nan;
        if (which == 2) h.gainDb = std::numeric_limits<float>::infinity();
        if (which == 3) h.detune = nan;
        std::string json, err;
        const bool wrote = stateToJson (pc.presetForSave (h), h, json, &err);
        if (! wrote) continue; // refused: nothing with "null" in place of a number is ever produced
        // (if it is written, it must read back or be refused as a whole: never with a substituted value)
        Preset p;
        HostParams back;
        if (stateFromJson (json, p, back, &err))
        {
            CHECK (std::isfinite (back.gainDb) && std::isfinite (back.detune));
            for (float m : back.macro) CHECK (std::isfinite (m));
            for (float q : back.quick) CHECK (std::isfinite (q));
        }
    }
}

FM_TEST ("unit", "PatchController counts replacements of the whole sound, not edits")
{
    PatchController pc;
    const auto g0 = pc.soundGeneration();
    pc.loadPreset (makeCategoryPreset (Category::Bass));
    const auto g1 = pc.soundGeneration();
    CHECK (g1 == g0 + 1);
    CHECK (pc.setParam (pc::level, 0.7f));
    pc.markSaved (pc.preset());
    CHECK (pc.soundGeneration() == g1);                 // an edit and a save are the same sound
    CHECK (pc.setState (makeCategoryPreset (Category::Pad), true));
    CHECK (pc.soundGeneration() == g1 + 1);
    pc.newFromCategory (Category::Lead);
    CHECK (pc.soundGeneration() == g1 + 2);
    Preset broken = makeCategoryPreset (Category::Pad);
    for (auto& op : broken.data.sound.engine.operators) op.enabled = false; // no carrier: refused
    CHECK (! pc.setState (broken));
    CHECK (pc.soundGeneration() == g1 + 2);             // a refused state replaces nothing
    CHECK (! pc.lastError().empty());
}

namespace
{
struct Rig
{
    SynthEngine e;
    HostParams h;
    TransportInfo tr;
    std::vector<float> l, r;
    explicit Rig (Preset p, int prepareBlock = 512, double sr = 48000.0)
    {
        e.prepare (sr, prepareBlock);
        e.setPatch (p.data, true);
        h = p.data.host;
    }
    double run (int n, std::vector<MidiEvent> ev = {})
    {
        l.assign ((size_t) std::max (n, 1), 0.0f);
        r.assign ((size_t) std::max (n, 1), 0.0f);
        e.process (l.data(), r.data(), n, ev.data(), (int) ev.size(), h, tr);
        return n > 0 ? rms (l, 0, (size_t) n) : 0.0;
    }
    // renders `seconds` and returns the RMS of the last 0.2 s
    double settle (double seconds, int block = 512)
    {
        double last = 0.0;
        for (int i = 0; i < (int) (seconds * 48000.0 / block); ++i) last = run (block);
        return last;
    }
};
MidiEvent at (MidiEvent e, int offset) { e.offset = offset; return e; }
Preset sustaining (bool chord = false, bool mono = false)
{
    Preset p = makeCategoryPreset (Category::Pad);
    p.data.host.arpEnabled = false;
    p.data.perf.mono = mono;
    if (chord) { p.data.perf.chord.type = ChordType::Major; }
    return p;
}
} // namespace

FM_TEST ("midi", "A note that starts and ends at the same sample does not sound for ever")
{
    // 0.1.0: at equal positions note-offs were emitted before note-ons, so the note-off of such a
    // note came before its own note-on. A short click on the on-screen keyboard (both events land
    // on the start of the next block) left the note sounding until another key of that pitch was released.
    for (int variant = 0; variant < 4; ++variant)
        for (int offset : { 0, 1, 100, 511 })
        {
            Rig rig (sustaining (variant == 1, variant == 2));
            if (variant == 3) rig.h.unison = 4;
            rig.run (512);
            rig.run (512, { at (noteOn (60), offset), at (noteOff (60), offset) });
            rig.settle (12.0);
            CHECK (rig.e.getActiveVoiceCount() == 0);
            CHECK (rig.settle (0.2) < 1.0e-6);
        }
    // Several keys at once, in any order of the offs.
    {
        Rig rig (sustaining());
        rig.run (512, { at (noteOn (60), 7), at (noteOn (64), 7), at (noteOn (67), 7), at (noteOff (64), 7), at (noteOff (60), 7), at (noteOff (67), 7) });
        rig.settle (12.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
    // The sample after the last one of a block: the note-off moves into the next block.
    {
        Rig rig (sustaining());
        rig.run (64, { at (noteOn (60), 63), at (noteOff (60), 63) });
        rig.settle (12.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
    // What must not change: off + on of the same pitch at one position is a retrigger, the note sounds.
    {
        Rig rig (sustaining());
        rig.run (512, { at (noteOn (60), 0) });
        rig.settle (0.5);
        rig.run (512, { at (noteOff (60), 100), at (noteOn (60), 100) });
        CHECK (rig.settle (3.0) > 1.0e-4);
        CHECK (rig.e.getActiveVoiceCount() >= 1); // (the released voice of the first press may still be fading)
        rig.run (512, { at (noteOff (60), 0) });
        rig.settle (12.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
    // on, off, on at one position: the key is down at the end, so the note sounds, and one off ends it.
    {
        Rig rig (sustaining());
        rig.run (512, { at (noteOn (60), 50), at (noteOff (60), 50), at (noteOn (60), 50) });
        CHECK (rig.settle (3.0) > 1.0e-4);
        rig.run (512, { at (noteOff (60), 0) });
        rig.settle (12.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
    // on, off, on, off at one position: silent again.
    {
        Rig rig (sustaining());
        rig.run (512, { at (noteOn (60), 50), at (noteOff (60), 50), at (noteOn (60), 50), at (noteOff (60), 50) });
        rig.settle (12.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
    // An ordinary note is rendered exactly as before (the deferred note-off is only for the same-sample case).
    {
        Rig a (sustaining()), b (sustaining());
        a.run (512, { at (noteOn (60), 10), at (noteOff (60), 400) });
        b.run (512, { at (noteOn (60), 10), at (noteOff (60), 400) });
        CHECK (a.l == b.l);
    }
}

FM_TEST ("midi", "A flood of controllers in one block does not swallow the note-offs of held keys")
{
    Rig rig (sustaining());
    rig.run (512, { at (noteOn (60), 0), at (noteOn (64), 0), at (noteOn (67), 0) });
    CHECK (rig.settle (0.5) > 1.0e-4);
    std::vector<MidiEvent> flood;
    for (int i = 0; i < 900; ++i) flood.push_back (at (cc (1, i % 128), i / 2)); // more than the scheduler holds
    for (int note : { 60, 64, 67 }) flood.push_back (at (noteOff (note), 500));
    rig.run (512, flood);
    rig.settle (12.0);
    CHECK (rig.e.getActiveVoiceCount() == 0);
    // All Notes Off gets through a full queue as well
    Rig rig2 (sustaining());
    rig2.run (512, { at (noteOn (60), 0), at (noteOn (72), 0) });
    flood.resize (900);
    MidiEvent off;
    off.type = MidiEvent::AllNotesOff;
    flood.push_back (at (off, 511));
    rig2.run (512, flood);
    rig2.settle (12.0);
    CHECK (rig2.e.getActiveVoiceCount() == 0);
}

// ---- N-1: more input than the scheduler can hold --------------------------------------------
// Not every event of such a block can be played. What counts: nothing keeps sounding, and the
// instrument plays normally afterwards.
namespace
{
// `count` complete notes (other pitches than the held keys), at one sample each or one sample long.
std::vector<MidiEvent> notePairs (int count, bool sameSample)
{
    std::vector<MidiEvent> f;
    for (int i = 0; i < count; ++i)
    {
        const int note = 70 + i % 40, o = (i * 500) / count;
        f.push_back (at (noteOn (note), o));
        f.push_back (at (noteOff (note), sameSample ? o : std::min (o + 1, 510)));
    }
    return f;
}
MidiEvent allNotesOff (int offset) { MidiEvent e; e.type = MidiEvent::AllNotesOff; e.offset = offset; return e; }
// One note is played and released: it sounds while held and ends afterwards.
bool playsNormally (Rig& rig, int note = 62)
{
    rig.run (512, { at (noteOn (note), 0) });
    const bool sounding = rig.settle (0.5) > 1.0e-4 && rig.e.getActiveVoiceCount() > 0;
    rig.run (512, { at (noteOff (note), 0) });
    rig.settle (14.0);
    return sounding && rig.e.getActiveVoiceCount() == 0;
}
} // namespace

FM_TEST ("midi", "N-1: a flood of complete notes does not swallow the note-off of a held key, nor an All Notes Off")
{
    for (int count : { 600, 700, 1000 })
        for (int sameSample = 0; sameSample < 2; ++sameSample)
        {
            Rig a (sustaining());
            a.run (512, { at (noteOn (60), 0) });
            CHECK (a.settle (0.5) > 1.0e-4);
            auto flood = notePairs (count, sameSample != 0);
            flood.push_back (at (noteOff (60), 511));
            a.run (512, flood);
            a.settle (14.0);
            if (a.e.getActiveVoiceCount() != 0) std::printf ("    %d pairs (same sample %d) + note-off: %d voices left\n", count, sameSample, a.e.getActiveVoiceCount());
            CHECK (a.e.getActiveVoiceCount() == 0);
            CHECK (playsNormally (a));

            Rig b (sustaining());
            b.run (512, { at (noteOn (60), 0) });
            b.settle (0.5);
            flood.back() = allNotesOff (511); // what the processor appends when it had to drop events
            b.run (512, flood);
            b.settle (14.0);
            CHECK (b.e.getActiveVoiceCount() == 0);
            CHECK (playsNormally (b));
        }
}

FM_TEST ("midi", "N-1: a block the scheduler can hold is played as it is (no release of held keys)")
{
    Rig rig (sustaining());
    rig.run (512, { at (noteOn (60), 0) });
    rig.settle (0.5);
    rig.run (512, notePairs (200, true)); // 400 events: fits
    rig.settle (14.0);
    CHECK (rig.e.getActiveVoiceCount() == 1); // the held key, nothing else
    rig.run (512, { at (noteOff (60), 0) });
    rig.settle (14.0);
    CHECK (rig.e.getActiveVoiceCount() == 0);
}

FM_TEST ("midi", "N-1: events carried over from empty blocks: an overflow releases everything instead of losing a note-off")
{
    {
        // an empty block with one event, then more than fits together with it, ending in All Notes Off
        Rig rig (sustaining());
        rig.run (512, { at (noteOn (60), 0) });
        rig.settle (0.5);
        rig.run (0, { at (cc (1, 5), 0) });
        std::vector<MidiEvent> flood;
        for (int i = 0; i < 1100; ++i) flood.push_back (at (cc (1, i % 128), i % 500));
        flood.push_back (allNotesOff (511));
        rig.run (512, flood);
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
        CHECK (playsNormally (rig));
    }
    {
        // more events with an empty block than can be carried, the note-off among those dropped
        Rig rig (sustaining());
        rig.run (512, { at (noteOn (60), 0) });
        rig.settle (0.5);
        std::vector<MidiEvent> many;
        for (int i = 0; i < 70; ++i) many.push_back (at (cc (1, i), 0));
        many.push_back (at (noteOff (60), 0));
        rig.run (0, many);
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
        CHECK (playsNormally (rig));
    }
    {
        // a note of the block that follows the overflow is played (the release comes before it)
        Rig rig (sustaining());
        rig.run (512, { at (noteOn (60), 0) });
        rig.settle (0.5);
        std::vector<MidiEvent> many;
        for (int i = 0; i < 80; ++i) many.push_back (at (cc (1, i), 0));
        rig.run (0, many);
        rig.run (512, { at (noteOn (67), 0) });
        CHECK (rig.settle (1.0) > 1.0e-4);
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 1); // 67 is held; 60 was released by the recovery
        rig.run (512, { at (noteOff (67), 0) });
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
    {
        // 64 events fit exactly: nothing is released
        Rig rig (sustaining());
        rig.run (512, { at (noteOn (60), 0) });
        rig.settle (0.5);
        std::vector<MidiEvent> many;
        for (int i = 0; i < 64; ++i) many.push_back (at (cc (1, i), 0));
        rig.run (0, many);
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 1);
    }
}

FM_TEST ("midi", "N-1: with the sustain pedal down, a flood still ends in silence; a pedal release is not given up for a note-off")
{
    {
        // pedal down, key held; the flood swallows the key's note-off and the pedal release
        Rig rig (sustaining());
        rig.run (512, { at (cc (64, 127), 0), at (noteOn (60), 1) });
        rig.settle (0.5);
        auto flood = notePairs (700, true);
        flood.push_back (at (noteOff (60), 510));
        flood.push_back (at (cc (64, 0), 511));
        rig.run (512, flood);
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
        CHECK (playsNormally (rig)); // the pedal is up for the engine: a released note ends
    }
    {
        // the pedal stays down (no release in the input at all): the recovery lets go of it
        Rig rig (sustaining());
        rig.run (512, { at (cc (64, 127), 0), at (noteOn (60), 1) });
        rig.settle (0.5);
        auto flood = notePairs (700, false);
        flood.push_back (at (noteOff (60), 511));
        rig.run (512, flood);
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
        CHECK (playsNormally (rig));
    }
    {
        // a flood of controllers: the pedal release waiting in the queue is not pushed out by the
        // note-offs that arrive after it (it ends notes as well)
        Rig rig (sustaining());
        rig.run (512, { at (cc (64, 127), 0), at (noteOn (60), 1), at (noteOn (64), 1) });
        rig.settle (0.5);
        std::vector<MidiEvent> flood;
        flood.push_back (at (cc (64, 0), 0));
        for (int i = 0; i < 900; ++i) flood.push_back (at (cc (1, i % 128), 1 + i / 2));
        flood.push_back (at (noteOff (60), 500));
        flood.push_back (at (noteOff (64), 500));
        rig.run (512, flood);
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
    {
        // ordinary pedal use is unchanged: notes released under the pedal sound until it comes up
        Rig rig (sustaining());
        rig.run (512, { at (cc (64, 127), 0), at (noteOn (60), 1) });
        rig.settle (0.3);
        rig.run (512, { at (noteOff (60), 0) });
        rig.settle (3.0);
        CHECK (rig.e.getActiveVoiceCount() == 1);
        rig.run (512, { at (cc (64, 0), 0) });
        rig.settle (14.0);
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
}

FM_TEST ("midi", "N-1: every play mode recovers from a flood, no strummed note starts afterwards, and it plays normally again")
{
    // The queue is filled with events that end notes (pedal releases), which nothing may push out:
    // whatever the mode has to schedule next (note-offs, arpeggiator steps) does not fit.
    // released = 0: the keys' note-offs are not in the input at all (they stay down physically). The
    // recovery forgets them, so that nothing (an arpeggiator pattern either) goes on playing them.
    for (int mode = 0; mode < 12; ++mode)
    {
        const bool released = mode < 6;
        mode %= 6;
        Preset p = sustaining (mode == 1 || mode == 5, mode == 2);
        if (mode == 3 || mode == 5) p.data.host.arpEnabled = true;
        if (mode == 4) { p.data.perf.chord.type = ChordType::Min7; p.data.perf.chord.strumMs = 100.0f; } // later chord notes start in later blocks
        Rig rig (p);
        rig.run (512, { at (noteOn (48), 0), at (noteOn (55), 0) });
        rig.settle (0.3);
        std::vector<MidiEvent> flood;
        if (mode == 4) flood.push_back (at (noteOn (60), 0)); // its strummed notes are still waiting when the flood hits
        for (int i = 0; i < 700; ++i) flood.push_back (at (cc (64, 0), 1 + i % 500));
        if (released) { flood.push_back (at (noteOff (48), 510)); flood.push_back (at (noteOff (55), 510)); }
        // (the pedal releases beyond the 512th are themselves events that end notes and do not fit)
        rig.run (512, flood);
        rig.settle (14.0); // (the key 60 of mode 4 is never released: the recovery has forgotten it)
        if (rig.e.getActiveVoiceCount() != 0) std::printf ("    mode %d: %d voices left\n", mode, rig.e.getActiveVoiceCount());
        CHECK (rig.e.getActiveVoiceCount() == 0);
        // normal playing afterwards, in the same mode
        rig.run (512, { at (noteOn (62), 0) });
        double loudest = 0.0;
        for (int i = 0; i < 60; ++i) loudest = std::max (loudest, rig.run (512));
        CHECK (loudest > 1.0e-4);
        rig.run (512, { at (noteOff (62), 0) });
        rig.settle (14.0);
        if (rig.e.getActiveVoiceCount() != 0) std::printf ("    mode %d after recovery: %d voices left\n", mode, rig.e.getActiveVoiceCount());
        CHECK (rig.e.getActiveVoiceCount() == 0);
        if (! released) mode += 6;
    }
}

FM_TEST ("realtime", "N-3: the heap watch sees direct malloc / realloc / free, not only operator new")
{
    const bool sees = heapWatchSeesMalloc();
    std::printf ("    heap watch: %s\n", sees ? "malloc_logger active: malloc / calloc / realloc / free and operator new are counted"
                                              : (FMTEST_SANITIZER_ALLOCATOR ? "sanitizer allocator: only operator new is counted (malloc_logger is not called)"
                                                                            : "direct malloc is NOT visible"));
    CHECK (sees || FMTEST_SANITIZER_ALLOCATOR);
    {
        AllocationScope scope;
        std::vector<int>* volatile v = new std::vector<int> (10); // volatile: the allocation is really made
        delete v;
        CHECK (scope.count() > 0); // operator new is seen in every build
    }
    // the recovery path of N-1 allocates nothing
    Rig rig (sustaining());
    rig.l.reserve (512);
    rig.r.reserve (512);
    rig.run (512, { at (noteOn (60), 0) });
    auto flood = notePairs (1000, true);
    flood.push_back (at (noteOff (60), 511));
    std::vector<MidiEvent> many;
    for (int i = 0; i < 80; ++i) many.push_back (at (cc (1, i), 0));
    int heap = 0;
    {
        AllocationScope scope;
        rig.e.process (rig.l.data(), rig.r.data(), 512, flood.data(), (int) flood.size(), rig.h, rig.tr);
        rig.e.process (rig.l.data(), rig.r.data(), 0, many.data(), (int) many.size(), rig.h, rig.tr);
        rig.e.process (rig.l.data(), rig.r.data(), 512, flood.data(), (int) flood.size(), rig.h, rig.tr);
        heap = scope.count();
    }
    CHECK (heap == 0);
}

FM_TEST ("midi", "Random key presses, including same-sample pairs, in every play mode end in silence once every key is up")
{
    std::mt19937 rng (12345);
    for (int mode = 0; mode < 6; ++mode)
    {
        Preset p = sustaining (mode == 1 || mode == 5, mode == 2);
        if (mode == 3 || mode == 5) p.data.host.arpEnabled = true;
        if (mode == 4) { p.data.perf.chord.type = ChordType::Min7; p.data.perf.chord.strumMs = 30.0f; }
        Rig rig (p);
        bool down[128] {};
        for (int block = 0; block < 400; ++block)
        {
            const int n = std::vector<int> { 1, 16, 64, 512, 0, 37 }[(size_t) (rng() % 6)];
            std::vector<MidiEvent> ev;
            const int count = (int) (rng() % 5);
            int offset = 0;
            for (int i = 0; i < count; ++i)
            {
                const int note = 48 + (int) (rng() % 8);
                if ((rng() % 3) != 0) offset = std::min (std::max (n - 1, 0), offset + (int) (rng() % 40)); // often the same position as the previous event
                if (! down[note] || (rng() % 4) == 0) { ev.push_back (at (noteOn (note, 90), offset)); down[note] = true; }
                else { ev.push_back (at (noteOff (note), offset)); down[note] = false; }
                if (block % 50 == 49) { ev.push_back (at (cc (64, (rng() % 2) ? 127 : 0), offset)); }
            }
            rig.run (n, ev);
        }
        std::vector<MidiEvent> offs;
        offs.push_back (at (cc (64, 0), 0));
        for (int note = 0; note < 128; ++note) if (down[note]) offs.push_back (at (noteOff (note), 0));
        rig.run (512, offs);
        rig.settle (25.0);
        if (rig.e.getActiveVoiceCount() != 0) std::printf ("    mode %d: %d voices left\n", mode, rig.e.getActiveVoiceCount());
        CHECK (rig.e.getActiveVoiceCount() == 0);
    }
}

FM_TEST ("realtime", "Blocks larger than prepared, tiny and empty blocks: same audio, no allocation")
{
    Preset p = makeCategoryPreset (Category::EPiano);
    const auto render = [&p] (int prepareBlock, const std::vector<int>& blocks, int& allocations) {
        Rig rig (p, prepareBlock);
        rig.l.reserve (8192);
        rig.r.reserve (8192);
        std::vector<float> out;
        out.reserve (48000 * 2);
        int pos = 0, i = 0;
        const int total = 48000;
        std::vector<MidiEvent> ev;
        ev.reserve (8);
        allocations = 0;
        while (pos < total)
        {
            const int n = std::min (blocks[(size_t) (i++ % (int) blocks.size())], total - pos);
            ev.clear();
            for (int t : { 1000, 9000, 20000, 30000 })
                if (t >= pos && t < pos + std::max (n, 1) && n > 0) ev.push_back (at (t == 1000 || t == 20000 ? noteOn (57 + t / 10000) : noteOff (57 + (t - 8000) / 10000), t - pos));
            rig.l.assign ((size_t) std::max (n, 1), 0.0f);
            rig.r.assign ((size_t) std::max (n, 1), 0.0f);
            {
                AllocationScope scope;
                rig.e.process (rig.l.data(), rig.r.data(), n, ev.data(), (int) ev.size(), rig.h, rig.tr);
                allocations += scope.count();
            }
            out.insert (out.end(), rig.l.begin(), rig.l.begin() + n);
            pos += n;
        }
        return out;
    };
    int a0 = 0, a1 = 0, a2 = 0, a3 = 0;
    const auto reference = render (512, { 512 }, a0);
    const auto larger = render (16, { 8192 }, a1);            // prepared for 16, asked for 8192
    const auto tiny = render (512, { 1, 2, 3, 0, 5, 0, 0, 64 }, a2);
    const auto mixed = render (64, { 4096, 0, 1, 777, 31, 33 }, a3);
    CHECK (a0 == 0 && a1 == 0 && a2 == 0 && a3 == 0);
    CHECK (peak (reference) > 0.01f);
    CHECK (larger == reference);
    CHECK (tiny == reference);
    CHECK (mixed == reference);
}

FM_TEST ("realtime", "Events handed over with an empty block are played at the start of the next one, none is lost")
{
    Rig rig (sustaining());
    rig.run (0, { at (noteOn (60), 0) });
    rig.run (0, { at (noteOn (64), 0) });
    rig.run (0, {});
    CHECK (rig.run (512) > 0.0);
    rig.settle (0.3);
    CHECK (rig.e.getActiveVoiceCount() == 2);
    rig.run (0, { at (noteOff (60), 0), at (noteOff (64), 0) });
    rig.settle (12.0);
    CHECK (rig.e.getActiveVoiceCount() == 0);
}
