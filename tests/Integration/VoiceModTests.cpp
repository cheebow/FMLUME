// Voice modulation 0.2.0 (docs/DECISIONS.md D-082): Voice Velocity, Voice Key Track, Voice LFO and Voice Mod
// Envelope, computed for every note; per-voice destinations; voice sources on the global side (the newest note);
// indirect loops; storage that earlier versions still read.
#include "TestFramework.h"
#include "TestUtil.h"
#include "Core/Json.h"
#include "Core/PatchCompiler.h"
#include "Core/Templates.h"
#include "Presets/PresetSerializer.h"

using namespace fmtest;

namespace
{
constexpr double kSr = 48000.0;

// Two operators, 2 > 1, no filter and no effects: the voices add up linearly (for the chord tests).
PatchData plainPair()
{
    PatchData d = makeInitPatchData();
    auto& e = d.sound.engine;
    e.operators[0] = makeOp (2.0f, 0.8f, 0.001f, 0.5f, 1.0f, 0.2f, 0.0f);
    e.operators[1] = makeOp (1.0f, 0.5f, 0.001f, 0.5f, 1.0f, 0.2f, 1.0f);
    for (auto& op : e.operators) { op.velocityToLevel = 0.0f; op.velocityToIndex = 0.0f; }
    addEdge (e, 0, 1, 2.0f);
    e.filter.type = FilterType::Off;
    for (auto& p : d.fx.proc) p.enabled = false;
    return d;
}

ModSlot route (ModSource s, int target, float depth, RoutePolarity p = RoutePolarity::Auto)
{
    ModSlot m;
    m.source = s;
    m.target = (int16_t) target;
    m.depth = depth;
    m.enabled = true;
    m.polarity = p;
    return m;
}

Rendered render (const PatchData& d, const std::vector<NoteEvent>& seq, double seconds, int block = 256, HostParams h = {})
{
    SynthEngine e;
    e.prepare (kSr, block);
    CHECK (e.setPatch (d));
    return renderSeq (e, kSr, block, seconds, seq, h);
}

std::vector<float> sum (const std::vector<float>& a, const std::vector<float>& b)
{
    std::vector<float> s (a.size());
    for (size_t i = 0; i < a.size(); ++i) s[i] = a[i] + b[i];
    return s;
}

bool routeEmpty (const ModSlot& m) { return m.source == ModSource::None && m.target < 0 && ! m.enabled; }

std::string toJson (const Preset& p)
{
    std::string s, err;
    CHECK (presetToJson (p, s, &err));
    return s;
}
} // namespace

FM_TEST ("integration", "Voice mod: the new sources, Voice LFO and Voice Mod Envelope are saved, and only when used")
{
    Preset p = makeInitPreset();
    p.data = plainPair();
    std::string plain = toJson (p);
    CHECK (plain.find ("voiceLfo") == std::string::npos);
    CHECK (plain.find ("voiceModEnv") == std::string::npos);
    CHECK (plain.find ("voiceVelocity") == std::string::npos);

    auto& m = p.data.sound.matrix;
    m[0] = route (ModSource::VoiceVelocity, pc::op (0, kOpLevel), 0.5f);
    m[1] = route (ModSource::VoiceKeytrack, pc::edge (0, 1), -0.2f);
    m[9] = route (ModSource::VoiceLFO, pc::pitch, 0.02f, RoutePolarity::Bipolar);
    m[10] = route (ModSource::VoiceModEnv, pc::filterCutoff, 0.3f);
    p.data.sound.engine.voiceLfo = { LfoShape::Triangle, true, 3.0f, 12, 0.25f, false };
    p.data.sound.engine.voiceModEnv = { 0.02f, 0.4f, 0.2f, 0.6f };
    const std::string text = toJson (p);
    CHECK (text.find ("\"voiceVelocity\"") != std::string::npos && text.find ("\"voiceKeytrack\"") != std::string::npos);
    CHECK (text.find ("\"voiceLfo\"") != std::string::npos && text.find ("\"voiceModEnv\"") != std::string::npos);
    Preset q;
    std::string err;
    CHECK (presetFromJson (text, q, &err));
    for (int j : { 0, 1, 9, 10 })
    {
        CHECK (q.data.sound.matrix[(size_t) j].source == m[(size_t) j].source);
        CHECK (q.data.sound.matrix[(size_t) j].target == m[(size_t) j].target);
    }
    const auto& l = q.data.sound.engine.voiceLfo;
    CHECK (l.shape == LfoShape::Triangle && l.sync && l.rateHz == 3.0f && l.syncDiv == 12 && l.phase == 0.25f && ! l.retrig);
    const auto& ve = q.data.sound.engine.voiceModEnv;
    CHECK (ve.a == 0.02f && ve.d == 0.4f && ve.s == 0.2f && ve.r == 0.6f);
    CHECK (toJson (q) == text);
}

