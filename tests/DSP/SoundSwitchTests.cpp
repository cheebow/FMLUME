// The first note after the whole sound was replaced while nothing was sounding (preset switch,
// restored project state), compared with an engine that had that sound from the start.
// See docs/MAINTENANCE_REPORT.md "音色切り替え・状態復元直後の発音".
#include "TestFramework.h"
#include "TestUtil.h"
#include "Presets/PresetManager.h"
#include <cstdlib>
#include <string>

using namespace fmlume;
using namespace fmtest;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBlock = 64;
constexpr float kSilence = 1.0e-7f; // -140 dBFS: far below anything that could colour the next note

struct Run
{
    SynthEngine e;
    HostParams h;
    TransportInfo tr;
    std::vector<float> l, r;
    long rendered = 0;
    float lastPeak = 0.0f;
    Run() { e.prepare (kSr, kBlock); l.resize (kBlock); r.resize (kBlock); }
    // replaced = what the plug-in does for a preset load / restored state (tells the engine); false = 0.1.0
    void set (const Preset& p, bool replaced = true) { e.setPatch (p.data, true); h = p.data.host; if (replaced) e.soundReplaced(); }
    // renders n samples (a multiple of the block), optionally with one event at the start; returns the peak
    float render (long n, const MidiEvent* ev = nullptr, std::vector<float>* capture = nullptr)
    {
        float pk = 0.0f;
        for (long done = 0; done < n; done += kBlock)
        {
            e.process (l.data(), r.data(), kBlock, ev, ev != nullptr && done == 0 ? 1 : 0, h, tr);
            for (int i = 0; i < kBlock; ++i) pk = std::max (pk, std::max (std::fabs (l[(size_t) i]), std::fabs (r[(size_t) i])));
            if (capture != nullptr) { capture->insert (capture->end(), l.begin(), l.end()); capture->insert (capture->end(), r.begin(), r.end()); }
            rendered += kBlock;
        }
        return pk;
    }
    // Plays a note on the current sound and releases it; then renders silence.
    void play()
    {
        MidiEvent on = noteOn (60, 110), off = noteOff (60);
        render (24000, &on);
        render (kBlock, &off);
    }
    // renders until no voice is left and the output has been silent for half a second (at most 40 s); false if that never happened
    bool waitForSilence()
    {
        for (int i = 0; i < 80; ++i)
        {
            lastPeak = render (24000);
            if (lastPeak < kSilence && e.getActiveVoiceCount() == 0) return true;
        }
        return false;
    }
};

// Does the sound have parts that run on while no key is down, or random ones (and so depend on what
// was played before, whatever the sound was)? Free-running operators, LFOs that a key does not
// restart, random LFO shapes, a random arpeggio.
bool freeRunning (const Preset& p)
{
    const auto& e = p.data.sound.engine;
    for (const auto& op : e.operators) if (op.enabled && ! op.keySync) return true;
    for (const auto& l : e.lfo) if (! l.retrig || l.shape == LfoShape::RandomSmooth) return true;
    // An LFO in the matrix: its value is taken at control rate, so for up to one control interval
    // (0.7 ms) after a key the value from before the restart is used. Routed to pitch that leaves a
    // constant phase offset in the note (same level, same sound, other samples).
    for (const auto& m : p.data.sound.matrix)
        if (m.enabled && m.depth != 0.0f && (m.source == ModSource::LFO1 || m.source == ModSource::LFO2)) return true;
    // Portamento glides from the last note that was played, whatever played it (an arpeggio of
    // the previous sound ends on another note than the key).
    if (p.data.perf.portamento > 0.0f) return true;
    return p.data.host.arpEnabled && p.data.perf.arp.mode == ArpMode::Random;
}

