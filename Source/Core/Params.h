// Parameter code table: one integer code per continuous patch parameter.
// Used by macros, mod matrix, Explorer, JSON target ids and the UI.
#pragma once
#include "Core/Model.h"
#include <cmath>
#include <string>

namespace fmlume
{
enum class Scale : uint8_t { Linear, Log };

enum ParamFlags : uint32_t
{
    kFlagNone = 0,
    kFlagDiscrete = 1u << 0,   // stepped value: never a macro / mod target
    kFlagModTarget = 1u << 1,  // allowed as Mod Matrix target (SPEC §7)
    kFlagVirtual = 1u << 2,    // no stored base value (pitch / level / pan offsets)
    kFlagWet = 1u << 3,
    // Explorer groups
    kGroupIndex = 1u << 8, kGroupLevel = 1u << 9, kGroupEnv = 1u << 10, kGroupFilter = 1u << 11,
    kGroupMod = 1u << 12, kGroupFx = 1u << 13, kGroupRatio = 1u << 14, kGroupMisc = 1u << 15
};

struct ParamDesc
{
    const char* name;
    float min, max, def;
    Scale scale;
    uint32_t flags;
    const char* unit;
};

enum OpField
{
    kOpRatio, kOpFixedHz, kOpDetune, kOpLevel, kOpVelToLevel, kOpVelToIndex, kOpKeyTracking,
    kOpEnvA, kOpEnvD, kOpEnvS, kOpEnvR, kOpPhaseOffset, kOpFeedback, kOpCarrierGain, kOpFieldCount
};

namespace pc
{
constexpr int opBase = 0;
constexpr int edgeBase = kNumOps * kOpFieldCount;          // 84
constexpr int filterCutoff = edgeBase + kNumOps * kNumOps; // 120
constexpr int filterRes = filterCutoff + 1;
constexpr int filterDrive = filterCutoff + 2;
constexpr int lfo1Rate = filterCutoff + 3;
constexpr int lfo2Rate = filterCutoff + 4;
constexpr int modEnvA = filterCutoff + 5;
constexpr int modEnvD = modEnvA + 1;
constexpr int modEnvS = modEnvA + 2;
constexpr int modEnvR = modEnvA + 3;
constexpr int pitch = modEnvA + 4;  // 129
constexpr int level = pitch + 1;
constexpr int pan = pitch + 2;
constexpr int matrixDepthBase = pitch + 3; // 132
constexpr int engineCount = matrixDepthBase + kNumModSlots; // 140
constexpr int fxBase = engineCount;
constexpr int fxEnd = fxBase + kNumFx * kFxParams; // 212
constexpr int portamento = fxEnd;                  // performance parameter (not part of the engine block)
constexpr int total = portamento + 1;

constexpr int op (int opIndex, int field) { return opBase + opIndex * kOpFieldCount + field; }
constexpr int edge (int from, int to) { return edgeBase + from * kNumOps + to; }
constexpr int fx (int type, int p) { return fxBase + type * kFxParams + p; }
constexpr int fx (FxType type, int p) { return fx ((int) type, p); }
constexpr bool isEngine (int code) { return code >= 0 && code < engineCount; }
constexpr bool isFx (int code) { return code >= fxBase && code < fxEnd; }
constexpr bool isEdge (int code) { return code >= edgeBase && code < filterCutoff; }
constexpr bool isOp (int code) { return code >= 0 && code < edgeBase; }

// Mod Matrix destinations that are not parameters: the eight macros (0.2.0, D-081). These codes are
// never stored in a parameter array; files store them as "macro.1" .. "macro.8".
constexpr int macroDestBase = 1000;
constexpr int macroDest (int macroIndex) { return macroDestBase + macroIndex; }
constexpr bool isMacroDest (int code) { return code >= macroDestBase && code < macroDestBase + kNumMacros; }
} // namespace pc

const ParamDesc& paramDesc (int code);
const ParamDesc& fxParamDesc (int type, int p);
int fxNumParams (int type);

inline float clampf (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline float toNorm (const ParamDesc& d, float v)
{
    v = clampf (v, d.min, d.max);
    if (d.scale == Scale::Log) return std::log (v / d.min) / std::log (d.max / d.min);
    return (v - d.min) / (d.max - d.min);
}
inline float fromNorm (const ParamDesc& d, float n)
{
    n = clampf (n, 0.0f, 1.0f);
    if (d.scale == Scale::Log) return d.min * std::pow (d.max / d.min, n);
    return d.min + (d.max - d.min) * n;
}

int findEdge (const EnginePatch& e, int from, int to); // -1 if absent

// Base (stored) value access. Edge codes exist only when the edge is present.
bool paramExists (const PatchData& d, int code);
float getParam (const PatchData& d, int code); // physical units; virtual -> neutral
bool setParam (PatchData& d, int code, float value); // clamps; false if absent

bool isMacroTarget (int code);
bool isModTarget (int code);
// A Mod Matrix route may go to a modulation-target parameter or to a macro (D-081).
inline bool isRouteTarget (int code) { return isModTarget (code) || pc::isMacroDest (code); }
std::string routeTargetToId (int code);        // parameter id, or "macro.N"
int routeTargetFromId (const std::string& id); // -1 if unknown
std::string routeTargetName (int code);        // "Op 1 Level", "Macro 3"
// Is source -> target a loop the matrix refuses (D-081)? A macro modulating a macro, an LFO its own rate.
bool isRouteLoop (ModSource source, int target);
// Indirect loops too (D-082, PS-002 R15): a route whose destination feeds, through other routes or macro
// assignments, back into its own source (LFO 1 -> LFO 2 Rate with LFO 2 -> LFO 1 Rate; LFO 1 -> Macro 1 with
// Macro 1 assigned to LFO 1 Rate). The working routes are taken in order, so the route that closes a loop is
// the one refused. loops[j] is also set for a switched-off route that would close a loop if it were on.
void findRouteLoops (const SoundPatch& s, bool loops[kNumModRoutes]);
// Would a new working route source -> target close a loop with the routes and assignments there are now?
bool routeWouldLoop (const SoundPatch& s, ModSource source, int target);
// Reads a source value the way a route asks for (RoutePolarity). Auto passes it through unchanged.
bool modSourceIsBipolar (ModSource s); // LFO 1 / 2 and Key Track: -1..1; the others 0..1
float applyRoutePolarity (ModSource s, RoutePolarity p, float x);

std::string paramCodeToId (int code);        // "op1.level", "edge.1.2.index", "fx.reverb.wet"
int paramIdToCode (const std::string& id);   // -1 if unknown
std::string paramDisplayName (int code);     // "Op 1 Level"
std::string formatParamValue (int code, float value);

float applyCurve (Curve c, float x); // odd-symmetric shaping of x in [-1, 1]
// Normalised-domain delta contributed by one macro mapping at macro value v (0..1).
// Always 0 at v == 0.5 (neutral, SPEC §6.1).
float macroDelta (const MacroMapping& m, float v);

const char* modSourceName (ModSource s); // "lfo1", "macro3", ...
int modSourceFromName (const std::string& s);
inline bool modSourceIsMacro (ModSource s) { return s >= ModSource::Macro1 && s <= ModSource::Macro8; }
// Voice sources (D-082): computed for each note.
inline bool modSourceIsVoice (ModSource s) { return s >= ModSource::VoiceVelocity && s <= ModSource::VoiceModEnv; }
// Destinations a voice source moves for each voice (D-082): an operator's Ratio, Fixed Hz, Detune, Level, Feedback
// and Output, an FM amount, Pitch. Every other destination of a voice source reads the newest sounding note.
bool isVoiceTarget (int code);
// Does route source -> target run for each voice?
inline bool routeIsPerVoice (ModSource s, int target) { return modSourceIsVoice (s) && isVoiceTarget (target); }
} // namespace fmlume