FM_TEST ("integration", "Voice mod: a version that does not know a voice source opens the sound with that route empty")
{
    // FMLUME 0.1.x and the 0.2.0 Mod Matrix read an unknown source name this way (an empty route and a
    // warning); a voice route in 9-16 is in "matrixExtra", which 0.1.x does not read at all.
    Preset p = makeInitPreset();
    p.data = plainPair();
    p.data.sound.matrix[2] = route (ModSource::VoiceVelocity, pc::op (0, kOpLevel), 0.5f);
    p.data.sound.matrix[3] = route (ModSource::LFO1, pc::pan, 0.3f);
    std::string text = toJson (p);
    const auto at = text.find ("\"voiceVelocity\"");
    CHECK (at != std::string::npos);
    text.replace (at, std::string ("\"voiceVelocity\"").size(), "\"aFutureSource\"");
    Preset q;
    std::string err;
    std::vector<std::string> warnings;
    CHECK (presetFromJson (text, q, &err, &warnings));
    CHECK (routeEmpty (q.data.sound.matrix[2]));
    CHECK (q.data.sound.matrix[3].enabled && q.data.sound.matrix[3].source == ModSource::LFO1);
    CHECK (! warnings.empty());
}

FM_TEST ("integration", "Voice mod: in a chord, Voice Velocity and Voice Key Track act on each note by itself")
{
    const std::vector<NoteEvent> chord { { 0.0, noteOn (48, 25) }, { 0.0, noteOn (67, 127) }, { 0.5, noteOff (48) }, { 0.5, noteOff (67) } };
    const std::vector<NoteEvent> low { { 0.0, noteOn (48, 25) }, { 0.5, noteOff (48) } };
    const std::vector<NoteEvent> high { { 0.0, noteOn (67, 127) }, { 0.5, noteOff (67) } };
    for (int k = 0; k < 2; ++k)
    {
        PatchData d = plainPair();
        if (k == 0) d.sound.matrix[0] = route (ModSource::VoiceVelocity, pc::op (1, kOpLevel), -0.8f);
        else d.sound.matrix[12] = route (ModSource::VoiceKeytrack, pc::edge (0, 1), 0.5f);
        const auto c = render (d, chord, 0.7), a = render (d, low, 0.7), b = render (d, high, 0.7);
        // each voice is exactly what it is alone: the chord is the sum of the two notes
        const double diff = std::max (maxAbsDiff (c.l, sum (a.l, b.l)), maxAbsDiff (c.r, sum (a.r, b.r)));
        if (! (diff < 1.0e-5)) std::printf ("    case %d: chord differs from the sum by %g\n", k, diff);
        CHECK (diff < 1.0e-5);
        // the same route from the global source (the last note) does not: both notes get one value
        PatchData g = d;
        for (auto& m : g.sound.matrix)
        {
            if (m.source == ModSource::VoiceVelocity) m.source = ModSource::Velocity;
            if (m.source == ModSource::VoiceKeytrack) m.source = ModSource::Keytrack;
        }
        const auto gc = render (g, chord, 0.7), ga = render (g, low, 0.7), gb = render (g, high, 0.7);
        CHECK (maxAbsDiff (gc.l, sum (ga.l, gb.l)) > 1.0e-3);
    }
}

