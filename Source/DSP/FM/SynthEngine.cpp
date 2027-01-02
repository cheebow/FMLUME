#include "DSP/FM/SynthEngine.h"
#include "DSP/Util/Tables.h"
#include <mutex>

namespace fmlume
{
namespace
{
constexpr int kMaxChunk = SynthEngine::kControlInterval * SynthEngine::kMaxOversample; // internal samples
constexpr int kRampLevel = 0, kRampCarrier = 6, kRampFeedback = 12, kRampEdge = 18, kRampNorm = 48, kNumRamps = 49;
constexpr float kVoiceGain = 0.35f;
constexpr float kTwoPiF = 6.2831853071795864f;
constexpr int kMailSlots = 4;
constexpr int kMaxSeqEvents = 1024;
constexpr int kDecimK2 = 11; // 2x -> 1x stage (47 taps)
constexpr int kDecimK1 = 4;  // 4x -> 2x stage (19 taps)

struct PatchRt
{
    float baseNorm[pc::engineCount] {};
    float basePhys[pc::engineCount] {};
    bool exists[pc::engineCount] {};
    float eff[pc::engineCount] {};
    float cur[kNumRamps] {}, inc[kNumRamps] {}, tgt[kNumRamps] {};
    EnvCoefs env[kNumOps];
};

// Per-voice routes of a patch (D-082): voice source -> operator / FM amount / pitch destination. Worked out once
// per patch (cacheBase), so a sound without them never runs any of the per-voice code.
struct VoiceRouteInfo
{
    bool any = false;      // per-voice routes exist (switched off ones too, so they can fade out)
    bool usesLfo = false, usesEnv = false; // the Voice LFO / Voice Mod Envelope is read by some route
    int numRoutes = 0;
    int8_t route[kNumModRoutes] {};    // route indices
    int8_t routeCode[kNumModRoutes] {}; // index into code[] for each route of route[]
    int numCodes = 0;
    int16_t code[kNumModRoutes] {};     // their destinations (each once)
    int8_t codeRamp[kNumModRoutes] {};  // ramp of each destination, -1 for a frequency one
    bool voiced[kNumRamps] {};          // ramps that have a value per voice
    int numVoicedRamps = 0;
    int8_t voicedRamp[kNumRamps] {};
    bool freq = false;                  // Ratio / Fixed Hz / Detune / Pitch per voice
};

struct PatchSlot
{
    CompiledPatch cp;
    PatchRt rt;
    float fxBaseNorm[kNumFx * kFxParams + 1] {}; // fx params + portamento (codes fxBase..total)
    VoiceRouteInfo vi;
};

struct OpRt
{
    double phase = 0.0, inc = 0.0, dInc = 0.0;
    float p1 = 0.0f, p2 = 0.0f;
    const float* tbl = nullptr;
    int mask = 0;
    float scale = 0.0f;
};

struct NoteVoice
{
    bool active = false, held = false, sustained = false, releasing = false, fresh = true;
    int note = -1;
    float vel = 0.0f;
    uint64_t age = 0;
    int slot = 0, unison = 1;
    float fade = 1.0f, fadeInc = 0.0f;
    bool hasPending = false, pendReleased = false;
    int pendNote = 0;
    float pendVel = 0.0f;
    float pitchNow = 0.0f, pitchTarget = 0.0f;
    double releaseSamples = 0.0;
    EnvState env[kNumOps];
    OpRt op[kMaxUnison][kNumOps];
    // Voice modulation (D-082). The sources run for every voice; the values below are used only while the
    // voice's patch has per-voice routes (vmod).
    Lfo vlfo;
    float vlfoVal = 0.0f, venvVal = 0.0f;
    EnvState venv;
    bool vmod = false;
    float vCur[kNumRamps] {}, vInc[kNumRamps] {}, vTgt[kNumRamps] {}; // only the slot's voiced ramps are used
    float vRatio[kNumOps] {}, vFixed[kNumOps] {}, vDetune[kNumOps] {}, vPitch = 0.0f;
    float vDelta[kNumModRoutes] {}; // the voice's offset of each per-voice destination (display)
};

struct MonoNote { int note; float vel; };

inline float hash01 (uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
    return (float) (h & 0xFFFFFFu) / 16777216.0f;
}
} // namespace

struct SynthEngine::Impl
{
    SynthEngine& owner;
    explicit Impl (SynthEngine& o) : owner (o) {}

    // ---- configuration
    double sr = 48000.0, isr = 96000.0;
    int os = 2;
    bool prepared = false;
    const Tables* tables = nullptr;

    // ---- patch mailbox (non-RT writer -> RT reader, latest wins)
    std::unique_ptr<CompiledPatch[]> mail;
    std::atomic<int> mailState[kMailSlots] {}; // 0 free, 1 writing, 2 queued, 3 reading
    std::atomic<uint64_t> latest { 0 };
    std::mutex writerMutex;
    CompiledPatch writerTmp;
    uint32_t writerGen = 0, lastForcedGen = 0;
    uint32_t seenGen = 0, incomingGen = 0;
    CompiledPatch incoming;
    bool hasIncoming = false;

    // ---- generations
    std::unique_ptr<PatchSlot[]> slots;
    int cur = 0;
    bool snapNext = true;

    // ---- voices
    std::unique_ptr<NoteVoice[]> voices;
    uint64_t ageCounter = 0;
    MonoNote monoStack[16];
    int monoCount = 0;
    bool pedal = false;
    float lastPitch = 0.0f;
    bool haveLastPitch = false;
    double freeRun[kNumOps] {};

    // ---- control state
    HostParams hostNow;
    float macroSm[kNumMacros] {}, quickSm[kNumQuick] {};
    float detuneSm = 0.0f, spreadSm = 0.0f;
    float bendTarget = 0.0f, bendSm = 0.0f, wheelTarget = 0.0f, wheelSm = 0.0f, atTarget = 0.0f, atSm = 0.0f;
    float lastVel = 0.0f, lastKey = 0.0f;
    Lfo lfo[2];
    float lfoVal[2] {};
    EnvState modEnv, modEnv2;
    float modEnvVal = 0.0f, modEnv2Val = 0.0f;
    // Mod Matrix (D-081): each route's depth glides (normalised, 0.5 = none) so switching a route on or off,
    // or moving its depth, never jumps. Snapped with everything else when a sound is loaded, so a sound that is
    // not being edited computes exactly what it did before 0.2.0.
    float routeDepth[kNumModRoutes] {};
    // Voice sources as the global side reads them (PS-002 R6, D-082): the newest sounding voice's values, smoothed
    // over 5 ms, kept when no voice sounds. Order: velocity, key, LFO, envelope.
    float voiceRep[4] {};
    int repVoice = -1;           // the voice they come from (display), -1 when none sounds
    double voiceLfoClock = 0.0;  // Voice LFO in Free: where a new note starts (0..1)
    double ppqNow = 0.0;         // musical position at the current control tick
    bool hostPlayingNow = false;
    EnvCoefs voiceEnvCoefs;
    float macroEff[kNumMacros] {};
    float lastDelta[pc::total] {};
    float outGain[2] {}, outGainT[2] { 1.0f, 1.0f }; // preset level and pan, left / right
    float masterGain = 0.0f, masterGainT = 0.5f;
    float fxEff[kNumFx][kFxParams] {};
    float portaEff = 0.0f;
    uint64_t sampleCounter = 0;
    double bpmNow = 120.0;

    // ---- clock
    double freePpq = 0.0, expectedPpq = 0.0;
    bool wasPlaying = false;

    // ---- processing
    Halfband<kDecimK2> dec2[2];
    Halfband<kDecimK1> dec1[2];
    // DC blocker on the summed voices (before the filter and the effects), like the
    // AC-coupled output of a hardware FM synth: 1:1 phase modulation and operator feedback
    // produce a real DC component (docs/DECISIONS.md D-051).
    struct DcBlock
    {
        float x1 = 0.0f, y1 = 0.0f;
        void reset() { x1 = y1 = 0.0f; }
        void process (float* buf, int n, float r)
        {
            float x = x1, y = y1;
            for (int i = 0; i < n; ++i) { const float in = buf[i]; y = in - x + r * y; x = in; buf[i] = y; }
            x1 = x;
            y1 = std::fabs (y) < 1.0e-20f ? 0.0f : y;
        }
    };
    static constexpr double kDcBlockHz = 5.0;
    static constexpr double kTailSeconds = 0.25; // > 7 time constants of the 5 Hz DC blocker
    DcBlock dcBlock[2];
    StereoFilter filter;
    TranceGate gate;
    FxChain fx;
    Performer performer;
    float bus[2][kMaxChunk] {}; // [ch], internal rate
    float hostBuf[2][kControlInterval] {};
    float ampBuf[kNumOps][kMaxChunk] {}, outBuf[kNumOps][kMaxChunk] {};
    float modBuf[kMaxChunk] {}, mixBuf[kMaxChunk] {}, gainBuf[kMaxChunk] {};
    MidiEvent seqEvents[kMaxSeqEvents];
    MidiEvent inBuf[kMaxSeqEvents];
    MidiEvent carry[64];
    int numCarry = 0;
    // Samples rendered since the last voice ended. Rendering goes on for kTailSamples after that, so
    // the DC blocker and the filter settle instead of being cut to zero (a click).
    int silentSamples = 0;
    bool tickStart = true;

