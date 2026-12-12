// Preset Level as a host parameter (docs/DECISIONS.md D-083): "preset.level" is added at the end of the table with
// versionHint 2, is the running value of the preset's output.levelDb, is saved with the sound, restores from states
// written before it existed, can be automated, and stays independent of Master Gain (OUT).
#include "TestFramework.h"
#include "Plugin/PluginProcessor.h"
#include "Core/Templates.h"
#include "Presets/PresetSerializer.h"

namespace
{
using namespace fmlume;

juce::RangedAudioParameter* param (FmlumeAudioProcessor& p, const char* id) { return p.apvts.getParameter (id); }
float plain (FmlumeAudioProcessor& p, const char* id) { auto* q = param (p, id); return q->convertFrom0to1 (q->getValue()); }
void setPlain (FmlumeAudioProcessor& p, const char* id, float v) { auto* q = param (p, id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
Preset modelOf (FmlumeAudioProcessor& p) { return p.withModel ([] (PatchController& c) { return c.preset(); }); }

juce::MemoryBlock stateOf (FmlumeAudioProcessor& p)
{
    juce::MemoryBlock b;
    p.getStateInformation (b);
    return b;
}
void restoreFrom (FmlumeAudioProcessor& p, const juce::MemoryBlock& b) { p.setStateInformation (b.getData(), (int) b.getSize()); }

// The RMS (dB) of one held note, from the second half of the render (the gain smoother has settled).
// prepare = false: the engine keeps the patch it has (prepareToPlay hands it the current sound, which would end a
// preview); the note before is silenced first.
double heldNoteRmsDb (FmlumeAudioProcessor& p, int blockSize = 256, bool prepare = true)
{
    if (prepare) p.prepareToPlay (48000.0, blockSize);
    juce::AudioBuffer<float> buffer (2, blockSize);
    double sum = 0.0;
    long count = 0;
    const int blocks = 48000 / blockSize;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0 && ! prepare) midi.addEvent (juce::MidiMessage::allSoundOff (1), 0);
        if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        buffer.clear();
        p.processBlock (buffer, midi);
        if (b >= blocks / 2)
            for (int i = 0; i < blockSize; ++i) { const double s = buffer.getSample (0, i); sum += s * s; ++count; }
    }
    return 10.0 * std::log10 (std::max (1e-30, sum / (double) std::max (1L, count)));
}

// A plain sustaining sound with a known level (no arpeggiator, no effects that move).
Preset plainPreset (float levelDb)
{
    Preset p = makeCategoryPreset (Category::Pad);
    p.meta.patchId = "test.level";
    p.data.host.arpEnabled = false;
    for (auto& fx : p.data.fx.proc) fx.enabled = false;
    for (auto& m : p.data.sound.matrix) m = ModSlot {};
    p.data.out.levelDb = levelDb;
    return p;
}
} // namespace

FM_TEST ("presetlevel", "preset.level: at the end of the table, versionHint 2, -24..+12 dB, default 0; the parameters before it unchanged")
{
    FmlumeAudioProcessor p;
    const auto& params = p.getParameters();
    static const char* const before[] = { "master.gainDb", "master.pan", "master.polyphony", "master.unison", "master.detune", "master.spread",
                                          "master.quality", "macro.1", "macro.2", "macro.3", "macro.4", "macro.5", "macro.6", "macro.7", "macro.8",
                                          "fx.bypassAll", "fx.quick.warmth", "fx.quick.width", "fx.quick.space", "fx.quick.echo",
                                          "arp.enabled", "tranceGate.enabled" };
    CHECK (params.size() == 23);
    for (int i = 0; i < 22 && i < params.size(); ++i)
    {
        auto* q = dynamic_cast<juce::RangedAudioParameter*> (params[i]);
        CHECK (q != nullptr && q->getParameterID() == before[i]);
        if (q != nullptr) CHECK (q->getVersionHint() == 1);
    }
    auto* level = dynamic_cast<juce::RangedAudioParameter*> (params[params.size() - 1]);
    CHECK (level != nullptr && level->getParameterID() == "preset.level");
    if (level == nullptr) return;
    CHECK (level->getVersionHint() == 2);
    CHECK (level->getName (64) == "Preset Level");
    CHECK (level->getNormalisableRange().start == -24.0f && level->getNormalisableRange().end == 12.0f);
    CHECK (std::fabs (level->convertFrom0to1 (level->getDefaultValue())) < 1e-6f);
    CHECK (level->isAutomatable());
    CHECK (level->getText (level->convertTo0to1 (-3.0f), 32) == "-3.0");
}