FM_TEST ("integration", "Voice mod: a single note sounds the same through the voice source as through the global one")
{
    // One note: Velocity (the last note) and Voice Velocity have the same value; only the first moment differs
    // (a voice starts at its own value, the shared ramp glides there over 4 ms).
    PatchData v = plainPair(), g = plainPair();
    v.sound.matrix[0] = route (ModSource::VoiceVelocity, pc::op (0, kOpLevel), -0.6f);
    g.sound.matrix[0] = route (ModSource::Velocity, pc::op (0, kOpLevel), -0.6f);
    const std::vector<NoteEvent> seq { { 0.0, noteOn (57, 64) }, { 0.4, noteOff (57) } };
    const auto rv = render (v, seq, 0.6), rg = render (g, seq, 0.6);
    double late = 0.0;
    for (size_t i = (size_t) (0.05 * kSr); i < rv.l.size(); ++i) late = std::max (late, (double) std::fabs (rv.l[i] - rg.l[i]));
    CHECK (late < 1.0e-4);
    // and it is not the untouched sound (the route works)
    const auto r0 = render (plainPair(), seq, 0.6);
    CHECK (maxAbsDiff (rv.l, r0.l) > 1.0e-2);
}

FM_TEST ("integration", "Voice mod: Voice Mod Envelope starts at each note, releases with it, keeps running in legato")
{
    PatchData d = plainPair();
    d.sound.engine.voiceModEnv = { 0.05f, 0.2f, 0.5f, 0.1f };
    d.sound.matrix[0] = route (ModSource::VoiceModEnv, pc::edge (0, 1), 0.4f);
    SynthEngine e;
    e.prepare (kSr, 480);
    CHECK (e.setPatch (d));
    std::vector<float> l (480), r (480);
    std::vector<float> env;
    auto block = [&] (std::vector<MidiEvent> ev) {
        e.process (l.data(), r.data(), 480, ev.data(), (int) ev.size(), {}, {});
        env.push_back (e.getLiveSource (ModSource::VoiceModEnv));
    };
    block ({ noteOn (60, 100) });
    for (int i = 0; i < 39; ++i) block ({});        // 0.4 s: attack, decay to sustain
    CHECK (env[1] < 0.6f);                         // still rising after 20 ms (5 ms smoothing of the shown value)
    CHECK_NEAR (env.back(), 0.5f, 0.03f);
    block ({ noteOn (64, 100) });                   // a second note: newest voice, its envelope starts at 0
    CHECK (env.back() < 0.35f);
    for (int i = 0; i < 20; ++i) block ({});
    CHECK_NEAR (env.back(), 0.5f, 0.03f);
    block ({ noteOff (64) });
    for (int i = 0; i < 10; ++i) block ({});        // 0.1 s release (-60 dB): the newest voice's envelope is gone
    CHECK (env.back() < 0.05f);

    // mono legato: the second note does not restart the envelope; mono without legato does
    for (bool legato : { true, false })
    {
        PatchData m = d;
        m.perf.mono = true;
        m.perf.legato = legato;
        SynthEngine em;
        em.prepare (kSr, 480);
        CHECK (em.setPatch (m));
        MidiEvent on1 = noteOn (60, 100), on2 = noteOn (62, 100);
        for (int i = 0; i < 30; ++i) em.process (l.data(), r.data(), 480, &on1, i == 0 ? 1 : 0, {}, {});
        const float before = em.getLiveSource (ModSource::VoiceModEnv);
        em.process (l.data(), r.data(), 480, &on2, 1, {}, {});
        em.process (l.data(), r.data(), 480, nullptr, 0, {}, {});
        const float after = em.getLiveSource (ModSource::VoiceModEnv);
        if (legato) CHECK (std::fabs (after - before) < 0.02f); // sustain goes on
        else CHECK (after > before + 0.1f);                     // a new attack from where it was
    }
}

FM_TEST ("integration", "Voice mod: a reused (stolen) voice starts its voice sources again")
{
    PatchData d = plainPair();
    d.sound.engine.voiceModEnv = { 0.2f, 0.2f, 1.0f, 0.3f };
    d.sound.matrix[0] = route (ModSource::VoiceModEnv, pc::op (1, kOpLevel), -0.5f);
    SynthEngine e;
    e.prepare (kSr, 480);
    CHECK (e.setPatch (d));
    HostParams h;
    h.polyphony = 1;
    std::vector<float> l (480), r (480);
    MidiEvent on1 = noteOn (60, 100), on2 = noteOn (67, 100);
    for (int i = 0; i < 50; ++i) e.process (l.data(), r.data(), 480, &on1, i == 0 ? 1 : 0, h, {});
    CHECK (e.getLiveSource (ModSource::VoiceModEnv) > 0.95f);
    e.process (l.data(), r.data(), 480, &on2, 1, h, {}); // steals the only voice (5 ms fade, then the new note)
    e.process (l.data(), r.data(), 480, nullptr, 0, h, {});
    CHECK (e.getActiveVoiceCount() == 1);
    CHECK (e.getLiveSource (ModSource::VoiceModEnv) < 0.4f); // the new note's envelope, from 0
}