    // =====================================================================================
    void cacheBase (PatchSlot& sl)
    {
        auto& rt = sl.rt;
        for (int c = 0; c < pc::engineCount; ++c)
        {
            const auto& d = paramDesc (c);
            rt.exists[c] = paramExists (sl.cp.data, c);
            rt.basePhys[c] = rt.exists[c] ? getParam (sl.cp.data, c) : d.def;
            rt.baseNorm[c] = toNorm (d, rt.basePhys[c]);
        }
        for (int t = 0; t < kNumFx; ++t)
            for (int p = 0; p < kFxParams; ++p)
            {
                const auto& d = fxParamDesc (t, p);
                sl.fxBaseNorm[t * kFxParams + p] = d.name != nullptr ? toNorm (d, sl.cp.data.fx.proc[(size_t) t].p[(size_t) p]) : 0.0f;
            }
        sl.fxBaseNorm[pc::portamento - pc::fxBase] = toNorm (paramDesc (pc::portamento), sl.cp.data.perf.portamento);
        buildVoiceInfo (sl);
    }

    static void buildVoiceInfo (PatchSlot& sl)
    {
        VoiceRouteInfo vi;
        const SoundPatch& s = sl.cp.data.sound;
        const EnginePatch& ep = s.engine;
        for (int j = 0; j < kNumModRoutes; ++j)
        {
            const auto& m = s.matrix[(size_t) j];
            if (m.source == ModSource::VoiceLFO && m.target >= 0) vi.usesLfo = true;
            if (m.source == ModSource::VoiceModEnv && m.target >= 0) vi.usesEnv = true;
            if (m.target < 0 || ! routeIsPerVoice (m.source, m.target) || ! sl.rt.exists[m.target]) continue;
            int ci = 0;
            while (ci < vi.numCodes && vi.code[ci] != m.target) ++ci;
            if (ci == vi.numCodes)
            {
                const int c = m.target;
                int ramp = -1;
                if (pc::isEdge (c)) ramp = kRampEdge + findEdge (ep, (c - pc::edgeBase) / kNumOps, (c - pc::edgeBase) % kNumOps);
                else if (pc::isOp (c))
                {
                    const int k = c / kOpFieldCount, f = c % kOpFieldCount;
                    if (f == kOpLevel) ramp = kRampLevel + k;
                    else if (f == kOpCarrierGain) ramp = kRampCarrier + k;
                    else if (f == kOpFeedback) ramp = kRampFeedback + k;
                }
                vi.code[vi.numCodes] = (int16_t) c;
                vi.codeRamp[vi.numCodes] = (int8_t) ramp;
                ++vi.numCodes;
                if (ramp >= 0)
                {
                    vi.voiced[ramp] = true;
                    if (ramp >= kRampCarrier && ramp < kRampCarrier + kNumOps) vi.voiced[kRampNorm] = true;
                }
                else vi.freq = true;
            }
            vi.route[vi.numRoutes] = (int8_t) j;
            vi.routeCode[vi.numRoutes] = (int8_t) ci;
            ++vi.numRoutes;
        }
        vi.any = vi.numRoutes > 0;
        for (int r = 0; r < kNumRamps; ++r)
            if (vi.voiced[r]) vi.voicedRamp[vi.numVoicedRamps++] = (int8_t) r;
        sl.vi = vi;
    }

    void resetState()
    {
        for (int i = 0; i < kMaxPolyphony; ++i) voices[(size_t) i] = NoteVoice {};
        ageCounter = 0;
        monoCount = 0;
        pedal = false;
        haveLastPitch = false;
        std::memset (freeRun, 0, sizeof (freeRun));
        bendTarget = bendSm = wheelTarget = wheelSm = atTarget = atSm = 0.0f;
        lastVel = lastKey = 0.0f;
        for (int i = 0; i < 2; ++i)
        {
            const auto& ls = slots[cur].cp.data.sound.engine.lfo[(size_t) i];
            lfo[i].reset (0x1234u + (uint64_t) i * 7919u, ls.phase);
            lfoVal[i] = 0.0f;
        }
        modEnv = modEnv2 = EnvState {};
        modEnvVal = modEnv2Val = 0.0f;
        for (auto& r : routeDepth) r = 0.5f;
        for (auto& r : voiceRep) r = 0.0f;
        repVoice = -1;
        voiceLfoClock = 0.0;
        std::memset (lastDelta, 0, sizeof (lastDelta));
        filter.reset();
        for (int ch = 0; ch < 2; ++ch) { dec2[ch].reset(); dec1[ch].reset(); dcBlock[ch].reset(); }
        gate.reset();
        fx.reset();
        performer.reset();
        sampleCounter = 0;
        freePpq = expectedPpq = 0.0;
        wasPlaying = false;
        numCarry = 0;
        snapNext = true;
        silentSamples = 0;
    }

    void setOversampling (int quality)
    {
        os = quality <= 0 ? 1 : (quality == 1 ? 2 : 4);
        isr = sr * os;
        owner.activeQuality.store (quality <= 0 ? 0 : (quality == 1 ? 1 : 2));
        for (int ch = 0; ch < 2; ++ch) { dec2[ch].reset(); dec1[ch].reset(); } // the DC blocker runs at the host rate: its state stays valid
        snapNext = true;
    }

    // ---- mailbox reader -----------------------------------------------------------------
    void pollMailbox()
    {
        const uint64_t l = latest.load (std::memory_order_acquire);
        const uint32_t gen = (uint32_t) (l >> 8);
        if (gen == seenGen || gen == 0) return;
        const int slot = (int) (l & 0xffu);
        int expected = 2;
        if (! mailState[slot].compare_exchange_strong (expected, 3, std::memory_order_acq_rel)) return; // writer reclaimed it
        const bool keepForce = hasIncoming && incoming.forceNewGeneration;
        incoming = mail[(size_t) slot];
        incoming.forceNewGeneration = incoming.forceNewGeneration || keepForce;
        mailState[slot].store (0, std::memory_order_release);
        hasIncoming = true;
        incomingGen = gen;
        seenGen = gen;
    }

    void applyIncoming()
    {
        if (! hasIncoming) return;
        PatchSlot& c = slots[(size_t) cur];
        if (! incoming.forceNewGeneration && incoming.structureHash == c.cp.structureHash)
        {
            bool wasVoiced[kNumRamps];
            std::memcpy (wasVoiced, c.vi.voiced, sizeof (wasVoiced));
            c.cp = incoming;
            cacheBase (c);
            // A ramp a per-voice route moves only from now on starts, in each sounding voice, from the shared one.
            for (int i = 0; i < kMaxPolyphony; ++i)
            {
                NoteVoice& v = voices[(size_t) i];
                if (! v.active || ! v.vmod || v.slot != cur) continue;
                for (int q = 0; q < c.vi.numVoicedRamps; ++q)
                    if (const int r = c.vi.voicedRamp[q]; ! wasVoiced[r]) { v.vCur[r] = c.rt.cur[r]; v.vTgt[r] = c.rt.tgt[r]; v.vInc[r] = c.rt.inc[r]; }
            }
        }
        else
        {
            const int next = (cur + 1) % kPatchSlots;
            bool busy = false;
            for (int i = 0; i < kMaxPolyphony; ++i)
            {
                auto& v = voices[(size_t) i];
                if (v.active && v.slot == next)
                {
                    busy = true;
                    if (v.fadeInc == 0.0f) v.fadeInc = (float) (-1.0 / (0.010 * isr)); // generation limit: 10 ms fade
                    v.held = false;
                }
            }
            if (busy) return; // retry on the next block
            std::memset (c.rt.inc, 0, sizeof (c.rt.inc));
            PatchSlot& n = slots[(size_t) next];
            n.cp = incoming;
            cacheBase (n);
            cur = next;
            snapNext = true;
        }
        hasIncoming = false;
        owner.consumedGen.store (incomingGen, std::memory_order_release);
    }

    // ---- modulation / parameter evaluation -------------------------------------------------
    float sourceValue (ModSource src) const
    {
        switch (src)
        {
            case ModSource::LFO1: return lfoVal[0];
            case ModSource::LFO2: return lfoVal[1];
            case ModSource::ModEnv: return modEnvVal;
            case ModSource::ModEnv2: return modEnv2Val;
            case ModSource::Velocity: return lastVel;
            case ModSource::Keytrack: return lastKey;
            case ModSource::ModWheel: return wheelSm;
            case ModSource::Aftertouch: return atSm;
            case ModSource::VoiceVelocity: return voiceRep[0];
            case ModSource::VoiceKeytrack: return voiceRep[1];
            case ModSource::VoiceLFO: return voiceRep[2];
            case ModSource::VoiceModEnv: return voiceRep[3];
            default: break;
        }
        if (modSourceIsMacro (src)) return macroEff[(int) src - (int) ModSource::Macro1]; // after the routes into macros
        return 0.0f;
    }

    static void addMacro (const Macro& mac, float value, const float* baseNorm, const bool* exists, int codeOffset, int codeEnd, float* delta)
    {
        for (int k = 0; k < mac.numMappings; ++k)
        {
            const auto& m = mac.mappings[(size_t) k];
            const int c = m.target;
            if (c < codeOffset || c >= codeEnd) continue;
            if (exists != nullptr && ! exists[c]) continue;
            const float b = baseNorm[c - codeOffset];
            const float d = macroDelta (m, value);
            const float r = clampf (b + d, std::min (b, m.min), std::max (b, m.max));
            delta[c] += r - b;
        }
    }

