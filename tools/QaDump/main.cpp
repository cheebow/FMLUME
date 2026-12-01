// fmlume-qa: development tool for maintenance work. Writes deterministic text records of what a
// host sees (parameter definitions, saved state, rendered audio, tempo sync), so two builds can be
// compared with diff. Uses only the processor's public, long-standing API, so the same file builds
// against an older source tree.
//
//   fmlume-qa <new output directory>        the directory must not exist yet (nothing is replaced)
//
// Run it with HOME pointing at an empty temporary folder: the processor reads the user preset folder.
#include "Plugin/PluginProcessor.h"
#include <cstdio>

namespace
{
struct QaPlayHead final : public juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setPpqPosition (ppq);
        p.setIsPlaying (playing);
        return p;
    }
};

// Two independent 64-bit FNV-1a style hashes over the raw sample bytes (no crypto module is linked).
juce::String hashOf (const std::vector<float>& l, const std::vector<float>& r)
{
    juce::uint64 a = 1469598103934665603ULL, b = 0x9e3779b97f4a7c15ULL;
    const auto feed = [&] (const std::vector<float>& v) {
        const auto* bytes = reinterpret_cast<const unsigned char*> (v.data());
        for (size_t i = 0; i < v.size() * sizeof (float); ++i)
        {
            a = (a ^ bytes[i]) * 1099511628211ULL;
            b = (b + bytes[i] + (b << 6) + (b >> 2)) * 0x100000001b3ULL ^ (b >> 29);
        }
    };
    feed (l);
    feed (r);
    return juce::String::toHexString ((juce::int64) a).paddedLeft ('0', 16) + juce::String::toHexString ((juce::int64) b).paddedLeft ('0', 16);
}

juce::String stateJson (FmlumeAudioProcessor& p)
{
    juce::MemoryBlock data;
    p.getStateInformation (data);
    const auto tree = juce::ValueTree::readFromData (data.getData(), data.getSize());
    return tree.getType().toString() + " version=" + tree.getProperty ("version").toString() + " " + tree.getProperty ("json").toString();
}

// The preset's own modification time etc. are part of the JSON and identical between builds.
struct Render
{
    double sampleRate = 48000.0;
    int prepareBlock = 256;
    std::vector<int> blocks { 256 };   // cycled
    double bpm = 0.0;                  // 0 = no transport
    double seconds = 3.0;
};

juce::String render (FmlumeAudioProcessor& p, const Render& cfg)
{
    QaPlayHead head;
    head.bpm = cfg.bpm > 0.0 ? cfg.bpm : 120.0;
    head.playing = cfg.bpm > 0.0;
    if (cfg.bpm > 0.0) p.setPlayHead (&head);
    const int total = (int) (cfg.seconds * cfg.sampleRate);
    std::vector<float> outL, outR;
    outL.reserve ((size_t) total);
    outR.reserve ((size_t) total);

    struct Ev { int at; juce::MidiMessage m; };
    const auto at = [&] (double s) { return (int) (s * cfg.sampleRate); };
    std::vector<Ev> evs {
        { 1000, juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100) }, { 1000, juce::MidiMessage::noteOn (1, 52, (juce::uint8) 90) },
        { 1003, juce::MidiMessage::noteOn (1, 55, (juce::uint8) 80) },
        { at (0.4), juce::MidiMessage::controllerEvent (1, 1, 90) }, { at (0.5), juce::MidiMessage::pitchWheel (1, 10000) },
        { at (0.7), juce::MidiMessage::pitchWheel (1, 8192) },
        { at (1.0), juce::MidiMessage::noteOff (1, 48) }, { at (1.0), juce::MidiMessage::noteOff (1, 52) }, { at (1.0) + 7, juce::MidiMessage::noteOff (1, 55) },
        { at (1.2), juce::MidiMessage::noteOn (1, 72, (juce::uint8) 127) }, { at (1.6), juce::MidiMessage::noteOff (1, 72) },
        { at (1.7), juce::MidiMessage::controllerEvent (1, 1, 0) },
    };
    int pos = 0, blockIndex = 0;
    size_t next = 0;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    while (pos < total)
    {
        const int n = juce::jmin (cfg.blocks[(size_t) (blockIndex++ % (int) cfg.blocks.size())], total - pos);
        buffer.setSize (2, n, false, false, true);
        buffer.clear();
        midi.clear();
        while (next < evs.size() && evs[next].at < pos + n) { midi.addEvent (evs[next].m, evs[next].at - pos); ++next; }
        p.processBlock (buffer, midi);
        outL.insert (outL.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + n);
        outR.insert (outR.end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + n);
        pos += n;
        head.ppq += (double) n / cfg.sampleRate * head.bpm / 60.0;
    }
    p.setPlayHead (nullptr);
    double sum = 0.0;
    float peak = 0.0f;
    for (size_t i = 0; i < outL.size(); ++i)
    {
        sum += (double) outL[i] * outL[i] + (double) outR[i] * outR[i];
        peak = juce::jmax (peak, std::abs (outL[i]), std::abs (outR[i]));
    }
    return hashOf (outL, outR) + " peak=" + juce::String (peak, 6) + " rms=" + juce::String (std::sqrt (sum / (double) juce::jmax<size_t> (1, 2 * outL.size())), 6);
}

bool writeNew (const juce::File& dir, const juce::String& name, const juce::String& text)
{
    const auto f = dir.getChildFile (name);
    if (f.exists()) return false;
    return f.replaceWithText (text, false, false, "\n");
}
} // namespace