FM_TEST ("integration", "Voice mod: Voice LFO Retrigger starts every note alike; Free does not")
{
    for (bool retrig : { true, false })
    {
        PatchData d = plainPair();
        d.sound.engine.voiceLfo = { LfoShape::Sine, false, 4.0f, 9, 0.0f, retrig };
        d.sound.matrix[0] = route (ModSource::VoiceLFO, pc::edge (0, 1), 0.6f);
        // the same note at two times, each a whole number of control ticks (32 samples) in
        const double t0 = 0.0, t1 = 217.0 * 32.0 / kSr; // 217 control ticks later
        const std::vector<NoteEvent> a { { t0, noteOn (57, 100) } };
        const std::vector<NoteEvent> b { { t1, noteOn (57, 100) } };
        const auto ra = render (d, a, 0.5, 32), rb = render (d, b, 0.5 + t1, 32);
        const size_t shift = (size_t) std::llround (t1 * kSr);
        double diff = 0.0;
        for (size_t i = 0; i + shift < rb.l.size() && i < (size_t) (0.4 * kSr); ++i)
            diff = std::max (diff, (double) std::fabs (ra.l[i] - rb.l[i + shift]));
        if (retrig) CHECK (diff < 1.0e-5);
        else CHECK (diff > 1.0e-3);
    }
}

FM_TEST ("integration", "Voice mod: a voice source into a global destination reads the newest sounding note (R6)")
{
    PatchData d = plainPair();
    d.sound.matrix[5] = route (ModSource::VoiceVelocity, pc::pan, 1.0f);
    CHECK (! routeIsPerVoice (ModSource::VoiceVelocity, pc::pan));
    CHECK (routeIsPerVoice (ModSource::VoiceVelocity, pc::op (0, kOpLevel)));
    CHECK (! routeIsPerVoice (ModSource::Velocity, pc::op (0, kOpLevel))); // the global source stays global
    SynthEngine e;
    e.prepare (kSr, 480);
    CHECK (e.setPatch (d));
    std::vector<float> l (480), r (480);
    auto go = [&] (std::vector<MidiEvent> ev, int blocks) {
        for (int i = 0; i < blocks; ++i) e.process (l.data(), r.data(), 480, ev.data(), i == 0 ? (int) ev.size() : 0, {}, {});
    };
    go ({ noteOn (60, 40) }, 5);
    CHECK_NEAR (e.getLiveDelta (pc::pan), 40.0f / 127.0f, 1.0e-3);
    CHECK (e.getLiveVoiceNote() == 60);
    go ({ noteOn (64, 120) }, 5);
    CHECK_NEAR (e.getLiveDelta (pc::pan), 120.0f / 127.0f, 1.0e-3);
    CHECK (e.getLiveVoiceNote() == 64);
    go ({ noteOff (64), noteOff (60) }, 200); // every voice ends: the last value stays
    CHECK (e.getActiveVoiceCount() == 0);
    CHECK (e.getLiveVoiceNote() == -1);
    CHECK_NEAR (e.getLiveDelta (pc::pan), 120.0f / 127.0f, 1.0e-3);
}

FM_TEST ("integration", "Voice mod: global and voice routes into one destination add up, each once")
{
    PatchData d = plainPair();
    d.sound.matrix[0] = route (ModSource::ModWheel, pc::op (0, kOpLevel), -0.3f);      // global
    d.sound.matrix[1] = route (ModSource::VoiceVelocity, pc::op (0, kOpLevel), -0.4f); // voice
    SynthEngine e;
    e.prepare (kSr, 480);
    CHECK (e.setPatch (d));
    std::vector<float> l (480), r (480);
    MidiEvent ev[2] = { cc (1, 127), noteOn (60, 127) };
    for (int i = 0; i < 20; ++i) e.process (l.data(), r.data(), 480, ev, i == 0 ? 2 : 0, {}, {});
    // the shown offset (newest voice) is the global part plus the voice part
    CHECK_NEAR (e.getLiveDelta (pc::op (0, kOpLevel)), -0.3f - 0.4f, 2.0e-3);
}