    // Is route j sounding (as opposed to fading out)? The compiled patch has already switched off loops and
    // routes without a source or target (sanitizeTargets).
    static bool routeLive (const ModSlot& m, const PatchRt& rt)
    {
        if (! m.enabled || m.source == ModSource::None || m.target < 0) return false;
        if (pc::isMacroDest (m.target)) return true;
        return ! (pc::isEngine (m.target) && ! rt.exists[m.target]);
    }
    // Where route j's target can still be reached (a route fading out keeps its last target).
    static bool routeReachable (const ModSlot& m, const PatchRt& rt)
    {
        if (m.target < 0) return false;
        if (pc::isMacroDest (m.target)) return true;
        if (m.target >= pc::total) return false;
        return ! (pc::isEngine (m.target) && ! rt.exists[m.target]);
    }

    // Glides each route's depth towards its stored value (or to none when the route is off). Normalised: 0.5 = 0.
    void advanceRoutes (const PatchSlot& sl, float coef, bool snap)
    {
        const SoundPatch& es = sl.cp.data.sound;
        for (int j = 0; j < kNumModRoutes; ++j)
        {
            const auto& m = es.matrix[(size_t) j];
            // routes 1-8: the stored depth as the engine keeps it (baseNorm), so nothing changes for them
            const float stored = j < kNumModSlots ? sl.rt.baseNorm[pc::matrixDepthBase + j] : clampf (0.5f * (m.depth + 1.0f), 0.0f, 1.0f);
            const float target = routeLive (m, sl.rt) ? stored : 0.5f;
            float& v = routeDepth[j];
            if (snap) { v = target; continue; }
            v += coef * (target - v);
            if (std::fabs (target - v) < 1.0e-6f) v = target;
        }
    }

    // Fills delta[] (normalised offsets of every parameter) from the macros, quick controls and mod matrix.
    void evalModulation (PatchSlot& sl, float* delta)
    {
        const SoundPatch& es = sl.cp.data.sound;
        const PatchRt& rt = sl.rt;
        // 1. Routes into macros (D-081): the macro's effective value is its host value plus these routes. A macro
        //    source never feeds a macro (refused as a loop), and the depth of such a route is its own (macro
        //    assignments to its depth are not applied: they would depend on the value being computed).
        float macroAdd[kNumMacros] {};
        bool macroRouted[kNumMacros] {};
        for (int j = 0; j < kNumModRoutes; ++j)
        {
            const auto& m = es.matrix[(size_t) j];
            if (! pc::isMacroDest (m.target) || modSourceIsMacro (m.source) || m.source == ModSource::None) continue;
            if (routeDepth[j] == 0.5f) continue; // off (and faded out) or no depth
            const int k = m.target - pc::macroDestBase;
            const float depth = clampf (routeDepth[j], 0.0f, 1.0f) * 2.0f - 1.0f;
            macroAdd[k] += depth * applyCurve (m.curve, applyRoutePolarity (m.source, m.polarity, sourceValue (m.source)));
            macroRouted[k] = true;
        }
        for (int i = 0; i < kNumMacros; ++i) macroEff[i] = macroRouted[i] ? clampf (macroSm[i] + macroAdd[i], 0.0f, 1.0f) : macroSm[i];

        // 2. Macro assignments and quick controls, from the effective macro values.
        std::memset (delta, 0, sizeof (float) * (size_t) pc::total);
        for (int i = 0; i < kNumMacros; ++i)
        {
            addMacro (es.macros[(size_t) i], macroEff[i], rt.baseNorm, rt.exists, 0, pc::engineCount, delta);
            addMacro (es.macros[(size_t) i], macroEff[i], sl.fxBaseNorm, nullptr, pc::fxBase, pc::total, delta);
        }
        for (int i = 0; i < kNumQuick; ++i)
            addMacro (sl.cp.data.fx.quick[(size_t) i], quickSm[i], sl.fxBaseNorm, nullptr, pc::fxBase, pc::total, delta);

        // 3. Routes into parameters. Routes 1-8 also follow the macro assignments to their depth (matrix.N.depth).
        for (int j = 0; j < kNumModRoutes; ++j)
        {
            const auto& m = es.matrix[(size_t) j];
            if (pc::isMacroDest (m.target)) continue;
            if (m.target >= 0 && routeIsPerVoice (m.source, m.target)) continue; // computed for each voice (voiceTick)
            const bool live = routeLive (m, rt);
            if (! live && (routeDepth[j] == 0.5f || ! routeReachable (m, rt) || m.source == ModSource::None)) continue;
            const int c = m.target;
            float depthNorm = routeDepth[j];
            if (j < kNumModSlots) depthNorm += delta[pc::matrixDepthBase + j];
            const float depth = clampf (depthNorm, 0.0f, 1.0f) * 2.0f - 1.0f;
            delta[c] += depth * applyCurve (m.curve, applyRoutePolarity (m.source, m.polarity, sourceValue (m.source)));
        }
    }

    void advanceModSources (PatchSlot& sl, float dt)
    {
        const SoundPatch& es = sl.cp.data.sound;
        const PatchRt& rt = sl.rt;
        for (int i = 0; i < 2; ++i)
        {
            const auto& ls = es.engine.lfo[(size_t) i];
            float rate = rt.eff[i == 0 ? pc::lfo1Rate : pc::lfo2Rate];
            if (ls.sync) rate = (float) (bpmNow / 60.0 / syncDivBeats (ls.syncDiv));
            lfoVal[i] = lfo[i].tick (ls.shape, rate, dt);
        }
        EnvCoefs c;
        c.set (rt.eff[pc::modEnvA], rt.eff[pc::modEnvD], rt.eff[pc::modEnvS], rt.eff[pc::modEnvR], sr / kControlInterval);
        modEnvVal = modEnv.tick (c);
        if (usesModEnv2 (es) || modEnv2.stage != EnvState::Idle)
        {
            const ADSR& a2 = es.engine.modEnv2;
            EnvCoefs c2;
            c2.set (a2.a, a2.d, a2.s, a2.r, sr / kControlInterval);
            modEnv2Val = modEnv2.tick (c2);
        }
        else modEnv2Val = 0.0f;
    }

    // ---- voice modulation (D-082) ---------------------------------------------------------------
    static float voiceSource (const NoteVoice& v, ModSource s)
    {
        switch (s)
        {
            case ModSource::VoiceVelocity: return v.vel;
            case ModSource::VoiceKeytrack: return clampf ((float) (v.note - 60) / 60.0f, -1.0f, 1.0f);
            case ModSource::VoiceLFO: return v.vlfoVal;
            case ModSource::VoiceModEnv: return v.venvVal;
            default: return 0.0f;
        }
    }

    float voiceLfoRate (const LFOState& l) const { return l.sync ? (float) (bpmNow / 60.0 / syncDivBeats (l.syncDiv)) : l.rateHz; }

    // Runs the Voice LFO / Voice Mod Envelope of every voice (only when a route reads them), and the values the
    // global side reads: the newest sounding voice's (R6).
    void tickVoiceSources (const PatchSlot& sl, float dt, bool snap)
    {
        const VoiceRouteInfo& vi = sl.vi;
        const EnginePatch& ep = sl.cp.data.sound.engine;
        float lfoRate = 0.0f;
        if (vi.usesLfo)
        {
            const auto& l = ep.voiceLfo;
            lfoRate = voiceLfoRate (l);
            // Free: the clock a new note starts from. Tempo sync while the host plays: on the host's beat.
            if (l.sync && hostPlayingNow) voiceLfoClock = ppqNow / syncDivBeats (l.syncDiv);
            else voiceLfoClock += (double) lfoRate * dt;
            voiceLfoClock -= std::floor (voiceLfoClock);
        }
        if (vi.usesEnv) voiceEnvCoefs.set (ep.voiceModEnv, sr / kControlInterval);
        int newest = -1;
        for (int i = 0; i < kMaxPolyphony; ++i)
        {
            NoteVoice& v = voices[(size_t) i];
            if (! v.active) continue;
            if (vi.usesLfo) v.vlfoVal = v.vlfo.tick (ep.voiceLfo.shape, lfoRate, dt);
            if (vi.usesEnv) v.venvVal = v.venv.tick (voiceEnvCoefs);
            if (v.fadeInc == 0.0f && (newest < 0 || v.age > voices[(size_t) newest].age)) newest = i;
        }
        repVoice = newest;
        if (newest < 0) return; // no voice: the last values stay
        const NoteVoice& v = voices[(size_t) newest];
        const float t[4] = { v.vel, voiceSource (v, ModSource::VoiceKeytrack), v.vlfoVal, v.venvVal };
        const float c = snap ? 1.0f : (float) (1.0 - std::exp (-dt / 0.005));
        for (int i = 0; i < 4; ++i) voiceRep[i] += c * (t[i] - voiceRep[i]);
    }

