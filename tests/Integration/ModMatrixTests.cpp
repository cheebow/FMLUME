// Mod Matrix 0.2.0 (docs/DECISIONS.md D-081): 16 routes, Mod Envelope 2, route polarity, macros as destinations,
// the new destinations, loop prevention, depth smoothing; storage that earlier versions still read.
#include "TestFramework.h"
#include "TestUtil.h"
#include "Core/Json.h"
#include "Core/PatchCompiler.h"
#include "Core/Templates.h"
#include "Presets/PresetManager.h"
#include "Presets/PresetSerializer.h"

using namespace fmtest;

namespace
{
constexpr double kSr = 48000.0;

PatchData twoOpPad()
{
    PatchData d = makeInitPatchData();
    auto& e = d.sound.engine;
    e.operators[0] = makeOp (2.0f, 0.8f, 0.001f, 0.5f, 1.0f, 0.2f, 0.0f);
    e.operators[1] = makeOp (1.0f, 1.0f, 0.001f, 0.5f, 1.0f, 0.2f, 1.0f);
    addEdge (e, 0, 1, 2.0f);
    e.filter.type = FilterType::LP12;
    e.filter.cutoffHz = 2000.0f;
    e.lfo[0].rateHz = 3.0f;
    e.lfo[1].rateHz = 0.7f;
    e.lfo[1].retrig = false;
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

// Runs the engine for `blocks` blocks of `block` frames, calling `probe` after each one.
template <typename Probe>
void run (SynthEngine& e, int blocks, int block, const HostParams& h, Probe probe, bool noteAtStart = true)
{
    std::vector<float> l ((size_t) block), r ((size_t) block);
    for (int b = 0; b < blocks; ++b)
    {
        MidiEvent on = noteOn (60, 100);
        e.process (l.data(), r.data(), block, &on, (b == 0 && noteAtStart) ? 1 : 0, h, {});
        probe (b);
    }
}

std::string toJson (const Preset& p)
{
    std::string s, err;
    CHECK (presetToJson (p, s, &err));
    return s;
}
} // namespace

FM_TEST ("integration", "Mod Matrix: routes 9-16, polarity, Mod Envelope 2 and macro destinations are saved and read back")
{
    Preset p = makeInitPreset();
    p.data = twoOpPad();
    auto& m = p.data.sound.matrix;
    m[0] = route (ModSource::LFO1, pc::filterCutoff, 0.25f, RoutePolarity::Unipolar);
    m[1] = route (ModSource::ModEnv2, pc::op (0, kOpRatio), -0.1f);
    m[8] = route (ModSource::LFO2, pc::macroDest (2), 0.4f, RoutePolarity::Bipolar);
    m[9] = route (ModSource::Velocity, pc::op (0, kOpFeedback), 0.3f);
    m[15] = route (ModSource::Macro3, pc::fx (FxType::Chorus, 1), -0.6f);
    m[15].curve = Curve::SCurve;
    m[12].depth = 0.5f; // an unused route with a depth is kept as well
    p.data.sound.engine.modEnv2 = { 0.2f, 1.5f, 0.3f, 0.8f };

    const std::string text = toJson (p);
    Json root;
    std::string perr;
    CHECK (Json::parse (text, root, &perr));
    const Json* matrix = root.find ("matrix");
    const Json* extra = root.find ("matrixExtra");
    CHECK (matrix != nullptr && matrix->isArray() && matrix->items.size() == 8); // earlier versions require exactly 8
    CHECK (extra != nullptr && extra->isArray() && extra->items.size() == 8);
    CHECK (root.find ("schemaVersion") != nullptr && root.find ("schemaVersion")->number == 2.0); // > 2 is refused by 0.1.x
    if (extra != nullptr && extra->items.size() == 8) CHECK (extra->items[0].find ("target")->string == "macro.3");

    Preset q;
    std::string err;
    std::vector<std::string> warnings;
    CHECK (presetFromJson (text, q, &err, &warnings));
    CHECK (warnings.empty());
    for (int i = 0; i < kNumModRoutes; ++i)
    {
        const auto& a = p.data.sound.matrix[(size_t) i];
        const auto& b = q.data.sound.matrix[(size_t) i];
        CHECK (a.source == b.source && a.target == b.target && a.depth == b.depth && a.curve == b.curve && a.enabled == b.enabled && a.polarity == b.polarity);
    }
    const auto& e2 = q.data.sound.engine.modEnv2;
    CHECK (e2.a == 0.2f && e2.d == 1.5f && e2.s == 0.3f && e2.r == 0.8f);
    CHECK (toJson (q) == text);
}

FM_TEST ("integration", "Mod Matrix: a sound that uses nothing new is written exactly as 0.1.x wrote it (no new keys)")
{
    Preset p = makeCategoryPreset (Category::Pad);
    const std::string text = toJson (p);
    CHECK (text.find ("matrixExtra") == std::string::npos);
    CHECK (text.find ("modEnv2") == std::string::npos);
    CHECK (text.find ("\"polarity\": \"auto\"") == std::string::npos);
    // every factory preset of 0.1.x (152, stamped 0.1.0) reads and writes back without any new key. The presets
    // added in 0.2.0 (D-087) may use the new routes and sources: they are only counted here.
    PresetManager pm;
    std::vector<std::string> errors;
    const int count = pm.loadFactoryDirectory (std::string (FMLUME_SOURCE_DIR) + "/Resources/Presets", &errors);
    CHECK (count > 100);
    int newKeys = 0, released = 0, added = 0;
    for (int i = 0; i < count; ++i)
    {
        Preset f;
        if (! pm.load (i, f)) continue;
        const std::string t = toJson (f);
        if (f.meta.pluginVersion != "0.1.0")
        {
            ++added;
            continue;
        }
        ++released;
        if (t.find ("matrixExtra") != std::string::npos || t.find ("modEnv2") != std::string::npos) ++newKeys;
        for (int r = kNumModSlots; r < kNumModRoutes; ++r) CHECK (! f.data.sound.matrix[(size_t) r].enabled);
    }
    CHECK (newKeys == 0);
    CHECK (released == 152);
    CHECK (added == 24);
}

FM_TEST ("integration", "Mod Matrix: unknown polarity names and too many extra routes are handled like other unknown data")
{
    Preset p = makeInitPreset();
    p.data = twoOpPad();
    p.data.sound.matrix[9] = route (ModSource::LFO1, pc::pan, 0.3f, RoutePolarity::Bipolar);
    std::string text = toJson (p);
    // a newer version's polarity name: the route stays, read as Auto, with a warning
    const auto at = text.find ("\"polarity\": \"bipolar\"");
    CHECK (at != std::string::npos);
    std::string newer = text;
    newer.replace (at, std::string ("\"polarity\": \"bipolar\"").size(), "\"polarity\": \"stepped\"");
    Preset q;
    std::string err;
    std::vector<std::string> warnings;
    CHECK (presetFromJson (newer, q, &err, &warnings));
    CHECK (q.data.sound.matrix[9].enabled && q.data.sound.matrix[9].polarity == RoutePolarity::Auto);
    CHECK (! warnings.empty());
    // more than 8 extra routes is a broken file, not a newer one
    Json root;
    CHECK (Json::parse (text, root));
    Json extra = *root.find ("matrixExtra");
    extra.push (extra.items[0]);
    root.set ("matrixExtra", std::move (extra));
    Preset r;
    CHECK (! presetFromJsonValue (root, r, &err));
}

FM_TEST ("integration", "Mod Matrix: a route in 9-16 sounds exactly like the same route in 1-8")
{
    PatchData a = twoOpPad(), b = twoOpPad();
    a.sound.matrix[2] = route (ModSource::LFO1, pc::edge (0, 1), 0.2f);
    b.sound.matrix[13] = route (ModSource::LFO1, pc::edge (0, 1), 0.2f);
    std::vector<NoteEvent> seq { { 0.0, noteOn (57, 90) }, { 0.6, noteOff (57) } };
    SynthEngine ea, eb;
    ea.prepare (kSr, 256);
    eb.prepare (kSr, 256);
    CHECK (ea.setPatch (a));
    CHECK (eb.setPatch (b));
    const auto ra = renderSeq (ea, kSr, 256, 0.9, seq);
    const auto rb = renderSeq (eb, kSr, 256, 0.9, seq);
    CHECK (maxAbsDiff (ra.l, rb.l) == 0.0 && maxAbsDiff (ra.r, rb.r) == 0.0);
    // and it moves the sound (the route is not ignored)
    SynthEngine ec;
    ec.prepare (kSr, 256);
    CHECK (ec.setPatch (twoOpPad()));
    const auto rc = renderSeq (ec, kSr, 256, 0.9, seq);
    CHECK (maxAbsDiff (ra.l, rc.l) > 1.0e-3);
}

FM_TEST ("integration", "Mod Matrix: polarity Auto keeps the source's range, Unipolar and Bipolar convert it")
{
    CHECK (applyRoutePolarity (ModSource::LFO1, RoutePolarity::Auto, -0.5f) == -0.5f);
    CHECK (applyRoutePolarity (ModSource::LFO1, RoutePolarity::Unipolar, -1.0f) == 0.0f);
    CHECK (applyRoutePolarity (ModSource::LFO1, RoutePolarity::Unipolar, 1.0f) == 1.0f);
    CHECK (applyRoutePolarity (ModSource::LFO1, RoutePolarity::Bipolar, -0.5f) == -0.5f);
    CHECK (applyRoutePolarity (ModSource::Velocity, RoutePolarity::Auto, 0.25f) == 0.25f);
    CHECK (applyRoutePolarity (ModSource::Velocity, RoutePolarity::Bipolar, 0.0f) == -1.0f);
    CHECK (applyRoutePolarity (ModSource::ModEnv2, RoutePolarity::Bipolar, 1.0f) == 1.0f);
    CHECK (applyRoutePolarity (ModSource::Keytrack, RoutePolarity::Unipolar, 0.0f) == 0.5f);
    CHECK (applyRoutePolarity (ModSource::Macro2, RoutePolarity::Unipolar, 0.3f) == 0.3f);

    // In the engine: LFO -> pan, Unipolar with a positive depth never goes left of the stored pan; Auto does.
    for (int k = 0; k < 2; ++k)
    {
        PatchData d = twoOpPad();
        d.sound.matrix[10] = route (ModSource::LFO1, pc::pan, 0.5f, k == 0 ? RoutePolarity::Unipolar : RoutePolarity::Auto);
        SynthEngine e;
        e.prepare (kSr, 128);
        CHECK (e.setPatch (d));
        float lo = 1.0f, hi = -1.0f;
        run (e, 400, 128, {}, [&] (int) { const float v = e.getLiveDelta (pc::pan); lo = std::min (lo, v); hi = std::max (hi, v); });
        if (k == 0) { CHECK (lo >= 0.0f); CHECK (hi > 0.2f); }
        else { CHECK (lo < -0.2f); CHECK (hi > 0.2f); }
    }
}

FM_TEST ("integration", "Mod Matrix: Mod Envelope 2 is a separate envelope that follows the notes")
{
    PatchData d = twoOpPad();
    d.sound.engine.modEnv = { 0.001f, 0.05f, 0.0f, 0.05f };   // fast: done after 0.1 s
    d.sound.engine.modEnv2 = { 0.4f, 1.0f, 0.8f, 0.3f };      // slow attack
    d.sound.matrix[0] = route (ModSource::ModEnv, pc::filterRes, 0.5f);
    d.sound.matrix[11] = route (ModSource::ModEnv2, pc::filterCutoff, 0.4f);
    SynthEngine e;
    e.prepare (kSr, 480);
    CHECK (e.setPatch (d));
    float env2At50ms = 0.0f, env2At500ms = 0.0f, env1At500ms = 1.0f;
    run (e, 60, 480, {}, [&] (int b) {
        if (b == 4) env2At50ms = e.getLiveSource (ModSource::ModEnv2);
        if (b == 49) { env2At500ms = e.getLiveSource (ModSource::ModEnv2); env1At500ms = e.getLiveSource (ModSource::ModEnv); }
    });
    CHECK (env2At50ms > 0.0f && env2At50ms < 0.4f);
    CHECK (env2At500ms > 0.7f);
    CHECK (env1At500ms < 0.01f);
    CHECK (e.getLiveDelta (pc::filterCutoff) > 0.25f);
}

FM_TEST ("integration", "Mod Matrix: a route into a macro moves the macro's assignments and the routes that read the macro")
{
    PatchData d = twoOpPad();
    auto& mac = d.sound.macros[0];
    mac.numMappings = 1;
    mac.mappings[0].target = (int16_t) pc::filterCutoff;
    mac.mappings[0].amount = 0.4f;
    d.sound.matrix[0] = route (ModSource::LFO2, pc::macroDest (0), 0.5f);      // LFO 2 -> Macro 1
    d.sound.matrix[9] = route (ModSource::Macro1, pc::pan, 1.0f, RoutePolarity::Bipolar); // Macro 1 -> pan
    SynthEngine e;
    e.prepare (kSr, 256);
    CHECK (e.setPatch (d));
    HostParams h;
    float macLo = 1.0f, macHi = 0.0f, worst = 0.0f;
    run (e, 600, 256, h, [&] (int) {
        const float m = e.getLiveMacro (0);
        macLo = std::min (macLo, m); macHi = std::max (macHi, m);
        // the macro's assignment and the route that reads it see the same effective value
        // an assignment keeps the result inside its window (0..1 here), as for a macro moved by the host
        const float b = toNorm (paramDesc (pc::filterCutoff), d.sound.engine.filter.cutoffHz);
        const float expectCutoff = clampf (b + macroDelta (mac.mappings[0], m), 0.0f, 1.0f) - b;
        const float expectPan = 2.0f * m - 1.0f;
        worst = std::max (worst, std::fabs (e.getLiveDelta (pc::filterCutoff) - expectCutoff));
        worst = std::max (worst, std::fabs (e.getLiveDelta (pc::pan) - expectPan));
    });
    CHECK (macLo < 0.2f && macHi > 0.8f); // 0.5 +- 0.5 x LFO
    CHECK (worst < 1.0e-5f);
    CHECK (e.getLiveMacro (1) == 0.5f);    // other macros are untouched
}

FM_TEST ("integration", "Mod Matrix: loops are refused (macro -> macro, an LFO -> its own rate), other routes go on")
{
    CHECK (isRouteLoop (ModSource::Macro2, pc::macroDest (0)));
    CHECK (isRouteLoop (ModSource::Macro1, pc::macroDest (0)));
    CHECK (isRouteLoop (ModSource::LFO1, pc::lfo1Rate));
    CHECK (isRouteLoop (ModSource::LFO2, pc::lfo2Rate));
    CHECK (! isRouteLoop (ModSource::LFO2, pc::lfo1Rate));
    CHECK (! isRouteLoop (ModSource::Macro1, pc::filterCutoff));
    CHECK (! isRouteLoop (ModSource::LFO1, pc::macroDest (0)));

    PatchData d = twoOpPad();
    d.sound.matrix[0] = route (ModSource::Macro2, pc::macroDest (0), 1.0f);
    d.sound.matrix[1] = route (ModSource::LFO1, pc::lfo1Rate, 1.0f);
    d.sound.matrix[14] = route (ModSource::LFO2, pc::lfo1Rate, 0.3f);
    std::vector<std::string> warnings;
    PatchData s = d;
    CHECK (sanitizeTargets (s, &warnings) == 2);
    CHECK (! s.sound.matrix[0].enabled && ! s.sound.matrix[1].enabled && s.sound.matrix[14].enabled);
    SynthEngine e;
    e.prepare (kSr, 256);
    CHECK (e.setPatch (d)); // accepted: the loops are switched off, not the sound
    HostParams h;
    h.macro[1] = 1.0f;
    float rateLo = 1.0f, rateHi = -1.0f;
    run (e, 300, 256, h, [&] (int) {
        CHECK (e.getLiveMacro (0) == 0.5f);
        rateLo = std::min (rateLo, e.getLiveDelta (pc::lfo1Rate)); rateHi = std::max (rateHi, e.getLiveDelta (pc::lfo1Rate));
    });
    CHECK (rateLo < -0.1f && rateHi > 0.1f); // the LFO 2 route still works
}

FM_TEST ("integration", "Mod Matrix: the new destinations move the sound (ratio, feedback, output, drive, effects)")
{
    const int targets[] = { pc::op (0, kOpRatio), pc::op (0, kOpFeedback), pc::op (1, kOpCarrierGain), pc::filterDrive,
                            pc::fx (FxType::Chorus, 1), pc::fx (FxType::Delay, 3), pc::fx (FxType::Reverb, 0) };
    for (int t : targets) CHECK (isModTarget (t));
    // still not routable: stepped values, OUT (not a patch parameter), the preset level trim (not a parameter code)
    CHECK (! isModTarget (pc::fx (FxType::Chorus, 4)));
    CHECK (! isModTarget (pc::fx (FxType::Delay, 0)));
    CHECK (! isModTarget (pc::fx (FxType::EQ, 0)));
    CHECK (! isModTarget (pc::portamento));
    std::vector<NoteEvent> seq { { 0.0, noteOn (57, 90) } };
    PatchData base = twoOpPad();
    base.fx.proc[(size_t) FxType::Chorus].enabled = true;
    base.fx.proc[(size_t) FxType::Delay].enabled = true;
    base.fx.proc[(size_t) FxType::Reverb].enabled = true;
    for (int i = 0; i < kFxParams; ++i)
        for (int t : { (int) FxType::Chorus, (int) FxType::Delay, (int) FxType::Reverb })
            if (fxParamDesc (t, i).name != nullptr) base.fx.proc[(size_t) t].p[(size_t) i] = fxParamDesc (t, i).def;
    SynthEngine e0;
    e0.prepare (kSr, 256);
    CHECK (e0.setPatch (base));
    const auto r0 = renderSeq (e0, kSr, 256, 1.2, seq);
    for (int t : targets)
    {
        PatchData d = base;
        d.sound.matrix[12] = route (ModSource::LFO1, t, 0.5f);
        SynthEngine e;
        e.prepare (kSr, 256);
        CHECK (e.setPatch (d));
        const auto r = renderSeq (e, kSr, 256, 1.2, seq); // long enough for the delay's second echo
        CHECK (allFinite (r.l) && allFinite (r.r));
        const double diff = maxAbsDiff (r0.l, r.l);
        if (! (diff > 1.0e-4)) std::printf ("    no effect for %s (%g)\n", paramCodeToId (t).c_str(), diff);
        CHECK (diff > 1.0e-4);
    }
}

FM_TEST ("integration", "Mod Matrix: switching a route off glides out instead of jumping")
{
    PatchData d = twoOpPad();
    d.sound.matrix[4] = route (ModSource::Velocity, pc::pan, 1.0f); // constant source: a step if switched at once
    SynthEngine e;
    e.prepare (kSr, 32);
    CHECK (e.setPatch (d));
    std::vector<float> trace;
    run (e, 500, 32, {}, [&] (int b) {
        if (b == 100) { PatchData off = d; off.sound.matrix[4].enabled = false; CHECK (e.setPatch (off, false)); }
        trace.push_back (e.getLiveDelta (pc::pan));
    });
    CHECK_NEAR (trace[99], 100.0f / 127.0f, 1.0e-4);
    float worstStep = 0.0f;
    for (size_t i = 100; i < trace.size(); ++i) worstStep = std::max (worstStep, std::fabs (trace[i] - trace[i - 1]));
    CHECK (worstStep < 0.15f);           // ~15 ms glide: no single 32-sample tick takes more than a slice
    CHECK (trace[110] > 0.05f);          // still on its way after 10 ticks
    CHECK (trace.back() == 0.0f);        // and fully gone, exactly (within about 0.2 s)
}

FM_TEST ("integration", "Mod Matrix: 16 routes (macros, FX, operators) do not depend on the host block size")
{
    PatchData d = twoOpPad();
    d.fx.proc[(size_t) FxType::Chorus].enabled = true;
    d.fx.proc[(size_t) FxType::Chorus].p = { 0.6f, 0.4f, 0.8f, 0.35f, 2.0f, 0, 0, 0 };
    auto& mac = d.sound.macros[2];
    mac.numMappings = 2;
    mac.mappings[0].target = (int16_t) pc::fx (FxType::Chorus, 3);
    mac.mappings[0].amount = 0.5f;
    mac.mappings[1].target = (int16_t) pc::edge (0, 1);
    mac.mappings[1].amount = 0.3f;
    const ModSlot all[kNumModRoutes] = {
        route (ModSource::LFO2, pc::macroDest (2), 0.6f), route (ModSource::ModEnv2, pc::macroDest (4), 0.3f),
        route (ModSource::LFO1, pc::filterCutoff, 0.2f, RoutePolarity::Unipolar), route (ModSource::Macro3, pc::pan, 0.5f, RoutePolarity::Bipolar),
        route (ModSource::ModEnv, pc::op (0, kOpFeedback), 0.4f), route (ModSource::Velocity, pc::op (1, kOpLevel), -0.2f),
        route (ModSource::LFO2, pc::fx (FxType::Chorus, 1), 0.5f), route (ModSource::Keytrack, pc::op (0, kOpDetune), 0.1f),
        route (ModSource::LFO1, pc::op (0, kOpRatio), 0.02f), route (ModSource::Macro5, pc::filterRes, 0.3f),
        route (ModSource::ModWheel, pc::edge (0, 1), 0.3f), route (ModSource::Aftertouch, pc::filterDrive, 0.5f),
        route (ModSource::LFO2, pc::lfo1Rate, 0.3f), route (ModSource::ModEnv2, pc::fx (FxType::Chorus, 2), -0.4f),
        route (ModSource::LFO1, pc::level, 0.1f, RoutePolarity::Unipolar), route (ModSource::Macro3, pc::op (1, kOpCarrierGain), -0.2f),
    };
    for (int i = 0; i < kNumModRoutes; ++i) d.sound.matrix[(size_t) i] = all[i];
    d.sound.engine.modEnv2 = { 0.15f, 0.4f, 0.5f, 0.3f };
    std::vector<NoteEvent> seq { { 0.0, noteOn (57, 90) }, { 0.13, cc (1, 90) }, { 0.21, noteOn (64, 70) }, { 0.55, noteOff (57) }, { 0.8, noteOff (64) } };
    HostParams h;
    h.macro[2] = 0.7f;
    Rendered ref;
    for (int block : { 512, 32, 77, 1024, 3 })
    {
        SynthEngine e;
        e.prepare (kSr, block);
        CHECK (e.setPatch (d));
        auto r = renderSeq (e, kSr, block, 1.1, seq, h);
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

FM_TEST ("realtime", "Mod Matrix: processing with all 16 routes in use allocates nothing")
{
    PatchData d = twoOpPad();
    d.fx.proc[(size_t) FxType::Phaser].enabled = true;
    for (int i = 0; i < kNumModRoutes; ++i)
    {
        const ModSource src[] = { ModSource::LFO1, ModSource::LFO2, ModSource::ModEnv, ModSource::ModEnv2, ModSource::Velocity, ModSource::Macro4 };
        const int tgt[] = { pc::filterCutoff, pc::pan, pc::edge (0, 1), pc::op (0, kOpFeedback), pc::fx (FxType::Phaser, 1), pc::macroDest (0) };
        d.sound.matrix[(size_t) i] = route (src[i % 6], tgt[(i / 2) % 6], 0.1f * (float) (1 + i % 5), (RoutePolarity) (i % 3));
    }
    SynthEngine e;
    e.prepare (kSr, 512);
    CHECK (e.setPatch (d));
    std::vector<float> l (512), r (512);
    HostParams h;
    int allocs = 0;
    for (int b = 0; b < 200; ++b)
    {
        h.macro[3] = (float) (b % 17) / 16.0f;
        MidiEvent ev[2] = { noteOn (48 + b % 24, 30 + b % 90), noteOff (48 + (b + 12) % 24) };
        if (b == 60) { PatchData off = d; off.sound.matrix[3].enabled = false; e.setPatch (off, false); } // an edit (outside the scope)
        AllocationScope scope;
        e.process (l.data(), r.data(), 512, ev, 2, h, {});
        scope.stop();
        allocs += scope.count();
    }
    CHECK (allocs == 0);
    CHECK (allFinite (l) && allFinite (r));
}