FM_TEST ("integration", "Voice mod: indirect loops are refused, the route that closes the loop is the one switched off")
{
    PatchData d = plainPair();
    auto& m = d.sound.matrix;
    // LFO 1 -> LFO 2 Rate, LFO 2 -> LFO 1 Rate
    m[0] = route (ModSource::LFO1, pc::lfo2Rate, 0.3f);
    m[1] = route (ModSource::LFO2, pc::lfo1Rate, 0.3f);
    bool loops[kNumModRoutes];
    findRouteLoops (d.sound, loops);
    CHECK (! loops[0] && loops[1]);
    // LFO 1 -> Macro 1 while Macro 1 is assigned to LFO 1 Rate
    PatchData a = plainPair();
    a.sound.macros[0].numMappings = 1;
    a.sound.macros[0].mappings[0].target = (int16_t) pc::lfo1Rate;
    a.sound.macros[0].mappings[0].amount = 0.3f;
    a.sound.matrix[3] = route (ModSource::LFO1, pc::macroDest (0), 0.5f);
    findRouteLoops (a.sound, loops);
    CHECK (loops[3]);
    CHECK (routeWouldLoop (plainPair().sound, ModSource::LFO1, pc::lfo1Rate));
    // Macro 2 moves the depth of route 1 (LFO 2 -> LFO 1 Rate); LFO 1 -> Macro 2 would close a loop through it
    PatchData b = plainPair();
    b.sound.matrix[0] = route (ModSource::LFO2, pc::lfo1Rate, 0.2f);
    b.sound.macros[1].numMappings = 1;
    b.sound.macros[1].mappings[0].target = (int16_t) (pc::matrixDepthBase + 0);
    b.sound.macros[1].mappings[0].amount = 0.3f;
    CHECK (routeWouldLoop (b.sound, ModSource::LFO1, pc::macroDest (1)));
    CHECK (! routeWouldLoop (b.sound, ModSource::ModWheel, pc::macroDest (1)));
    // voice sources never form one: nothing feeds them
    CHECK (! routeWouldLoop (b.sound, ModSource::VoiceLFO, pc::lfo1Rate));
    CHECK (! routeWouldLoop (b.sound, ModSource::VoiceModEnv, pc::macroDest (1)));
    // the compiled sound switches the loop off and plays
    std::vector<std::string> warnings;
    PatchData s = d;
    CHECK (sanitizeTargets (s, &warnings) == 1);
    CHECK (s.sound.matrix[0].enabled && ! s.sound.matrix[1].enabled);
    SynthEngine e;
    e.prepare (kSr, 256);
    CHECK (e.setPatch (d));
    const auto out = render (d, { { 0.0, noteOn (60, 100) } }, 0.3);
    CHECK (allFinite (out.l));
}

FM_TEST ("integration", "Voice mod: voice routes do not depend on the host block size")
{
    PatchData d = plainPair();
    d.sound.engine.voiceLfo = { LfoShape::RandomSmooth, false, 6.0f, 9, 0.1f, true };
    d.sound.engine.voiceModEnv = { 0.03f, 0.2f, 0.3f, 0.2f };
    auto& m = d.sound.matrix;
    m[0] = route (ModSource::VoiceVelocity, pc::op (1, kOpLevel), -0.5f);
    m[1] = route (ModSource::VoiceKeytrack, pc::edge (0, 1), 0.3f);
    m[2] = route (ModSource::VoiceLFO, pc::pitch, 0.01f);
    m[3] = route (ModSource::VoiceModEnv, pc::op (0, kOpRatio), 0.05f);
    m[4] = route (ModSource::VoiceLFO, pc::op (0, kOpFeedback), 0.4f, RoutePolarity::Unipolar);
    m[5] = route (ModSource::VoiceModEnv, pc::op (1, kOpCarrierGain), -0.3f);
    m[6] = route (ModSource::VoiceVelocity, pc::filterDrive, 0.3f);           // global destination (newest note)
    m[9] = route (ModSource::LFO1, pc::op (0, kOpDetune), 0.2f);              // global source, voice destination
    m[10] = route (ModSource::VoiceKeytrack, pc::op (1, kOpDetune), 0.1f);
    d.sound.engine.filter.type = FilterType::LP12;
    d.sound.engine.filter.cutoffHz = 3000.0f;
    std::vector<NoteEvent> seq { { 0.0, noteOn (57, 90) }, { 0.07, noteOn (64, 40) }, { 0.19, noteOn (69, 120) },
                                 { 0.4, noteOff (57) }, { 0.55, noteOff (64) }, { 0.7, noteOff (69) } };
    Rendered ref;
    for (int block : { 512, 32, 77, 1024, 3 })
    {
        auto r = render (d, seq, 1.0, block);
        CHECK (allFinite (r.l) && allFinite (r.r));
        if (block == 512) ref = r;
        else
        {
            const double diff = std::max (maxAbsDiff (ref.l, r.l), maxAbsDiff (ref.r, r.r));
            if (! (diff < 1.0e-5)) std::printf ("    block %d differs by %g\n", block, diff);
            CHECK (diff < 1.0e-5);
        }
    }
}