FM_TEST ("presetlevel", "A preset load sets Preset Level from the file and leaves Master Gain (OUT) where it was")
{
    FmlumeAudioProcessor p;
    setPlain (p, "master.gainDb", -7.5f);
    const float outBefore = plain (p, "master.gainDb");
    p.withModel ([] (PatchController& c) { c.loadPreset (plainPreset (-6.0f)); return 0; });
    CHECK (std::fabs (plain (p, "preset.level") + 6.0f) < 1e-4f);
    CHECK (plain (p, "master.gainDb") == outBefore);
    CHECK (! p.isPresetDirty());
    p.withModel ([] (PatchController& c) { c.loadPreset (plainPreset (2.5f)); return 0; });
    CHECK (std::fabs (plain (p, "preset.level") - 2.5f) < 1e-4f);
    CHECK (plain (p, "master.gainDb") == outBefore);
    // the same level as the one before, after the host moved it: the load still puts the file's value back
    setPlain (p, "preset.level", -10.0f);
    CHECK (p.isPresetDirty()); // moved away from the preset: edited, as a moved macro
    p.withModel ([] (PatchController& c) { c.loadPreset (plainPreset (2.5f)); return 0; });
    CHECK (std::fabs (plain (p, "preset.level") - 2.5f) < 1e-4f);
    CHECK (! p.isPresetDirty());
}

FM_TEST ("presetlevel", "Preset Level and OUT add up once: each moves the output by its own dB, the stored level is not applied twice")
{
    FmlumeAudioProcessor p;
    p.withModel ([] (PatchController& c) { c.loadPreset (plainPreset (0.0f)); return 0; });
    const double ref = heldNoteRmsDb (p);
    CHECK (ref > -60.0);
    setPlain (p, "preset.level", -6.0f);
    const double lower = heldNoteRmsDb (p);
    CHECK (std::fabs ((lower - ref) + 6.0) < 0.05);
    setPlain (p, "master.gainDb", -4.0f);
    const double both = heldNoteRmsDb (p);
    CHECK (std::fabs ((both - ref) + 10.0) < 0.05);
    // a preset with its own level: heard once (file level -6, OUT -4)
    FmlumeAudioProcessor q;
    q.withModel ([] (PatchController& c) { c.loadPreset (plainPreset (-6.0f)); return 0; });
    setPlain (q, "master.gainDb", -4.0f);
    CHECK (std::fabs ((heldNoteRmsDb (q) - ref) + 10.0) < 0.05);
    // the block size does not matter
    CHECK (std::fabs (heldNoteRmsDb (q, 37) - heldNoteRmsDb (q, 512)) < 0.05);
}

FM_TEST ("presetlevel", "Automation of Preset Level is followed in the audio without touching the patch or the stored host values")
{
    FmlumeAudioProcessor p;
    p.withModel ([] (PatchController& c) { c.loadPreset (plainPreset (0.0f)); return 0; });
    p.prepareToPlay (48000.0, 128);
    juce::AudioBuffer<float> buffer (2, 128);
    double peakEarly = 0.0, peakLate = 0.0;
    for (int b = 0; b < 600; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        if (b == 300) setPlain (p, "preset.level", -24.0f); // as a host writes automation: between blocks
        buffer.clear();
        p.processBlock (buffer, midi);
        for (int i = 0; i < 128; ++i)
        {
            const double s = std::fabs (buffer.getSample (0, i));
            if (b >= 200 && b < 300) peakEarly = std::max (peakEarly, s);
            if (b >= 500) peakLate = std::max (peakLate, s);
        }
    }
    CHECK (peakEarly > 0.01);
    CHECK (peakLate < peakEarly * 0.1); // -24 dB = 0.063
    CHECK (std::fabs (modelOf (p).data.out.levelDb) < 1e-6f || std::fabs (modelOf (p).data.out.levelDb + 24.0f) < 1e-4f);
}

FM_TEST ("presetlevel", "Saved with the sound: a project state and a saved preset keep the host value; a restore sets it back")
{
    FmlumeAudioProcessor a;
    a.withModel ([] (PatchController& c) { c.loadPreset (plainPreset (-3.0f)); return 0; });
    setPlain (a, "preset.level", -9.0f);
    setPlain (a, "master.gainDb", -2.0f);
    const auto saved = a.withModel ([&a] (PatchController& c) { return c.presetForSave (a.currentHostParams()); });
    CHECK (std::fabs (saved.data.out.levelDb + 9.0f) < 1e-4f);
    const auto state = stateOf (a);
    FmlumeAudioProcessor b;
    setPlain (b, "preset.level", 5.0f);
    restoreFrom (b, state);
    CHECK (b.takeStateError().isEmpty());
    CHECK (std::fabs (plain (b, "preset.level") + 9.0f) < 1e-4f);
    CHECK (std::fabs (plain (b, "master.gainDb") + 2.0f) < 1e-3f); // OUT is the project's: restored from the state, separately
    CHECK (std::fabs (modelOf (b).data.out.levelDb + 9.0f) < 1e-4f);
    // saved again without changes: the same bytes
    CHECK (stateOf (b) == stateOf (b));
    FmlumeAudioProcessor c;
    restoreFrom (c, stateOf (b));
    CHECK (stateOf (c) == stateOf (b));
}