    // The per-voice routes of one voice: their offsets, the voice's own targets of the ramps they move (and of its
    // frequencies), glided like the shared ramps. A destination a route of this voice does not move (offset 0)
    // gets exactly the shared value.
    void voiceTick (NoteVoice& v, const PatchSlot& sl, const float* delta, float cF, float invLen, bool snap)
    {
        const VoiceRouteInfo& vi = sl.vi;
        const PatchRt& rt = sl.rt;
        const SoundPatch& es = sl.cp.data.sound;
        if (! v.vmod)
        {
            // from the shared ramps (a route was added while the note sounds)
            for (int i = 0; i < vi.numVoicedRamps; ++i)
            {
                const int r = vi.voicedRamp[i];
                v.vCur[r] = rt.cur[r]; v.vTgt[r] = rt.tgt[r]; v.vInc[r] = rt.inc[r];
            }
            v.vmod = true;
        }
        float vd[kNumModRoutes] {};
        for (int i = 0; i < vi.numRoutes; ++i)
        {
            const int j = vi.route[i];
            const auto& m = es.matrix[(size_t) j];
            if (! routeLive (m, rt) && routeDepth[j] == 0.5f) continue;
            float depthNorm = routeDepth[j];
            if (j < kNumModSlots) depthNorm += delta[pc::matrixDepthBase + j];
            const float depth = clampf (depthNorm, 0.0f, 1.0f) * 2.0f - 1.0f;
            vd[vi.routeCode[i]] += depth * applyCurve (m.curve, applyRoutePolarity (m.source, m.polarity, voiceSource (v, m.source)));
        }
        if (vi.freq)
        {
            for (int k = 0; k < kNumOps; ++k)
            {
                v.vRatio[k] = rt.eff[pc::op (k, kOpRatio)];
                v.vFixed[k] = rt.eff[pc::op (k, kOpFixedHz)];
                v.vDetune[k] = rt.eff[pc::op (k, kOpDetune)];
            }
            v.vPitch = rt.eff[pc::pitch];
        }
        float rampT[kNumRamps];
        for (int i = 0; i < vi.numCodes; ++i)
        {
            const int c = vi.code[i];
            v.vDelta[i] = vd[i];
            const float eff = vd[i] == 0.0f ? rt.eff[c] : fromNorm (paramDesc (c), rt.baseNorm[c] + delta[c] + vd[i]);
            if (const int r = vi.codeRamp[i]; r >= 0) rampT[r] = eff;
            else if (c == pc::pitch) v.vPitch = eff;
            else
            {
                const int k = c / kOpFieldCount, f = c % kOpFieldCount;
                if (f == kOpRatio) v.vRatio[k] = eff;
                else if (f == kOpFixedHz) v.vFixed[k] = eff;
                else if (f == kOpDetune) v.vDetune[k] = eff;
            }
        }
        if (vi.voiced[kRampNorm])
        {
            const EnginePatch& ep = es.engine;
            float carrierSum = 0.0f;
            for (int k = 0; k < kNumOps; ++k)
                if (ep.operators[(size_t) k].enabled)
                    carrierSum += vi.voiced[kRampCarrier + k] ? rampT[kRampCarrier + k] : rt.eff[pc::op (k, kOpCarrierGain)];
            rampT[kRampNorm] = 1.0f / std::sqrt (std::max (1.0f, carrierSum));
        }
        for (int i = 0; i < vi.numVoicedRamps; ++i)
        {
            const int r = vi.voicedRamp[i];
            if (snap) { v.vCur[r] = v.vTgt[r] = rampT[r]; v.vInc[r] = 0.0f; }
            else
            {
                v.vTgt[r] += cF * (rampT[r] - v.vTgt[r]);
                v.vInc[r] = (v.vTgt[r] - v.vCur[r]) * invLen;
            }
        }
    }

    static bool usesModEnv2 (const SoundPatch& s)
    {
        for (const auto& m : s.matrix) if (m.enabled && m.source == ModSource::ModEnv2) return true;
        return false;
    }

    void controlTick()
    {
        const bool snap = snapNext;
        snapNext = false;
        tickStart = true;
        const float dt = (float) (kControlInterval / sr);
        const float cH = snap ? 1.0f : (float) (1.0 - std::exp (-dt / 0.015));
        const float cF = snap ? 1.0f : (float) (1.0 - std::exp (-dt / 0.004));
        for (int i = 0; i < kNumMacros; ++i) macroSm[i] += cH * (clampf (hostNow.macro[(size_t) i], 0.0f, 1.0f) - macroSm[i]);
        for (int i = 0; i < kNumQuick; ++i) quickSm[i] += cH * (clampf (hostNow.quick[(size_t) i], 0.0f, 1.0f) - quickSm[i]);
        detuneSm += cH * (clampf (hostNow.detune, 0.0f, 50.0f) - detuneSm);
        spreadSm += cH * (clampf (hostNow.spread, 0.0f, 100.0f) - spreadSm);
        bendSm += cF * (bendTarget - bendSm);
        wheelSm += cH * (wheelTarget - wheelSm);
        atSm += cH * (atTarget - atSm);

        PatchSlot& sl = slots[(size_t) cur];
        PatchRt& rt = sl.rt;
        const EnginePatch& ep = sl.cp.data.sound.engine;

        // Global mod envelope gate.
        bool gateOn = false;
        for (int i = 0; i < kMaxPolyphony; ++i)
            gateOn = gateOn || (voices[(size_t) i].active && ! voices[(size_t) i].releasing && voices[(size_t) i].fadeInc == 0.0f);
        if (! gateOn) { modEnv.gateOff(); modEnv2.gateOff(); }

        float delta[pc::total];
        if (snap) std::memcpy (rt.eff, rt.basePhys, sizeof (rt.eff));
        advanceModSources (sl, dt);
        tickVoiceSources (sl, dt, snap);
        advanceRoutes (sl, cH, snap);
        evalModulation (sl, delta);
        std::memcpy (lastDelta, delta, sizeof (lastDelta));

        for (int c = 0; c < pc::engineCount; ++c)
        {
            if (! rt.exists[c]) continue;
            rt.eff[c] = delta[c] == 0.0f ? rt.basePhys[c] : fromNorm (paramDesc (c), rt.baseNorm[c] + delta[c]);
        }
        {
            float target[kNumRamps] {};
            float carrierSum = 0.0f;
            for (int k = 0; k < kNumOps; ++k)
            {
                target[kRampLevel + k] = rt.eff[pc::op (k, kOpLevel)];
                target[kRampCarrier + k] = rt.eff[pc::op (k, kOpCarrierGain)];
                target[kRampFeedback + k] = rt.eff[pc::op (k, kOpFeedback)];
                if (ep.operators[(size_t) k].enabled) carrierSum += target[kRampCarrier + k];
                rt.env[k].set (rt.eff[pc::op (k, kOpEnvA)], rt.eff[pc::op (k, kOpEnvD)], rt.eff[pc::op (k, kOpEnvS)],
                               rt.eff[pc::op (k, kOpEnvR)], isr);
            }
            for (int e = 0; e < ep.numEdges; ++e)
                target[kRampEdge + e] = rt.eff[pc::edge (ep.edges[(size_t) e].from, ep.edges[(size_t) e].to)];
            target[kRampNorm] = 1.0f / std::sqrt (std::max (1.0f, carrierSum));
            const float invLen = 1.0f / (float) (kControlInterval * os);
            for (int r = 0; r < kNumRamps; ++r)
            {
                if (snap) { rt.cur[r] = rt.tgt[r] = target[r]; rt.inc[r] = 0.0f; }
                else
                {
                    rt.tgt[r] += cF * (target[r] - rt.tgt[r]);
                    rt.inc[r] = (rt.tgt[r] - rt.cur[r]) * invLen;
                }
            }
            // Per-voice routes (D-082). A voice of an older generation keeps its values (it is fading out).
            for (int i = 0; i < kMaxPolyphony; ++i)
            {
                NoteVoice& v = voices[(size_t) i];
                if (! v.active) continue;
                if (v.slot != cur)
                {
                    if (v.vmod) { const auto& ovi = slots[(size_t) v.slot].vi; for (int q = 0; q < ovi.numVoicedRamps; ++q) v.vInc[ovi.voicedRamp[q]] = 0.0f; }
                    continue;
                }
                if (sl.vi.any) voiceTick (v, sl, delta, cF, invLen, snap);
                else v.vmod = false;
            }
        }

        // Filter and output gains (preset level and pan).
        {
            filter.setTarget (ep.filter.type, rt.eff[pc::filterCutoff], rt.eff[pc::filterRes], rt.eff[pc::filterDrive]);
            const float lvl = clampf (rt.eff[pc::level], 0.0f, 2.0f);
            const float pan = clampf (rt.eff[pc::pan], -1.0f, 1.0f);
            outGainT[0] = lvl * (pan > 0.0f ? 1.0f - pan : 1.0f);
            outGainT[1] = lvl * (pan < 0.0f ? 1.0f + pan : 1.0f);
            if (snap) { outGain[0] = outGainT[0]; outGain[1] = outGainT[1]; }
        }

        // FX parameters (macros, quick controls and mod matrix).
        for (int t = 0; t < kNumFx; ++t)
            for (int p = 0; p < kFxParams; ++p)
            {
                const auto& d = fxParamDesc (t, p);
                if (d.name == nullptr) continue;
                const float dl = delta[pc::fx (t, p)];
                fxEff[t][p] = (dl == 0.0f || (d.flags & kFlagDiscrete)) ? sl.cp.data.fx.proc[(size_t) t].p[(size_t) p]
                                                                         : fromNorm (d, sl.fxBaseNorm[t * kFxParams + p] + dl);
            }
        fx.setParams (sl.cp.data.fx, fxEff, hostNow.fxBypassAll, bpmNow);
        {
            const float dl = delta[pc::portamento];
            portaEff = dl == 0.0f ? sl.cp.data.perf.portamento
                                  : fromNorm (paramDesc (pc::portamento), sl.fxBaseNorm[pc::portamento - pc::fxBase] + dl);
        }

        // Preset Level (D-083): the host parameter when there is one, else the patch's own value. A host value that only
        // differs by the parameter's rounding from the stored one uses the stored one (the same sound as before 0.2).
        float presetDb = sl.cp.data.out.levelDb;
        if (hostNow.hasPresetLevel)
        {
            const float live = clampf (hostNow.presetLevelDb, -24.0f, 12.0f) + sl.cp.levelTrimDb;
            if (std::fabs (live - sl.cp.data.out.levelDb) > 1.0e-4f) presetDb = live;
        }
        masterGainT = dbToGain (clampf (hostNow.gainDb, -60.0f, 12.0f) + presetDb);
        if (hostNow.gainDb <= -59.95f) masterGainT = 0.0f;
        if (snap) masterGain = masterGainT;
    }