FM_TEST ("integration", "Voice mod: adding a voice route while notes sound, and removing it, does not jump")
{
    PatchData d = plainPair();
    SynthEngine e;
    e.prepare (kSr, 32);
    CHECK (e.setPatch (d));
    std::vector<float> l (32), r (32), out;
    MidiEvent on[2] = { noteOn (60, 100), noteOn (67, 30) };
    for (int b = 0; b < 3000; ++b)
    {
        if (b == 1000) { PatchData v = d; v.sound.matrix[2] = route (ModSource::VoiceVelocity, pc::op (1, kOpLevel), -0.7f); CHECK (e.setPatch (v, false)); }
        if (b == 2000) { PatchData v = d; v.sound.matrix[2] = route (ModSource::VoiceVelocity, pc::op (1, kOpLevel), -0.7f); v.sound.matrix[2].enabled = false; CHECK (e.setPatch (v, false)); }
        e.process (l.data(), r.data(), 32, on, b == 0 ? 2 : 0, {}, {});
        out.insert (out.end(), l.begin(), l.end());
    }
    // the largest step from one sample to the next stays in the range of the sound itself
    float steadyStep = 0.0f, worstStep = 0.0f;
    for (size_t i = 1; i < out.size(); ++i)
    {
        const float st = std::fabs (out[i] - out[i - 1]);
        if (i < 30000) steadyStep = std::max (steadyStep, st);
        else worstStep = std::max (worstStep, st);
    }
    CHECK (worstStep < steadyStep * 1.5f);
}

FM_TEST ("realtime", "Voice mod: 32 notes with 16 voice routes allocate nothing")
{
    PatchData d = plainPair();
    for (int k = 2; k < kNumOps; ++k) d.sound.engine.operators[(size_t) k] = makeOp (1.0f + k, 0.5f, 0.01f, 1.0f, 0.8f, 0.5f, 0.2f);
    const ModSource src[] = { ModSource::VoiceVelocity, ModSource::VoiceKeytrack, ModSource::VoiceLFO, ModSource::VoiceModEnv };
    const int tgt[] = { pc::op (0, kOpLevel), pc::edge (0, 1), pc::pitch, pc::op (1, kOpDetune), pc::op (0, kOpRatio),
                        pc::op (2, kOpFeedback), pc::op (1, kOpCarrierGain), pc::op (3, kOpFixedHz) };
    for (int i = 0; i < kNumModRoutes; ++i) d.sound.matrix[(size_t) i] = route (src[i % 4], tgt[i % 8], 0.05f * (float) (1 + i % 5));
    SynthEngine e;
    e.prepare (kSr, 512);
    CHECK (e.setPatch (d));
    std::vector<float> l (512), r (512);
    HostParams h;
    h.polyphony = 32;
    int allocs = 0;
    for (int b = 0; b < 200; ++b)
    {
        MidiEvent ev[4] = { noteOn (36 + b % 48, 30 + b % 90), noteOn (40 + (b * 7) % 48, 100), noteOff (36 + (b + 20) % 48), noteOff (40 + (b * 7 + 13) % 48) };
        if (b == 60) { PatchData off = d; off.sound.matrix[3].enabled = false; e.setPatch (off, false); } // an edit (outside the scope)
        AllocationScope scope;
        e.process (l.data(), r.data(), 512, ev, 4, h, {});
        scope.stop();
        allocs += scope.count();
    }
    CHECK (allocs == 0);
    CHECK (allFinite (l) && allFinite (r));
}