struct Diff { double headDb = 0.0, peakDb = 0.0, headMaxRel = 0.0; bool identical = true, same = true; };
// `a`, `b`: interleaved-by-block captures of the note. Level difference of the first 30 ms, and how far the peak of a exceeds b's.
Diff compare (const std::vector<float>& a, const std::vector<float>& b)
{
    Diff d;
    d.identical = a == b;
    const size_t head = (size_t) (0.030 * kSr) * 2;
    const double ra = rms (a, 0, head), rb = rms (b, 0, head);
    d.headDb = (ra < 1.0e-9 && rb < 1.0e-9) ? 0.0 : 20.0 * std::log10 ((ra + 1.0e-9) / (rb + 1.0e-9));
    const double pa = peak (a), pb = peak (b);
    double m = 0.0;
    for (size_t i = 0; i < head && i < a.size() && i < b.size(); ++i) m = std::max (m, (double) std::fabs (a[i] - b[i]));
    d.headMaxRel = m / std::max (1.0e-9, std::max (pa, pb)); // largest sample difference in the first 30 ms, relative to the note's peak
    // "the same": within -100 dB of the peak (what is left of two different inaudible tails)
    double all = 0.0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) all = std::max (all, (double) std::fabs (a[i] - b[i]));
    d.same = a.size() == b.size() && all <= 1.0e-5 * std::max (1.0e-9, std::max (pa, pb));
    d.peakDb = 20.0 * std::log10 ((pa + 1.0e-9) / (pb + 1.0e-9));
    return d;
}

std::vector<Preset> factory()
{
    PresetManager pm;
    pm.loadFactoryDirectory (std::string (FMLUME_SOURCE_DIR) + "/Resources/Presets");
    std::vector<Preset> all;
    for (int i = 0; i < (int) pm.entries().size(); ++i) { Preset p; if (pm.load (i, p)) all.push_back (p); }
    return all;
}
// Previous sounds: as different as they come (an arpeggio with effects, a pad with a long reverb, a bass, an effect sound).
std::vector<int> previousSounds (const std::vector<Preset>& all, int howMany)
{
    std::vector<int> previous;
    for (Category c : { Category::Arp, Category::Pad, Category::Bass, Category::SFX })
        for (int i = 0; i < (int) all.size(); ++i) if (all[(size_t) i].meta.category == c) { previous.push_back (i); break; }
    previous.resize ((size_t) std::min (howMany, (int) previous.size()));
    return previous;
}
Preset withoutFx (Preset p)
{
    for (auto& proc : p.data.fx.proc) proc.enabled = false;
    return p;
}
// FMLUME_SOUNDSWITCH_FULL=1: every factory preset and four previous sounds (minutes). Default: a sample.
bool fullRun() { return std::getenv ("FMLUME_SOUNDSWITCH_FULL") != nullptr; }

struct Tally
{
    int cases = 0, identical = 0, same = 0, over1Percent = 0;
    double worstHead = 0.0, worstPeak = 0.0, worstRel = 0.0;
    std::string worst;
    void add (const Diff& d, const std::string& name)
    {
        ++cases;
        if (d.identical) ++identical;
        if (d.same) ++same;
        if (d.headMaxRel > 0.01) ++over1Percent;
        if (std::fabs (d.headDb) > std::fabs (worstHead)) { worstHead = d.headDb; worst = name; }
        worstPeak = std::max (worstPeak, d.peakDb);
        worstRel = std::max (worstRel, d.headMaxRel);
    }
    void print (const char* label) const
    {
        std::printf ("    %-34s %4d / %4d the same (within -100 dB; %d bit-identical), sample difference > 1 %% of the peak in %4d (worst %.3f %%), first 30 ms level %+.2f dB (%s), peak %+.2f dB\n",
                     label, same, cases, identical, over1Percent, worstRel * 100.0, worstHead, worst.c_str(), worstPeak);
    }
};