    // ---- voice management -------------------------------------------------------------------
    const PerformanceState& perf() const { return slots[(size_t) cur].cp.data.perf; }

    void triggerMod()
    {
        modEnv.gateOn();
        modEnv2.gateOn();
        const auto& e = slots[(size_t) cur].cp.data.sound.engine;
        for (int i = 0; i < 2; ++i)
            if (e.lfo[(size_t) i].retrig) lfo[i].retrigger (e.lfo[(size_t) i].phase);
    }

    void startVoice (NoteVoice& v, int note, float vel)
    {
        const PatchSlot& sl = slots[(size_t) cur];
        v.active = true;
        v.held = true;
        v.sustained = v.releasing = false;
        v.fresh = true;
        v.note = note;
        v.vel = vel;
        v.age = ++ageCounter;
        v.slot = cur;
        v.unison = std::min (std::max (hostNow.unison, 1), kMaxUnison);
        v.fade = 1.0f;
        v.fadeInc = 0.0f;
        v.hasPending = v.pendReleased = false;
        v.releaseSamples = 0.0;
        v.pitchTarget = (float) (note - 69);
        v.pitchNow = (portaEff > 0.0f && haveLastPitch) ? lastPitch : v.pitchTarget;
        lastPitch = v.pitchTarget;
        haveLastPitch = true;
        const EnginePatch& ep = sl.cp.data.sound.engine;
        for (int k = 0; k < kNumOps; ++k)
        {
            v.env[k].value = 0.0f;
            v.env[k].gateOn();
            const auto& op = ep.operators[(size_t) k];
            for (int u = 0; u < kMaxUnison; ++u)
            {
                double ph = op.keySync ? (double) op.phaseOffset * kTwoPi : freeRun[k];
                if (u > 0) ph += (double) hash01 ((uint32_t) u, (uint32_t) k) * kTwoPi;
                ph = std::fmod (ph, kTwoPi);
                v.op[u][k] = OpRt {};
                v.op[u][k].phase = ph;
            }
        }
        lastVel = vel;
        lastKey = clampf ((float) (note - 60) / 60.0f, -1.0f, 1.0f);
        triggerMod();
        startVoiceMod (v, (int) (&v - voices.get()));
    }

    // A new note: the Voice LFO starts (Retrigger: at its start phase; Free: where the running clock is), the Voice
    // Mod Envelope starts from 0, and a voice of a patch with per-voice routes starts at its own values.
    void startVoiceMod (NoteVoice& v, int index)
    {
        const PatchSlot& sl = slots[(size_t) cur];
        const auto& l = sl.cp.data.sound.engine.voiceLfo;
        v.vlfo.reset (0x5EEDu + (uint64_t) index * 7919u + v.age * 104729u, l.retrig ? l.phase : (float) voiceLfoClock + l.phase);
        v.vlfoVal = v.vlfo.tick (l.shape, 0.0f, 0.0f); // the value at the start phase (does not advance)
        v.venv = EnvState {};
        v.venv.gateOn();
        v.venvVal = 0.0f;
        std::memset (v.vDelta, 0, sizeof (v.vDelta));
        v.vmod = false;
        if (sl.vi.any)
            voiceTick (v, sl, lastDelta, 1.0f, 1.0f / (float) (kControlInterval * os), true);
    }

    void releaseVoice (NoteVoice& v)
    {
        v.held = v.sustained = false;
        if (v.releasing) return;
        v.releasing = true;
        for (auto& e : v.env) e.gateOff();
        v.venv.gateOff();
    }

    void fadeVoice (NoteVoice& v, double seconds)
    {
        if (v.fadeInc == 0.0f) v.fadeInc = (float) (-1.0 / (seconds * isr));
        v.held = v.sustained = false;
    }

    void retriggerVoice (NoteVoice& v, int note, float vel, bool legato)
    {
        v.note = note;
        v.pitchTarget = (float) (note - 69);
        if (portaEff <= 0.0f) v.pitchNow = v.pitchTarget;
        lastPitch = v.pitchTarget;
        v.held = true;
        v.sustained = false;
        lastKey = clampf ((float) (note - 60) / 60.0f, -1.0f, 1.0f);
        if (legato && ! v.releasing) return;
        v.vel = vel;
        v.releasing = false;
        v.releaseSamples = 0.0;
        for (auto& e : v.env) e.gateOn();
        // the voice sources restart as the operator envelopes do (from where they are); legato keeps them running
        v.venv.gateOn();
        if (const auto& l = slots[(size_t) cur].cp.data.sound.engine.voiceLfo; l.retrig) v.vlfo.retrigger (l.phase);
        lastVel = vel;
        triggerMod();
    }

    NoteVoice* findMonoVoice()
    {
        NoteVoice* best = nullptr;
        for (int i = 0; i < kMaxPolyphony; ++i)
        {
            auto& v = voices[(size_t) i];
            if (v.active && v.fadeInc == 0.0f && (best == nullptr || v.age > best->age)) best = &v;
        }
        return best;
    }

    void noteOn (int note, float vel)
    {
        if (perf().mono)
        {
            for (int i = 0; i < monoCount; ++i)
                if (monoStack[i].note == note) { for (int j = i; j + 1 < monoCount; ++j) monoStack[j] = monoStack[j + 1]; --monoCount; break; }
            if (monoCount == 16) { for (int j = 0; j + 1 < monoCount; ++j) monoStack[j] = monoStack[j + 1]; --monoCount; }
            monoStack[monoCount++] = { note, vel };
            if (NoteVoice* v = findMonoVoice())
            {
                // Any additional voices left over from poly mode are released.
                for (int i = 0; i < kMaxPolyphony; ++i)
                    if (&voices[(size_t) i] != v && voices[(size_t) i].active) releaseVoice (voices[(size_t) i]);
                if (v->slot != cur) { fadeVoice (*v, 0.005); v->hasPending = true; v->pendNote = note; v->pendVel = vel; v->pendReleased = false; return; }
                retriggerVoice (*v, note, vel, perf().legato);
                return;
            }
            // No playable mono voice, but one is fading out with a note queued behind it (the
            // patch was swapped a moment ago): replace the queued note instead of adding a voice.
            for (int i = 0; i < kMaxPolyphony; ++i)
            {
                auto& fading = voices[(size_t) i];
                if (fading.active && fading.hasPending) { fading.pendNote = note; fading.pendVel = vel; fading.pendReleased = false; return; }
            }
        }
        else
        {
            for (int i = 0; i < kMaxPolyphony; ++i)
            {
                auto& v = voices[(size_t) i];
                if (v.active && v.note == note && ! v.releasing && v.fadeInc == 0.0f) releaseVoice (v);
            }
        }

        const int unison = std::min (std::max (hostNow.unison, 1), kMaxUnison);
        const int maxNotes = perf().mono ? 1 : std::min (std::max (hostNow.polyphony, 1), kMaxPolyphony);
        int notes = 0, subs = 0;
        for (int i = 0; i < kMaxPolyphony; ++i)
        {
            const auto& v = voices[(size_t) i];
            if (v.active && v.fadeInc == 0.0f) { ++notes; subs += v.unison; }
        }
        NoteVoice* target = nullptr;
        while (notes >= maxNotes || subs + unison > kMaxSubVoices) // SPEC §5.1 budget
        {
            NoteVoice* victim = nullptr;
            for (int pass = 0; pass < 2 && victim == nullptr; ++pass)
                for (int i = 0; i < kMaxPolyphony; ++i)
                {
                    auto& v = voices[(size_t) i];
                    if (! v.active || v.fadeInc != 0.0f) continue;
                    if (pass == 0 && ! v.releasing) continue;
                    if (victim == nullptr || v.age < victim->age) victim = &v;
                }
            if (victim == nullptr) break;
            fadeVoice (*victim, 0.005);
            --notes;
            subs -= victim->unison;
            if (target == nullptr) target = victim;
        }
        if (target == nullptr)
        {
            for (int i = 0; i < kMaxPolyphony && target == nullptr; ++i)
                if (! voices[(size_t) i].active) { startVoice (voices[(size_t) i], note, vel); return; }
            for (int i = 0; i < kMaxPolyphony && target == nullptr; ++i)
                if (voices[(size_t) i].fadeInc != 0.0f && ! voices[(size_t) i].hasPending) target = &voices[(size_t) i];
            if (target == nullptr) return; // every voice is fading with a queued note: drop
        }
        target->hasPending = true;
        target->pendNote = note;
        target->pendVel = vel;
        target->pendReleased = false;
    }