FM_TEST ("presetlevel", "A state written before Preset Level was a parameter (only output.levelDb in the JSON) restores the level from the JSON")
{
    // a state as 0.1.x wrote it: the host values have no Preset Level; the sound's output block has the level
    PatchController pc;
    Preset preset = plainPreset (-4.5f);
    pc.loadPreset (preset);
    HostParams h = preset.data.host; // hasPresetLevel = false: nothing extra is written
    std::string json;
    CHECK (stateToJson (pc.presetForSave (h), h, json));
    CHECK (juce::String (json).contains ("\"levelDb\":-4.5"));
    CHECK (! juce::String (json).contains ("presetLevelDb"));
    juce::ValueTree tree ("FMLUME_STATE");
    tree.setProperty ("version", 1, nullptr);
    tree.setProperty ("json", juce::String (json), nullptr);
    juce::MemoryBlock blob;
    {
        juce::MemoryOutputStream out (blob, false);
        tree.writeToStream (out);
    }
    FmlumeAudioProcessor p;
    setPlain (p, "preset.level", 7.0f); // whatever the parameter held before
    restoreFrom (p, blob);
    CHECK (p.takeStateError().isEmpty());
    CHECK (std::fabs (plain (p, "preset.level") + 4.5f) < 1e-4f);
    CHECK (! p.isPresetDirty());
    // the written state is the old one's JSON: the level in the same place, no new key
    const juce::String again = juce::ValueTree::readFromData (stateOf (p).getData(), stateOf (p).getSize()).getProperty ("json").toString();
    CHECK (again.contains ("\"levelDb\":-4.5"));
    CHECK (! again.contains ("presetLevelDb"));
}

FM_TEST ("presetlevel", "Preset Level is not a modulation destination and master.level (the macro target) is unchanged")
{
    CHECK (paramIdToCode ("preset.level") < 0);
    CHECK (routeTargetFromId ("preset.level") < 0);
    const int masterLevel = paramIdToCode ("master.level");
    CHECK (masterLevel >= 0);
    if (masterLevel >= 0)
    {
        const auto& d = paramDesc (masterLevel);
        CHECK (d.min == 0.0f && d.max == 2.0f && d.def == 1.0f);
    }
}

FM_TEST ("presetlevel", "Sound Explorer: a candidate is heard at the same level in the preview and after Use; Use puts its level on the parameter")
{
    FmlumeAudioProcessor p;
    p.withModel ([] (PatchController& c) { c.loadPreset (plainPreset (-5.0f)); return 0; });
    setPlain (p, "preset.level", -8.0f); // the host moved it after the load
    CHECK (std::fabs (modelOf (p).data.out.levelDb + 8.0f) < 1e-4f); // the model follows the parameter
    p.withModel ([] (PatchController& c) { c.exploreSettings.strength = ExploreStrength::Wild; return c.explore(); });
    for (int i = 0; i < 400 && p.withModel ([] (PatchController& c) { c.pollExplore(); return c.exploreBusy(); }); ++i) juce::Thread::sleep (10);
    const auto cands = p.withModel ([] (PatchController& c) { return c.candidates(); });
    CHECK (! cands.empty());
    if (cands.empty()) return;
    int pick = 0; // the candidate whose level differs most from its parent's
    for (int i = 0; i < (int) cands.size(); ++i)
        if (std::fabs (cands[(size_t) i].data.out.levelDb + 8.0f) > std::fabs (cands[(size_t) pick].data.out.levelDb + 8.0f)) pick = i;
    p.prepareToPlay (48000.0, 256);
    p.withModel ([pick] (PatchController& c) { return c.preview (pick); });
    const double previewDb = heldNoteRmsDb (p, 256, false);
    p.withModel ([pick] (PatchController& c) { return c.useCandidate (pick); });
    CHECK (std::fabs (plain (p, "preset.level") - cands[(size_t) pick].data.out.levelDb) < 1e-3f);
    const double usedDb = heldNoteRmsDb (p, 256, false);
    fmtest::report (std::fabs (previewDb - usedDb) < 0.1, "preview and Use at the same level",
                    __FILE__, __LINE__, std::to_string (previewDb) + " / " + std::to_string (usedDb));
    CHECK (std::fabs (plain (p, "master.gainDb")) < 1e-3f); // OUT untouched (0 dB, up to its skewed range's rounding)
    std::printf ("    candidate level %+.1f dB against the parent's -8.0; preview %.2f dB, after Use %.2f dB\n",
                 cands[(size_t) pick].data.out.levelDb, previewDb, usedDb);
}