// X: `previous` was played and fell silent, then `target` replaced it, then (after `gap`) a key.
// Y: the same keys and the same silence with `target` all along (set again at the same moment, so
//    both start a new patch generation there). What differs between X and Y comes from the previous sound.
// `tellEngine`: whether the replacement is announced (soundReplaced), as the plug-in does; false = as 0.1.0.
bool switchVersusAlways (const Preset& previous, const Preset& target, long gap, bool tellEngine, Diff& out)
{
    MidiEvent on = noteOn (60, 100);
    Run x;
    x.set (previous, false);
    x.play();
    if (! x.waitForSilence()) return false;
    Run y;
    y.set (target, false);
    y.play();
    y.render (x.rendered - y.rendered);
    if (y.render (24000) >= kSilence || y.e.getActiveVoiceCount() != 0) return false; // the target itself rings longer than that
    x.render (24000);
    x.set (target, tellEngine);
    y.set (target, tellEngine);
    if (gap > 0) { x.render (gap); y.render (gap); }
    std::vector<float> a, b;
    x.render (48000, &on, &a);
    y.render (48000, &on, &b);
    out = compare (a, b);
    return true;
}
} // namespace

FM_TEST ("soundswitch", "After a silent switch the first note starts with the new sound's own filter, not the previous sound's (D-065)")
{
    const auto all = factory();
    CHECK (all.size() >= 100);
    const int step = fullRun() ? 1 : 5;
    const auto previous = previousSounds (all, fullRun() ? 4 : 2);
    // The gap between the switch and the key does not matter: the filter does not run while idle.
    const long gaps[] = { 512, 9600, 96000 };
    Tally fixed[3], asBefore[3], withFx[3];
    int skipped = 0;
    for (int prev : previous)
        for (int t = 0; t < (int) all.size(); t += step)
        {
            if (t == prev || freeRunning (all[(size_t) t])) continue; // free-running parts depend on history by design
            const std::string name = all[(size_t) prev].meta.displayName + " -> " + all[(size_t) t].meta.displayName;
            for (int g = 0; g < 3; ++g)
            {
                Diff d;
                // without effects: nothing but the voice path, which must then be exactly the same
                if (switchVersusAlways (all[(size_t) prev], withoutFx (all[(size_t) t]), gaps[g], true, d))
                {
                    fixed[g].add (d, name);
                    if (! d.same) std::printf ("      differs: %s  %.3g of the peak\n", name.c_str(), d.headMaxRel);
                }
                else ++skipped;
                if (switchVersusAlways (all[(size_t) prev], withoutFx (all[(size_t) t]), gaps[g], false, d)) asBefore[g].add (d, name);
                // the factory sound as it is (the effects keep their own, unchanged transition)
                if (g > 0 && switchVersusAlways (all[(size_t) prev], all[(size_t) t], gaps[g], true, d)) withFx[g].add (d, name);
            }
        }
    for (int g = 0; g < 3; ++g)
    {
        const std::string gap = "gap " + std::to_string (gaps[g] * 1000 / 48000) + " ms";
        fixed[g].print ((gap + ", no FX:").c_str());
        asBefore[g].print ((gap + ", no FX, as 0.1.0:").c_str());
        if (g > 0) withFx[g].print ((gap + ", with FX:").c_str());
        CHECK (fixed[g].cases >= 20);
        CHECK (fixed[g].same == fixed[g].cases);                    // the sound it would always have been
        CHECK (asBefore[g].over1Percent >= asBefore[g].cases / 8);  // (control: 0.1.0 let the previous filter setting through)
        // ("with FX" is a measurement only: the modulation inside chorus, phaser, flanger and reverb
        //  runs on while idle, by design, so those sounds depend on how long what was running before.)
    }
    std::printf ("    %d skipped (not silent within 40 s)\n", skipped);
}