int main (int argc, char** argv)
{
    if (argc != 2 || argv[1][0] == '-')
    {
        std::printf ("usage: fmlume-qa <new output directory>\n");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI gui;
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1]));
    if (dir.exists()) { std::printf ("%s exists already: choose a new directory\n", dir.getFullPathName().toRawUTF8()); return 2; }
    if (dir.createDirectory().failed()) { std::printf ("cannot create the output directory\n"); return 1; }

    // ---- parameter definitions
    {
        FmlumeAudioProcessor p;
        juce::String t;
        t << "name=" << p.getName() << " latency(not prepared)=" << p.getLatencySamples() << " tail=" << p.getTailLengthSeconds()
          << " midiIn=" << (int) p.acceptsMidi() << " midiOut=" << (int) p.producesMidi() << " programs=" << p.getNumPrograms() << "\n";
        int index = 0;
        for (auto* raw : p.getParameters())
        {
            auto* q = dynamic_cast<juce::RangedAudioParameter*> (raw);
            if (q == nullptr) { t << index++ << " (not ranged)\n"; continue; }
            const auto& range = q->getNormalisableRange();
            t << index++ << " id=" << q->getParameterID() << " version=" << q->getVersionHint() << " name=" << q->getName (64) << " label=" << q->getLabel()
              << " range=" << juce::String (range.start, 6) << ".." << juce::String (range.end, 6) << " interval=" << juce::String (range.interval, 6)
              << " skew=" << juce::String (range.skew, 6) << " default=" << juce::String (q->getDefaultValue(), 7)
              << " steps=" << q->getNumSteps() << " discrete=" << (int) q->isDiscrete() << " boolean=" << (int) q->isBoolean()
              << " automatable=" << (int) q->isAutomatable() << " meta=" << (int) q->isMetaParameter() << " category=" << (int) q->getCategory() << " text=";
            for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) t << "[" << q->getText (v, 32) << "]";
            t << " plain=";
            for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) t << juce::String (q->convertFrom0to1 (v), 6) << ",";
            t << " parse=";
            for (const char* s : { "0", "1", "50", "-6", "12.5", "100" }) t << juce::String (q->getValueForText (s), 6) << ",";
            t << "\n";
        }
        writeNew (dir, "parameters.txt", t);
    }

    // ---- state of every factory preset, its round trip, and renders
    juce::String states, renders, tempo, list;
    int roundTripFailures = 0;
    int count = 0;
    {
        FmlumeAudioProcessor probe;
        count = (int) probe.presetManager().entries().size();
        states << "default: " << stateJson (probe) << "\n";
    }
    const auto fixtures = dir.getChildFile ("state-blobs");
    fixtures.createDirectory();
    for (int i = 0; i < count; ++i)
    {
        juce::String name;
        {
            FmlumeAudioProcessor p;
            const auto& e = p.presetManager().entries()[(size_t) i];
            if (! e.factory) continue;
            name = juce::String::fromUTF8 (e.name.c_str());
            list << i << " " << juce::String::fromUTF8 (e.id.c_str()) << " " << name << "\n";
            const auto err = p.loadPresetIndex (i);
            if (err.isNotEmpty()) { states << i << " " << name << " LOAD FAILED " << err << "\n"; continue; }
            const auto json = stateJson (p);
            states << i << " " << name << ": " << json << "\n";
            juce::MemoryBlock blob;
            p.getStateInformation (blob);
            if (i % 19 == 0) fixtures.getChildFile ("preset-" + juce::String (i).paddedLeft ('0', 3) + ".bin").replaceWithData (blob.getData(), blob.getSize());
            FmlumeAudioProcessor q;
            q.setStateInformation (blob.getData(), (int) blob.getSize());
            if (stateJson (q) != json) { ++roundTripFailures; states << "  ROUND TRIP DIFFERS for " << name << "\n"; }
        }
        const auto fresh = [i] (double sr, int block) {
            auto p = std::make_unique<FmlumeAudioProcessor>();
            p->loadPresetIndex (i);
            p->setPlayConfigDetails (0, 2, sr, block);
            p->prepareToPlay (sr, block);
            return p;
        };
        {
            Render a;                                              // plain
            Render b; b.sampleRate = 44100.0; b.prepareBlock = 512; b.blocks = { 37, 512, 1, 64, 128, 7 }; // variable blocks
            Render c; c.sampleRate = 96000.0; c.prepareBlock = 64; c.blocks = { 64 };
            Render d; d.prepareBlock = 32; d.blocks = { 2048 };  // larger than prepared
            renders << i << " " << name;
            for (const Render* r : { &a, &b, &c, &d })
            {
                auto p = fresh (r->sampleRate, r->prepareBlock);
                renders << " | " << render (*p, *r);
            }
            renders << "\n";
        }
        tempo << i << " " << name;
        for (double bpm : { 90.0, 120.0, 140.0, 174.0 })
            for (const std::vector<int>& blocks : { std::vector<int> { 64 }, std::vector<int> { 512 }, std::vector<int> { 37, 128, 1, 64, 26 } })
            {
                Render r;
                r.bpm = bpm;
                r.blocks = blocks;
                r.prepareBlock = 512;
                r.seconds = 2.5;
                auto p = fresh (r.sampleRate, r.prepareBlock);
                tempo << " | " << (int) bpm << "/" << blocks[0] << " " << render (*p, r).upToFirstOccurrenceOf (" ", false, false);
            }
        tempo << "\n";
    }
    states << "round trip failures: " << roundTripFailures << "\n";
    writeNew (dir, "presets.txt", list);
    writeNew (dir, "states.txt", states);
    writeNew (dir, "renders.txt", renders);
    writeNew (dir, "tempo.txt", tempo);
    std::printf ("wrote %s (%d presets, %d round-trip failures)\n", dir.getFullPathName().toRawUTF8(), count, roundTripFailures);
    return roundTripFailures == 0 ? 0 : 1;
}