    void noteOff (int note)
    {
        for (int i = 0; i < kMaxPolyphony; ++i)
            if (voices[(size_t) i].hasPending && voices[(size_t) i].pendNote == note) voices[(size_t) i].pendReleased = true;

        if (perf().mono || monoCount > 0)
        {
            bool wasTop = monoCount > 0 && monoStack[monoCount - 1].note == note;
            for (int i = 0; i < monoCount; ++i)
                if (monoStack[i].note == note) { for (int j = i; j + 1 < monoCount; ++j) monoStack[j] = monoStack[j + 1]; --monoCount; break; }
            if (perf().mono)
            {
                NoteVoice* v = findMonoVoice();
                if (v != nullptr && v->note == note)
                {
                    if (wasTop && monoCount > 0) { retriggerVoice (*v, monoStack[monoCount - 1].note, monoStack[monoCount - 1].vel, perf().legato); return; }
                    if (monoCount > 0) return;
                }
                if (monoCount == 0)
                {
                    // Last key up: nothing may keep sounding. This also catches voices left over
                    // from poly mode (the patch became mono while several keys were down).
                    for (int i = 0; i < kMaxPolyphony; ++i)
                    {
                        auto& held = voices[(size_t) i];
                        if (! held.active || ! held.held || held.fadeInc != 0.0f) continue;
                        if (pedal) { held.held = false; held.sustained = true; }
                        else releaseVoice (held);
                    }
                    return;
                }
                // Other keys are still down and the mono voice plays another note: fall through
                // and release any leftover voice that still holds this one.
            }
        }
        for (int i = 0; i < kMaxPolyphony; ++i)
        {
            auto& v = voices[(size_t) i];
            if (! v.active || v.note != note || ! v.held || v.fadeInc != 0.0f) continue;
            if (pedal) { v.held = false; v.sustained = true; }
            else releaseVoice (v);
        }
    }

    void handleEvent (const MidiEvent& e)
    {
        switch (e.type)
        {
            case MidiEvent::NoteOn:
                if (e.data2 > 0 && e.data1 < 128) { noteOn (e.data1, (float) std::min<int> (e.data2, 127) / 127.0f); break; }
                [[fallthrough]];
            case MidiEvent::NoteOff:
                if (e.data1 < 128) noteOff (e.data1);
                break;
            case MidiEvent::PitchBend: bendTarget = clampf (e.bend, -1.0f, 1.0f); break;
            case MidiEvent::ChannelPressure: atTarget = (float) std::min<int> (e.data1 ? e.data1 : e.data2, 127) / 127.0f; break;
            case MidiEvent::Controller:
                if (e.data1 == 1) wheelTarget = (float) std::min<int> (e.data2, 127) / 127.0f;
                else if (e.data1 == 64)
                {
                    const bool down = e.data2 >= 64;
                    if (pedal && ! down)
                        for (int i = 0; i < kMaxPolyphony; ++i)
                            if (voices[(size_t) i].active && voices[(size_t) i].sustained) releaseVoice (voices[(size_t) i]);
                    pedal = down;
                }
                break;
            case MidiEvent::AllNotesOff:
                monoCount = 0;
                pedal = false;
                for (int i = 0; i < kMaxPolyphony; ++i)
                {
                    voices[(size_t) i].hasPending = false;
                    if (voices[(size_t) i].active) releaseVoice (voices[(size_t) i]);
                }
                break;
            case MidiEvent::AllSoundOff:
                monoCount = 0;
                pedal = false;
                for (int i = 0; i < kMaxPolyphony; ++i)
                {
                    voices[(size_t) i].hasPending = false;
                    if (voices[(size_t) i].active) fadeVoice (voices[(size_t) i], 0.005);
                }
                break;
            default: break;
        }
    }

    // ---- rendering ----------------------------------------------------------------------------
    // Renders the operators of a voice into bus[]. Returns true while any carrier is audible.
    bool renderVoiceOps (NoteVoice& v, PatchSlot& sl, int ilen)
    {
        const CompiledEngine& ce = sl.cp.engine;
        const EnginePatch& ep = sl.cp.data.sound.engine;
        PatchRt& rt = sl.rt;
        const float velInv = 1.0f - v.vel;
        // Ramps: the voice's own where a per-voice route moves them (D-082), the shared ones otherwise.
        const bool vm = v.vmod;
        const bool* voiced = sl.vi.voiced;
        const auto rCur = [&] (int r) { return vm && voiced[r] ? v.vCur[r] : rt.cur[r]; };
        const auto rInc = [&] (int r) { return vm && voiced[r] ? v.vInc[r] : rt.inc[r]; };

        bool alive = false;
        for (int a = 0; a < ce.numActive; ++a)
        {
            const int k = ce.order[a];
            EnvState& e = v.env[k];
            const EnvCoefs& c = rt.env[k];
            const float velScale = 1.0f - rt.eff[pc::op (k, kOpVelToLevel)] * velInv;
            float lvl = rCur (kRampLevel + k) * velScale;
            const float lvlInc = rInc (kRampLevel + k) * velScale;
            float* amp = ampBuf[k];
            for (int i = 0; i < ilen; ++i) { amp[i] = e.tick (c) * lvl; lvl += lvlInc; }
            const bool carrier = rCur (kRampCarrier + k) > 1.0e-6f || rInc (kRampCarrier + k) != 0.0f;
            if (carrier && e.stage != EnvState::Idle && ! (e.stage == EnvState::Decay && e.value < 2.0e-5f && c.sustain < 2.0e-5f))
                alive = true;
        }

        // Per-sample output gain: steal fade * normalisation.
        {
            float f = v.fade, nrm = rCur (kRampNorm);
            const float fInc = v.fadeInc, nInc = rInc (kRampNorm);
            const float base = kVoiceGain / std::sqrt ((float) v.unison);
            for (int i = 0; i < ilen; ++i)
            {
                gainBuf[i] = (f > 0.0f ? f : 0.0f) * nrm * base;
                f += fInc; nrm += nInc;
            }
        }

        const bool retarget = tickStart || v.fresh;
        const float bendSemis = bendSm * ep.pitchBendRange;
        const float noteSemis = v.pitchNow + bendSemis;
        const bool vf = vm && sl.vi.freq;
        const float pitchMod = vf ? v.vPitch : rt.eff[pc::pitch];
        // Frequency glides are scheduled once per control tick so the result is block-size independent.
        const double tickSmooth = 1.0 - std::exp (-(double) kControlInterval / (0.004 * sr));
        const double maxInc = kTwoPi * 0.45;
        float* bl = bus[0];
        float* br = bus[1];

        for (int u = 0; u < v.unison; ++u)
        {
            const float pos = v.unison > 1 ? 2.0f * (float) u / (float) (v.unison - 1) - 1.0f : 0.0f;
            const float uniCents = detuneSm * pos;
            const float ang = (pos * spreadSm * 0.01f + 1.0f) * 0.78539816f;
            const float panL = std::cos (ang) * 1.41421356f, panR = std::sin (ang) * 1.41421356f;
            bool mixStarted = false;

            for (int a = 0; a < ce.numActive; ++a)
            {
                const int k = ce.order[a];
                const auto& opS = ep.operators[(size_t) k];
                OpRt& o = v.op[u][k];

                if (retarget)
                {
                    const float kt = rt.eff[pc::op (k, kOpKeyTracking)];
                    const float detune = vf ? v.vDetune[k] : rt.eff[pc::op (k, kOpDetune)];
                    const float ratio = vf ? v.vRatio[k] : rt.eff[pc::op (k, kOpRatio)];
                    const float fixedHz = vf ? v.vFixed[k] : rt.eff[pc::op (k, kOpFixedHz)];
                    const float semis = noteSemis * kt + (detune + uniCents) * 0.01f + pitchMod;
                    const double baseHz = opS.pitchMode == PitchMode::Ratio ? 440.0 * ratio : (double) fixedHz;
                    const double hz = baseHz * std::exp2 ((double) semis / 12.0);
                    const double targetInc = std::min (kTwoPi * hz / isr, maxInc);
                    if (v.fresh) { o.inc = targetInc; o.dInc = 0.0; }
                    else o.dInc = tickSmooth * (targetInc - o.inc) / (double) (kControlInterval * os);
                    int size = 0;
                    o.tbl = tables->select (opS.waveform, hz, isr, size);
                    o.mask = size - 1;
                    o.scale = (float) size / kTwoPiF;
                }
                const double dInc = o.dInc;
                const float* tbl = o.tbl;
                const int mask = o.mask;
                const float scale = o.scale;

                // Phase-modulation input from earlier operators (already rendered: DAG order).
                const int nIn = ce.inCount[k];
                for (int j = 0; j < nIn; ++j)
                {
                    const int from = ce.inFrom[k][j], edge = ce.inEdge[k][j];
                    const float vs = 1.0f - rt.eff[pc::op (from, kOpVelToIndex)] * velInv;
                    float idx = rCur (kRampEdge + edge) * vs;
                    const float idxInc = rInc (kRampEdge + edge) * vs;
                    const float* src = outBuf[from];
                    if (j == 0) for (int i = 0; i < ilen; ++i) { modBuf[i] = idx * src[i]; idx += idxInc; }
                    else for (int i = 0; i < ilen; ++i) { modBuf[i] += idx * src[i]; idx += idxInc; }
                }

                float fb = rCur (kRampFeedback + k);
                const float fbInc = rInc (kRampFeedback + k);
                const bool hasFb = fb > 0.0f || fbInc != 0.0f;
                double ph = o.phase, inc = o.inc;
                float p1 = o.p1, p2 = o.p2;
                const float* amp = ampBuf[k];
                float* out = outBuf[k];
                if (hasFb)
                {
                    for (int i = 0; i < ilen; ++i)
                    {
                        // Self feedback uses previous samples only (mean of n-1, n-2 suppresses hunting).
                        float mod = fb * 0.5f * (p1 + p2);
                        if (nIn > 0) mod += modBuf[i];
                        const float y = amp[i] * tableLookup (tbl, mask, ((float) ph + mod) * scale);
                        p2 = p1; p1 = y; out[i] = y;
                        fb += fbInc; ph += inc; inc += dInc;
                        if (ph >= kTwoPi) ph -= kTwoPi;
                    }
                }
                else if (nIn > 0)
                {
                    for (int i = 0; i < ilen; ++i)
                    {
                        out[i] = amp[i] * tableLookup (tbl, mask, ((float) ph + modBuf[i]) * scale);
                        ph += inc; inc += dInc;
                        if (ph >= kTwoPi) ph -= kTwoPi;
                    }
                    p1 = p2 = out[ilen - 1];
                }
                else
                {
                    for (int i = 0; i < ilen; ++i)
                    {
                        out[i] = amp[i] * tableLookup (tbl, mask, (float) ph * scale);
                        ph += inc; inc += dInc;
                        if (ph >= kTwoPi) ph -= kTwoPi;
                    }
                    p1 = p2 = out[ilen - 1];
                }
                o.phase = ph;
                o.inc = inc;
                o.p1 = sanitize (p1);
                o.p2 = sanitize (p2);

                float cg = rCur (kRampCarrier + k);
                const float cgInc = rInc (kRampCarrier + k);
                if (cg > 0.0f || cgInc != 0.0f)
                {
                    if (! mixStarted) { for (int i = 0; i < ilen; ++i) { mixBuf[i] = cg * out[i]; cg += cgInc; } mixStarted = true; }
                    else for (int i = 0; i < ilen; ++i) { mixBuf[i] += cg * out[i]; cg += cgInc; }
                }
            }
            if (mixStarted)
                for (int i = 0; i < ilen; ++i)
                {
                    const float x = mixBuf[i] * gainBuf[i];
                    bl[i] += x * panL;
                    br[i] += x * panR;
                }
        }
        return alive;
    }