FM_TEST ("soundswitch", "While anything sounds, and for edits, nothing changes: the announcement only matters when the voice path is idle")
{
    const auto all = factory();
    const auto previous = previousSounds (all, 3);
    const int step = fullRun() ? 3 : 12;
    int cases = 0, same = 0;
    // moment of the switch: key held / just released (release tail) / 0.1 s into silence (voice tail not yet run out)
    for (int moment = 0; moment < 3; ++moment)
        for (int prev : previous)
            for (int t = 1; t < (int) all.size(); t += step)
            {
                std::vector<float> out[2];
                for (int tell = 0; tell < 2; ++tell)
                {
                    Run x;
                    x.set (all[(size_t) prev], false);
                    MidiEvent on = noteOn (57, 100), off = noteOff (57), on2 = noteOn (64, 100);
                    x.render (9600, &on);
                    if (moment >= 1) x.render (kBlock, &off);
                    if (moment == 2)
                    {
                        // wait until no voice is left, then 0.1 s more: inside the 0.25 s tail of the voice path
                        for (int i = 0; i < 4000 && x.e.getActiveVoiceCount() > 0; ++i) x.render (kBlock);
                        x.render (4800);
                    }
                    x.set (all[(size_t) t], tell == 1);
                    x.render (kBlock * 4, nullptr, &out[tell]);
                    x.render (24000, &on2, &out[tell]);
                }
                ++cases;
                if (out[0] == out[1]) ++same;
            }
    std::printf ("    %d / %d switches while sounding render exactly as without the announcement\n", same, cases);
    CHECK (cases >= 30);
    CHECK (same == cases);
}

FM_TEST ("soundswitch", "Free-running parts are not touched: reloading the same sound while idle changes no sample; neither does a load before the first block")
{
    const auto all = factory();
    const int step = fullRun() ? 1 : 4;
    int cases = 0, same = 0, identical = 0, free = 0, allocations = 0;
    double worst = 0.0;
    for (int t = 0; t < (int) all.size(); t += step)
    {
        // every sound, also those with free-running LFOs / operators, tempo-synced gates and arpeggios
        std::vector<float> out[2];
        for (int tell = 0; tell < 2; ++tell)
        {
            Run x;
            x.tr.valid = true; x.tr.bpm = 126.0;
            x.set (all[(size_t) t], false);
            x.play();
            if (! x.waitForSilence()) { out[0].clear(); out[1].clear(); break; }
            x.set (all[(size_t) t], tell == 1); // the same sound again (a project state restored over itself)
            MidiEvent on = noteOn (60, 100);
            {
                AllocationScope scope;
                x.render (kBlock, &on); // the block in which the engine acts on the announcement
                allocations += scope.count();
            }
            x.render (4800 - kBlock);              // the first 100 ms: where a filter whose cutoff is modulated may start differently
            x.render (48000, nullptr, &out[tell]); // from then on
        }
        if (out[0].empty()) continue;
        ++cases;
        free += freeRunning (all[(size_t) t]) ? 1 : 0;
        if (out[0] == out[1]) ++identical;
        // An LFO, operator or clock moved by the announcement would stay apart for good.
        const double pk = std::max (peak (out[0]), peak (out[1]));
        const double diff = maxAbsDiff (out[0], out[1]);
        worst = std::max (worst, diff / std::max (1.0e-9, pk));
        if (diff <= 1.0e-2 * std::max (1.0e-9, pk)) ++same; // (a resonant filter swept by an LFO takes a while to forget how it started)
        else std::printf ("      differs after 100 ms: %s (%.3g of the peak)\n", all[(size_t) t].meta.displayName.c_str(), diff / std::max (1.0e-9, pk));
    }
    std::printf ("    reload while idle: after 100 ms %d / %d within 1 %% of the peak (worst %.2g), %d bit-identical; %d of the sounds have free-running parts\n",
                 same, cases, worst, identical, free);
    CHECK (cases >= 20 && free >= 3);
    CHECK (same == cases); // LFO and operator phases, the clock, the gate: all where they were
    CHECK (allocations == 0);

    // A sound loaded before the first block (a project opened and played: the usual order) is
    // rendered exactly as before, announced or not.
    cases = same = 0;
    for (int t = 0; t < (int) all.size(); t += step)
    {
        std::vector<float> out[2];
        for (int tell = 0; tell < 2; ++tell)
        {
            Run x;
            x.set (all[(size_t) 0], false);
            x.set (all[(size_t) t], tell == 1);
            MidiEvent on = noteOn (60, 100);
            x.render (24000, &on, &out[tell]);
        }
        ++cases;
        if (out[0] == out[1]) ++same;
    }
    CHECK (same == cases);
}