    void renderVoice (NoteVoice& v, int ilen)
    {
        PatchSlot& sl = slots[(size_t) v.slot];
        const float porta = portaEff;
        if (porta <= 0.0f) v.pitchNow = v.pitchTarget;
        else if (tickStart && ! v.fresh)
            v.pitchNow += (float) (1.0 - std::exp (-(double) kControlInterval / (porta * 0.25 * sr))) * (v.pitchTarget - v.pitchNow);

        const bool alive = renderVoiceOps (v, sl, ilen);
        v.fresh = false;
        if (v.vmod)
            for (int i = 0; i < sl.vi.numVoicedRamps; ++i) { const int r = sl.vi.voicedRamp[i]; v.vCur[r] += v.vInc[r] * (float) ilen; }
        v.fade += v.fadeInc * (float) ilen;
        if (v.releasing) v.releaseSamples += ilen;

        bool finished = v.fade <= 0.0f || ! alive || (v.releasing && v.releaseSamples > 41.0 * isr);
        if (v.fadeInc != 0.0f && v.fade > 0.0f) finished = false; // let fades complete
        if (! finished) return;

        const bool pending = v.hasPending, pendRel = v.pendReleased;
        const int pn = v.pendNote;
        const float pv = v.pendVel;
        v.active = false;
        v.hasPending = false;
        v.fadeInc = 0.0f;
        if (pending)
        {
            startVoice (v, pn, pv);
            if (pendRel) { if (pedal) { v.held = false; v.sustained = true; } else releaseVoice (v); }
        }
    }

    void renderChunk (float* outL, float* outR, int len, double ppq, double beatsPerSample)
    {
        const int ilen = len * os;
        int activeNotes = 0;
        for (int i = 0; i < kMaxPolyphony; ++i) activeNotes += voices[(size_t) i].active ? 1 : 0;

        float* host[2] = { hostBuf[0], hostBuf[1] };
        const bool voiceWork = activeNotes > 0 || silentSamples < (int) (kTailSeconds * sr);
        if (voiceWork)
        {
            for (int ch = 0; ch < 2; ++ch) std::memset (bus[ch], 0, sizeof (float) * (size_t) ilen);
            for (int i = 0; i < kMaxPolyphony; ++i)
                if (voices[(size_t) i].active) renderVoice (voices[(size_t) i], ilen);
            silentSamples = activeNotes > 0 ? 0 : silentSamples + len;
            tickStart = false;

            for (int ch = 0; ch < 2; ++ch)
            {
                const float* in = bus[ch];
                float* out = host[ch];
                if (os == 1) std::memcpy (out, in, sizeof (float) * (size_t) len);
                else if (os == 2) for (int i = 0; i < len; ++i) out[i] = dec2[ch].decimate (in[2 * i], in[2 * i + 1]);
                else
                    for (int i = 0; i < len; ++i)
                    {
                        const float x0 = dec1[ch].decimate (in[4 * i], in[4 * i + 1]);
                        const float x1 = dec1[ch].decimate (in[4 * i + 2], in[4 * i + 3]);
                        out[i] = dec2[ch].decimate (x0, x1);
                    }
            }
            const float dcR = (float) (1.0 - kTwoPi * kDcBlockHz / sr);
            for (int ch = 0; ch < 2; ++ch) dcBlock[ch].process (host[ch], len, dcR);
            filter.process (host[0], host[1], len);
        }
        else
        {
            std::memset (host[0], 0, sizeof (float) * (size_t) len);
            std::memset (host[1], 0, sizeof (float) * (size_t) len);
        }

        // Advance the current slot's ramps and the free-running phases.
        {
            PatchSlot& sl = slots[(size_t) cur];
            for (int r = 0; r < kNumRamps; ++r) sl.rt.cur[r] += sl.rt.inc[r] * (float) ilen;
            const EnginePatch& ep = sl.cp.data.sound.engine;
            for (int k = 0; k < kNumOps; ++k)
            {
                const auto& op = ep.operators[(size_t) k];
                const double hz = op.pitchMode == PitchMode::Ratio ? 440.0 * op.ratio : (double) op.fixedHz;
                freeRun[k] = std::fmod (freeRun[k] + kTwoPi * hz * (double) len / sr, kTwoPi);
            }
        }

        // Preset level / pan (both can be modulated).
        const float cg = onePoleCoef (0.005, sr);
        for (int i = 0; i < len; ++i)
        {
            outGain[0] += cg * (outGainT[0] - outGain[0]);
            outGain[1] += cg * (outGainT[1] - outGain[1]);
            outL[i] = host[0][i] * outGain[0];
            outR[i] = host[1][i] * outGain[1];
        }

        gate.process (outL, outR, len, perf().gate, hostNow.gateEnabled, ppq, beatsPerSample);
        fx.process (outL, outR, len);

        const float hp = clampf (hostNow.pan, -1.0f, 1.0f);
        const float pl = hp > 0.0f ? 1.0f - hp : 1.0f, pr = hp < 0.0f ? 1.0f + hp : 1.0f;
        for (int i = 0; i < len; ++i)
        {
            masterGain += cg * (masterGainT - masterGain);
            outL[i] = softLimit (sanitize (outL[i] * masterGain * pl));
            outR[i] = softLimit (sanitize (outR[i] * masterGain * pr));
        }
    }

    // Transparent below +/-0.9, smooth knee to a hard ceiling of 1.0.
    static inline float softLimit (float x)
    {
        const float ax = std::fabs (x);
        if (ax <= 0.9f) return x;
        const float over = (ax - 0.9f) * 10.0f;
        const float y = 0.9f + 0.1f * (over / (1.0f + over));
        return x < 0.0f ? -y : y;
    }
};

// =========================================================================================
SynthEngine::SynthEngine() : impl (std::make_unique<Impl> (*this))
{
    impl->mail.reset (new CompiledPatch[kMailSlots]);
    impl->slots.reset (new PatchSlot[kPatchSlots]);
    impl->voices.reset (new NoteVoice[kMaxPolyphony]);
    CompiledPatch init;
    compilePatch (makeInitPatchData(), init);
    for (int i = 0; i < kPatchSlots; ++i) impl->slots[(size_t) i].cp = init;
    impl->cacheBase (impl->slots[0]);
    prepare (48000.0, 512);
}

SynthEngine::~SynthEngine() = default;

int SynthEngine::latencyForQuality (int quality)
{
    const int osLatency = quality <= 0 ? 0 : (quality == 1 ? kDecimK2 : (kDecimK1 + 2 * kDecimK2) / 2);
    return osLatency + FxChain::kLatencySamples;
}

int SynthEngine::effectiveMaxNotes (int polyphony, int unison)
{
    polyphony = std::min (std::max (polyphony, 1), kMaxPolyphony);
    unison = std::min (std::max (unison, 1), kMaxUnison);
    return std::max (1, std::min (polyphony, kMaxSubVoices / unison));
}

void SynthEngine::prepare (double sampleRate, int maxBlockSize)
{
    auto& d = *impl;
    d.tables = &Tables::get();
    d.sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    d.filter.prepare (d.sr);
    d.gate.prepare (d.sr);
    d.fx.prepare (d.sr);
    d.performer.prepare (d.sr);
    d.setOversampling (activeQuality.load());
    d.prepared = true;
    d.resetState();
}

void SynthEngine::reset() { impl->resetState(); }

bool SynthEngine::setPatch (const PatchData& data, bool forceNewGeneration, std::string* error, float levelTrimDb)
{
    auto& d = *impl;
    std::lock_guard<std::mutex> lock (d.writerMutex);
    if (! compilePatch (data, d.writerTmp, error)) return false;
    d.writerTmp.levelTrimDb = std::isfinite (levelTrimDb) ? clampf (levelTrimDb, -36.0f, 36.0f) : 0.0f;

    const uint32_t consumed = consumedGen.load (std::memory_order_acquire);
    const bool force = forceNewGeneration || d.lastForcedGen > consumed;
    d.writerTmp.forceNewGeneration = force;

    const int latestSlot = (int) (d.latest.load (std::memory_order_acquire) & 0xffu);
    int slot = -1;
    for (int pass = 0; pass < 3 && slot < 0; ++pass)
        for (int i = 0; i < kMailSlots && slot < 0; ++i)
        {
            if (pass == 1 && i == latestSlot) continue;
            int expected = pass == 0 ? 0 : 2;
            if (d.mailState[i].compare_exchange_strong (expected, 1, std::memory_order_acq_rel)) slot = i;
        }
    if (slot < 0) return false; // cannot happen: the reader holds at most one slot
    d.mail[(size_t) slot] = d.writerTmp;
    const uint32_t gen = ++d.writerGen;
    if (force) d.lastForcedGen = gen;
    d.mailState[slot].store (2, std::memory_order_release);
    d.latest.store (((uint64_t) gen << 8) | (uint64_t) slot, std::memory_order_release);
    return true;
}

void SynthEngine::process (float* left, float* right, int n, const MidiEvent* events, int numEvents,
                           const HostParams& host, const TransportInfo& transport)
{
    auto& d = *impl;
    if (n <= 0)
    {
        int i = 0;
        for (; i < numEvents && d.numCarry < 64; ++i) { d.carry[d.numCarry] = events[i]; d.carry[d.numCarry++].offset = 0; }
        if (i < numEvents)
        {
            // More events came with empty blocks than can be kept for the next block. The rest is
            // dropped; it may contain note-offs, so the last place tells the next block to release
            // everything (the events of that block itself follow it and are played normally).
            d.carry[63] = MidiEvent {};
            d.carry[63].type = MidiEvent::AllNotesOff;
        }
        return;
    }

    d.pollMailbox();
    d.applyIncoming();
    d.hostNow = host;

    // The whole sound was replaced (soundReplaced). Only if the voice path is idle: no voice, and the
    // tail after the last one has run out, so the filter is not being processed any more.
    if (restartIfIdle.exchange (false, std::memory_order_acq_rel) && d.silentSamples >= (int) (Impl::kTailSeconds * d.sr))
    {
        bool anyVoice = false;
        for (int i = 0; i < kMaxPolyphony; ++i) anyVoice = anyVoice || d.voices[(size_t) i].active;
        if (! anyVoice) d.filter.snapNextTarget();
    }

    // Quality switch: fade everything, then rebuild at the next silent block boundary.
    const int wantQ = std::min (std::max (host.quality, 0), 2);
    if (wantQ != activeQuality.load (std::memory_order_relaxed))
    {
        bool any = false;
        for (int i = 0; i < kMaxPolyphony; ++i)
            if (d.voices[(size_t) i].active) { any = true; d.voices[(size_t) i].hasPending = false; d.fadeVoice (d.voices[(size_t) i], 0.005); }
        if (! any) d.setOversampling (wantQ);
    }

    // Musical clock: host position while playing, otherwise a free-running internal clock.
    // A host position that is not a usable number (NaN, infinite, absurdly large) is treated as "no host position":
    // the arpeggiator walks the step grid from it, and would never reach the end of the block.
    const bool hostPositionUsable = std::isfinite (transport.ppq) && std::fabs (transport.ppq) < 1.0e9;
    const bool hostPlaying = transport.valid && transport.playing && hostPositionUsable;
    d.bpmNow = transport.valid && transport.bpm > 1.0 ? std::min (transport.bpm, 999.0) : 120.0;
    const double bps = d.bpmNow / 60.0 / d.sr;
    double ppq = hostPlaying ? transport.ppq : d.freePpq;
    const bool jumped = hostPlaying && d.wasPlaying && std::fabs (ppq - d.expectedPpq) > 1.0e-3;
    const bool started = hostPlaying && ! d.wasPlaying;
    const bool stopped = ! hostPlaying && d.wasPlaying;

    Performer::Clock clock { ppq, bps, hostPlaying, jumped || started, stopped };
    const MidiEvent* in = events;
    int numIn = numEvents;
    if (d.numCarry > 0)
    {
        int k = 0;
        for (; k < d.numCarry; ++k) d.inBuf[k] = d.carry[k];
        int i = 0;
        for (; i < numEvents && k < kMaxSeqEvents; ++i) d.inBuf[k++] = events[i];
        if (i < numEvents)
        {
            // Carried events plus this block's do not fit: the end of the block is dropped (also an
            // All Notes Off the processor may have put there), so everything is released instead.
            d.inBuf[k - 1] = MidiEvent {};
            d.inBuf[k - 1].type = MidiEvent::AllNotesOff;
            d.inBuf[k - 1].offset = n - 1;
        }
        d.numCarry = 0;
        in = d.inBuf;
        numIn = k;
    }
    const int total = d.performer.process (in, numIn, n, d.perf(), host.arpEnabled, clock, d.seqEvents, kMaxSeqEvents);

    int pos = 0, ev = 0;
    float peakL = 0.0f, peakR = 0.0f;
    while (pos < n)
    {
        // Control tick first, so events at this position (e.g. a note-on in the very first block)
        // already see the current patch's effective parameters.
        const int phase = (int) (d.sampleCounter % (uint64_t) kControlInterval);
        d.ppqNow = ppq + pos * bps;
        d.hostPlayingNow = hostPlaying;
        if (phase == 0 || d.snapNext) d.controlTick();
        while (ev < total && d.seqEvents[ev].offset <= pos) d.handleEvent (d.seqEvents[ev++]);
        int end = n;
        if (ev < total) end = std::min (end, std::max (d.seqEvents[ev].offset, pos + 1));
        end = std::min (end, pos + kControlInterval - phase);
        const int len = end - pos;
        d.renderChunk (left + pos, right + pos, len, ppq + pos * bps, bps);
        for (int i = pos; i < end; ++i) { peakL = std::max (peakL, std::fabs (left[i])); peakR = std::max (peakR, std::fabs (right[i])); }
        pos = end;
        d.sampleCounter += (uint64_t) len;
    }
    while (ev < total) d.handleEvent (d.seqEvents[ev++]);

    d.expectedPpq = ppq + n * bps;
    d.freePpq = d.expectedPpq;
    d.wasPlaying = hostPlaying;

    int notes = 0, subs = 0;
    for (int i = 0; i < kMaxPolyphony; ++i)
        if (d.voices[(size_t) i].active) { ++notes; subs += d.voices[(size_t) i].unison; }
    meterNotes.store (notes, std::memory_order_relaxed);
    meterSubs.store (subs, std::memory_order_relaxed);
    meterPeak[0].store (peakL, std::memory_order_relaxed);
    meterPeak[1].store (peakR, std::memory_order_relaxed);
    for (int c = 0; c < pc::total; ++c) liveDelta[c].store (d.lastDelta[c], std::memory_order_relaxed);
    // Per-voice destinations show the newest sounding voice (the one the global side reads, R6) (D-082).
    {
        const auto& vi = d.slots[(size_t) d.cur].vi;
        const int rv = d.repVoice;
        if (vi.any && rv >= 0 && d.voices[(size_t) rv].vmod && d.voices[(size_t) rv].slot == d.cur)
            for (int i = 0; i < vi.numCodes; ++i)
                liveDelta[vi.code[i]].store (d.lastDelta[vi.code[i]] + d.voices[(size_t) rv].vDelta[i], std::memory_order_relaxed);
        liveVoiceNote.store (rv >= 0 ? d.voices[(size_t) rv].note : -1, std::memory_order_relaxed);
    }
    for (int i = 0; i < kNumMacros; ++i) liveMacro[i].store (d.macroEff[i], std::memory_order_relaxed);
    for (int s = 1; s < (int) ModSource::Count; ++s) liveSource[s].store (d.sourceValue ((ModSource) s), std::memory_order_relaxed);
    liveBlocks.fetch_add (1, std::memory_order_relaxed);
}
} // namespace fmlume
