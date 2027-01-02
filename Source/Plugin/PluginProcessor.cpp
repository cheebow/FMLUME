#include "Plugin/PluginProcessor.h"
#include <limits>
#include "Plugin/PluginEditor.h"
#include "Core/NumberText.h"
#include <cheebow/audio/plugin/CheckedParameter.h>
#include "Core/Templates.h"
#include "Presets/PresetSerializer.h"
#if FMLUME_HAS_FACTORY_DATA
 #include "FactoryData.h"
#endif

using namespace fmlume;

namespace
{
using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

// Text typed for a parameter (a host's value field, the editor's value boxes). The whole text must
// be one number, optionally followed by the parameter's unit ("-6", "-6 dB", "50 %"): otherwise the
// parameter keeps exactly the value it has. JUCE's default (String::getFloatValue) reads "abc" as 0
// and "12abc" as 12, and "nan" as a value that then spreads into the engine (LEGACY-004).
// Valid numbers give the same result as before: out-of-range values go to the end of the range.
// The parameter types are the Kit's (cheebow/audio/plugin/CheckedParameter.h, SDK 0.9.0): text that the rules below do not
// take gives exactly the current normalised value. The rules (number and unit, scale, limits, truncation) are FMLUME's.
using StrictFloatParameter = cheebow::audio::plugin::CheckedFloatParameter;
using StrictIntParameter = cheebow::audio::plugin::CheckedIntParameter;

// scale: typed number -> plain value (0.01 for the parameters shown in percent)
cheebow::audio::plugin::ValueFromText floatFromText (float scale)
{
    return [scale] (const juce::RangedAudioParameter& p, const juce::String& text) -> std::optional<float>
    {
        const auto typed = fmlume::text::parseValueText (text.toStdString(), p.getLabel().toStdString());
        if (! typed.has_value()) return std::nullopt;
        const auto& r = p.getNormalisableRange();
        // limited as a double first: a typed 1e300 is a valid double but not a float
        return (float) juce::jlimit ((double) r.start, (double) r.end, *typed * (double) scale);
    };
}

std::optional<float> intFromText (const juce::RangedAudioParameter& p, const juce::String& text)
{
    const auto typed = fmlume::text::parseValueText (text.toStdString(), p.getLabel().toStdString());
    if (! typed.has_value()) return std::nullopt;
    const auto& r = p.getNormalisableRange();
    // decimals are cut off, as String::getIntValue did
    return (float) juce::jlimit ((double) r.start, (double) r.end, std::trunc (*typed));
}

// centre: when inside (lo, hi), the value that sits in the middle of the control's travel.
std::unique_ptr<juce::AudioParameterFloat> floatParam (const char* id, const char* name, float lo, float hi, float def, const char* unit, int decimals = 2,
                                                       float centre = std::numeric_limits<float>::quiet_NaN())
{
    auto attr = juce::AudioParameterFloatAttributes()
                    .withLabel (unit)
                    .withStringFromValueFunction ([decimals] (float v, int) { return juce::String (v, decimals); });
    juce::NormalisableRange<float> range (lo, hi);
    if (centre > lo && centre < hi) range.setSkewForCentre (centre);
    return std::make_unique<StrictFloatParameter> (floatFromText (1.0f), juce::ParameterID { id, 1 }, name, range, def, attr);
}
std::unique_ptr<juce::AudioParameterFloat> percentParam (const char* id, const juce::String& name, float def)
{
    auto attr = juce::AudioParameterFloatAttributes()
                    .withLabel ("%")
                    .withStringFromValueFunction ([] (float v, int) { return juce::String (v * 100.0f, 1); });
    return std::make_unique<StrictFloatParameter> (floatFromText (0.01f), juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (0.0f, 1.0f), def, attr);
}

// A host value that is not finite (a host may set one directly) would stay in the engine's
// smoothers for good and makes the state unsaveable: the default is used in its place.
float finiteOr (float v, float fallback) noexcept { return std::isfinite (v) ? v : fallback; }
} // namespace

Layout FmlumeAudioProcessor::createLayout()
{
    Layout l;
    // SPEC §13: these ids are permanent. Never remove or reuse one after a release.
    l.add (floatParam ("master.gainDb", "Master Gain", -60.0f, 12.0f, 0.0f, "dB", 1, 0.0f) /* 0 dB in the middle, as in POLYBRISK */);
    l.add (floatParam ("master.pan", "Master Pan", -1.0f, 1.0f, 0.0f, "", 2));
    l.add (std::make_unique<StrictIntParameter> (intFromText, juce::ParameterID { "master.polyphony", 1 }, "Polyphony", 1, 32, 16));
    l.add (std::make_unique<StrictIntParameter> (intFromText, juce::ParameterID { "master.unison", 1 }, "Unison Voices", 1, 8, 1));
    l.add (floatParam ("master.detune", "Unison Detune", 0.0f, 50.0f, 10.0f, "ct", 1));
    l.add (floatParam ("master.spread", "Stereo Spread", 0.0f, 100.0f, 50.0f, "%", 0));
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "master.quality", 1 }, "Quality",
                                                         juce::StringArray { "Eco", "Standard", "High" }, 1));
    for (int i = 0; i < 8; ++i)
        l.add (percentParam (kMacroIds[i], "Macro " + juce::String (i + 1), 0.5f)); // host names are fixed (SPEC §6.1)
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "fx.bypassAll", 1 }, "FX Bypass All", false));
    static const char* const quickNames[4] = { "FX Warmth", "FX Width", "FX Space", "FX Echo" };
    for (int i = 0; i < 4; ++i) l.add (percentParam (kQuickIds[i], quickNames[i], 0.5f));
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "arp.enabled", 1 }, "Arp Enabled", false));
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "tranceGate.enabled", 1 }, "Trance Gate Enabled", false));
    // 0.2 (D-083): added at the end, versionHint 2. The preset's own level (output.levelDb), saved with the sound;
    // independent of Master Gain (the project's OUT), which a preset never changes.
    {
        auto attr = juce::AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); });
        l.add (std::make_unique<StrictFloatParameter> (floatFromText (1.0f), juce::ParameterID { "preset.level", 2 }, "Preset Level",
                                                       juce::NormalisableRange<float> (-24.0f, 12.0f), 0.0f, attr));
    }
    return l;
}

FmlumeAudioProcessor::FmlumeAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FMLUME_PARAMS", createLayout())
{
    juce::AudioProcessor::addListener (&hostNotifier); // the only listener JUCE itself knows
    pGain = apvts.getRawParameterValue ("master.gainDb");
    pPan = apvts.getRawParameterValue ("master.pan");
    pPoly = apvts.getRawParameterValue ("master.polyphony");
    pUnison = apvts.getRawParameterValue ("master.unison");
    pDetune = apvts.getRawParameterValue ("master.detune");
    pSpread = apvts.getRawParameterValue ("master.spread");
    pQuality = apvts.getRawParameterValue ("master.quality");
    for (int i = 0; i < 8; ++i) pMacro[i] = apvts.getRawParameterValue (kMacroIds[i]);
    pFxBypass = apvts.getRawParameterValue ("fx.bypassAll");
    for (int i = 0; i < 4; ++i) pQuick[i] = apvts.getRawParameterValue (kQuickIds[i]);
    pArp = apvts.getRawParameterValue ("arp.enabled");
    pGate = apvts.getRawParameterValue ("tranceGate.enabled");
    pPresetLevel = apvts.getRawParameterValue ("preset.level");
    eventBuffer.resize (2048);
    scratchR.assign (8192, 0.0f);

    // Preset Level (D-083): the current sound's output.levelDb goes onto the host parameter when it changes in the
    // model by an edit (a candidate adopted from the Explorer). A replacement of the whole sound (load, restored
    // state: a new sound generation) sets it in applyHostValues, with the other host values and inside the host
    // notification's order. A preview is heard at its level relative to the current sound's.
    controller.sendPatch = [this] (const PatchData& d, bool forceNew) {
        float trim = 0.0f;
        if (&d == &controller.data())
        {
            if (controller.soundGeneration() == levelGeneration && d.out.levelDb != lastModelLevel)
            {
                lastModelLevel = d.out.levelDb;
                setParam ("preset.level", d.out.levelDb);
            }
        }
        else trim = d.out.levelDb - controller.data().out.levelDb;
        return engine.setPatch (d, forceNew, nullptr, trim);
    };
    controller.applyHostValues = [this] (const HostParams& h) { applyHostValues (h); };
    controller.changed = [this] { modelVersion.fetch_add (1); };
    controller.asyncExplore = true; // Variations are made on a worker thread; the editor collects them (pollExplore)

    loadFactoryPresets();
    // Release and Dev plug-in share the user presets (as in POLYBRISK): they are the same instrument.
    presets.setUserDirectory (PresetManager::defaultUserDirectory());

    // Start on the first factory preset when available, otherwise on the E.Piano template.
    Preset first;
    if (! presets.entries().empty() && presets.load (0, first)) controller.loadPreset (first);
    else controller.loadPreset (makeCategoryPreset (Category::EPiano));
    startTimerHz (15);
}

FmlumeAudioProcessor::~FmlumeAudioProcessor()
{
    stopTimer();
    juce::AudioProcessor::removeListener (&hostNotifier);
}

void FmlumeAudioProcessor::loadFactoryPresets()
{
   #if FMLUME_HAS_FACTORY_DATA
    for (int i = 0; i < FactoryData::namedResourceListSize; ++i)
    {
        int size = 0;
        if (const char* data = FactoryData::getNamedResource (FactoryData::namedResourceList[i], size))
            presets.addFactoryPreset (std::string (data, (size_t) size));
    }
   #endif
}

HostParams FmlumeAudioProcessor::currentHostParams() const
{
    HostParams h;
    h.gainDb = finiteOr (pGain->load(), 0.0f);
    h.pan = finiteOr (pPan->load(), 0.0f);
    h.polyphony = juce::roundToInt (pPoly->load());
    h.unison = juce::roundToInt (pUnison->load());
    h.detune = finiteOr (pDetune->load(), 10.0f);
    h.spread = finiteOr (pSpread->load(), 50.0f);
    h.quality = juce::roundToInt (pQuality->load());
    for (int i = 0; i < 8; ++i) h.macro[(size_t) i] = finiteOr (pMacro[i]->load(), 0.5f);
    h.fxBypassAll = pFxBypass->load() > 0.5f;
    for (int i = 0; i < 4; ++i) h.quick[(size_t) i] = finiteOr (pQuick[i]->load(), 0.5f);
    h.arpEnabled = pArp->load() > 0.5f;
    h.gateEnabled = pGate->load() > 0.5f;
    h.presetLevelDb = juce::jlimit (-24.0f, 12.0f, finiteOr (pPresetLevel->load(), 0.0f));
    h.hasPresetLevel = true;
    return h;
}

void FmlumeAudioProcessor::setParam (const char* id, float plainValue)
{
    if (auto* p = apvts.getParameter (id))
    {
        const float norm = p->convertTo0to1 (plainValue);
        if (std::abs (p->getValue() - norm) < 1.0e-7f) return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (norm);
        p->endChangeGesture();
    }
}

// Preset-stored host values. Master gain / pan / quality / FX bypass are session settings and
// deliberately not touched by a preset change (docs/DECISIONS.md D-010).
void FmlumeAudioProcessor::applyHostValues (const HostParams& h)
{
    for (int i = 0; i < 8; ++i) setParam (kMacroIds[i], h.macro[(size_t) i]);
    for (int i = 0; i < 4; ++i) setParam (kQuickIds[i], h.quick[(size_t) i]);
    setParam ("master.polyphony", (float) h.polyphony);
    setParam ("master.unison", (float) h.unison);
    setParam ("master.detune", h.detune);
    setParam ("master.spread", h.spread);
    setParam ("arp.enabled", h.arpEnabled ? 1.0f : 0.0f);
    setParam ("tranceGate.enabled", h.gateEnabled ? 1.0f : 0.0f);
    // Preset Level (D-083): from the sound's own output.levelDb (also for states saved before 0.2, which have no
    // host value for it). Master Gain is not touched.
    lastModelLevel = controller.data().out.levelDb;
    levelGeneration = controller.soundGeneration();
    setParam ("preset.level", lastModelLevel);
    // The host parameters now hold the preset's values (as the parameters quantise them).
    controller.setHostBaseline (currentHostParams());
    // Called inside modelMutex, at the end of every replacement of the whole sound (preset load,
    // new sound, restored state): notifications still waiting from an older replacement are void.
    hostNotifier.soundReplaced();
    // (after the patch was handed to the engine: controller.loadPreset / setState send it first)
    engine.soundReplaced();
}

bool FmlumeAudioProcessor::isPresetDirty()
{
    std::lock_guard<std::recursive_mutex> lock (modelMutex);
    return controller.isDirty (currentHostParams());
}

void FmlumeAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    engine.prepare (sampleRate, samplesPerBlock);
    // prepare() silences every voice: nothing from the on-screen keyboard is sounding any more.
    std::fill (std::begin (uiDown), std::end (uiDown), false);
    auditionOffCountdown = -1;
    {
        // prepare() resets the engine state; hand it the current patch again.
        std::lock_guard<std::recursive_mutex> lock (modelMutex);
        engine.setPatch (controller.data(), true);
    }
    scratchR.assign ((size_t) juce::jmax (samplesPerBlock, 8192), 0.0f);
    reportedLatency = SynthEngine::latencyForQuality (juce::roundToInt (pQuality->load()));
    setLatencySamples (reportedLatency);
}

bool FmlumeAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void FmlumeAudioProcessor::timerCallback()
{
    // The engine switches oversampling at a silent block boundary; follow it with the latency report.
    const int latency = engine.getLatencySamples();
    if (latency != reportedLatency)
    {
        reportedLatency = latency;
        setLatencySamples (latency);
    }
    // Preset Level moved by the host (automation, its own controls) or the editor: the model follows (D-083),
    // so that what is saved, explored and shown is the level that is heard. Not an edit.
    std::unique_lock<std::recursive_mutex> lock (modelMutex, std::try_to_lock);
    if (lock.owns_lock()) followPresetLevel();
}

void FmlumeAudioProcessor::followPresetLevel()
{
    const float live = currentHostParams().presetLevelDb;
    if (std::fabs (live - controller.data().out.levelDb) <= 1.0e-4f) return; // the same, up to the parameter's rounding
    controller.followPresetLevel (live);
    lastModelLevel = controller.data().out.levelDb;
}

bool FmlumeAudioProcessor::pushUiNote (const UiNote& n)
{
    const auto scope = uiFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 < 1)
    {
        // The queue is full (the audio is not running). The event is lost; if it was a key release
        // its note would sound for ever, so the audio thread releases every on-screen note.
        uiOverflow.store (true, std::memory_order_release);
        return false;
    }
    uiNotes[scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2] = n;
    return true;
}

void FmlumeAudioProcessor::uiNote (int note, float velocity, bool on)
{
    pushUiNote ({ (uint8_t) juce::jlimit (0, 127, note), (uint8_t) juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f)), on,
                  juce::Time::getMillisecondCounter() });
}

void FmlumeAudioProcessor::auditionChord()
{
    // Two notes at a moderate velocity: about as loud as one firmly played key. (The earlier
    // three-note chord at velocity 0.8 was ~6 dB louder than that and startled.)
    for (int note : kAuditionNotes) uiNote (note, 0.5f, true);
    pushUiNote ({ 254, 0, false, juce::Time::getMillisecondCounter() }); // sentinel: schedule the automatic release
}

void FmlumeAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // The engine is not run while bypassed; when processing resumes it first silences any voice
    // that was sounding (their note-offs may have been missed), so nothing hangs.
    wasBypassed.store (true, std::memory_order_relaxed);
    for (const auto meta : midi) keyboardDisplay.push (meta.data, meta.numBytes); // keys still follow the MIDI
    midi.clear();
    buffer.clear();
}

void FmlumeAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    const int maxEvents = (int) eventBuffer.size();
    int numEvents = 0;

    // The on-screen keyboard shows the notes received as MIDI (not the arpeggiator's). Display only: a lock-free
    // queue to the editor, not an input of the engine.
    for (const auto meta : midi) keyboardDisplay.push (meta.data, meta.numBytes);

    if (wasBypassed.exchange (false, std::memory_order_relaxed))
    {
        MidiEvent e;
        e.type = MidiEvent::AllSoundOff;
        eventBuffer[(size_t) numEvents++] = e;
        std::fill (std::begin (uiDown), std::end (uiDown), false);
    }
    // On-screen wheels (offset 0).
    if (uiBendDirty.exchange (false, std::memory_order_relaxed) && numEvents < maxEvents)
    {
        MidiEvent e;
        e.type = MidiEvent::PitchBend;
        e.bend = uiBend.load (std::memory_order_relaxed);
        eventBuffer[(size_t) numEvents++] = e;
    }
    if (uiModDirty.exchange (false, std::memory_order_relaxed) && numEvents < maxEvents)
    {
        MidiEvent e;
        e.type = MidiEvent::Controller;
        e.data1 = 1;
        e.data2 = (uint8_t) juce::jlimit (0, 127, juce::roundToInt (uiMod.load (std::memory_order_relaxed) * 127.0f));
        eventBuffer[(size_t) numEvents++] = e;
    }
    // Notes from the on-screen keyboard / audition button first (offset 0).
    //  - A note-on that waited longer than kStaleUiNoteMs was pressed while the audio was not
    //    running (device stopped, host not processing): it is not played late.
    //  - A note-off is never dropped for its age, but it is only handed on when its note-on was:
    //    the engine does not know who started a note, so a stray note-off would end a note of the
    //    same pitch held on an external keyboard.
    {
        const juce::uint32 nowMs = juce::Time::getMillisecondCounter();
        const auto scope = uiFifo.read (uiFifo.getNumReady());
        auto take = [&] (int start, int count) {
            for (int i = 0; i < count && numEvents < maxEvents; ++i)
            {
                const UiNote u = uiNotes[start + i];
                if (u.note == 254) { auditionOffCountdown = (int) (currentSampleRate * 0.9); continue; }
                if (u.note > 127) continue;
                if (u.on)
                {
                    if (nowMs - u.ms > kStaleUiNoteMs) continue;
                    uiDown[u.note] = true;
                }
                else
                {
                    if (! uiDown[u.note]) continue;
                    uiDown[u.note] = false;
                }
                MidiEvent e;
                e.type = u.on ? MidiEvent::NoteOn : MidiEvent::NoteOff;
                e.data1 = u.note;
                e.data2 = u.velocity;
                eventBuffer[(size_t) numEvents++] = e;
            }
        };
        take (scope.startIndex1, scope.blockSize1);
        take (scope.startIndex2, scope.blockSize2);
    }
    const auto releaseUiNote = [&] (int note) {
        if (! uiDown[note] || numEvents >= maxEvents) return;
        uiDown[note] = false;
        MidiEvent e;
        e.type = MidiEvent::NoteOff;
        e.data1 = (uint8_t) note;
        eventBuffer[(size_t) numEvents++] = e;
    };
    // An event was lost because the queue was full (after everything that was queued before it):
    // release every on-screen note, whichever key the lost event belonged to.
    if (uiOverflow.exchange (false, std::memory_order_acq_rel))
    {
        for (int note = 0; note < 128; ++note) releaseUiNote (note);
        auditionOffCountdown = -1;
    }
    if (auditionOffCountdown >= 0)
    {
        auditionOffCountdown -= n;
        if (auditionOffCountdown < 0)
            for (int note : kAuditionNotes) releaseUiNote (note);
    }

    for (const auto meta : midi)
    {
        if (numEvents >= maxEvents - 1)
        {
            // More events than fit in one block (thousands): the rest is dropped, and so that no
            // dropped note-off leaves a note sounding, everything is released at the end of the block.
            MidiEvent e;
            e.type = MidiEvent::AllNotesOff;
            e.offset = juce::jmax (0, n - 1);
            eventBuffer[(size_t) numEvents++] = e;
            std::fill (std::begin (uiDown), std::end (uiDown), false);
            break;
        }
        if (meta.numBytes > 3) continue; // SysEx etc.: unused, and building the message would allocate
        const auto m = meta.getMessage();
        MidiEvent e;
        e.offset = juce::jlimit (0, juce::jmax (0, n - 1), meta.samplePosition);
        if (m.isNoteOn()) { e.type = MidiEvent::NoteOn; e.data1 = (uint8_t) m.getNoteNumber(); e.data2 = (uint8_t) m.getVelocity(); }
        else if (m.isNoteOff()) { e.type = MidiEvent::NoteOff; e.data1 = (uint8_t) m.getNoteNumber(); }
        else if (m.isPitchWheel())
        {
            e.type = MidiEvent::PitchBend;
            e.bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
            midiBend.store (e.bend, std::memory_order_relaxed);
            midiBendDirty.store (true, std::memory_order_relaxed);
        }
        else if (m.isAllNotesOff()) { e.type = MidiEvent::AllNotesOff; std::fill (std::begin (uiDown), std::end (uiDown), false); }
        else if (m.isAllSoundOff()) { e.type = MidiEvent::AllSoundOff; std::fill (std::begin (uiDown), std::end (uiDown), false); }
        else if (m.isController())
        {
            e.type = MidiEvent::Controller;
            e.data1 = (uint8_t) m.getControllerNumber();
            e.data2 = (uint8_t) m.getControllerValue();
            if (e.data1 == 1)
            {
                midiMod.store ((float) e.data2 / 127.0f, std::memory_order_relaxed);
                midiModDirty.store (true, std::memory_order_relaxed);
            }
        }
        else if (m.isChannelPressure()) { e.type = MidiEvent::ChannelPressure; e.data1 = e.data2 = (uint8_t) m.getChannelPressureValue(); }
        else continue;
        eventBuffer[(size_t) numEvents++] = e;
    }
    midi.clear();
    if (numCh == 0) return;

    if (restoringState.load (std::memory_order_acquire) != 0)
    {
        // A project state is being restored (setStateInformation): this block is silent, and the engine is not run.
        // Its events are kept for the next block (the engine's own queue for blocks without samples; if they do not
        // fit, it releases everything): a Note Off that arrives just now is not lost, so its note does not hang.
        engine.process (nullptr, nullptr, 0, eventBuffer.data(), numEvents, HostParams {}, TransportInfo {});
        buffer.clear();
        return;
    }

    const HostParams host = currentHostParams();
    TransportInfo transport;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            if (const auto bpm = pos->getBpm()) { transport.bpm = *bpm; transport.valid = true; }
            if (const auto ppq = pos->getPpqPosition()) transport.ppq = *ppq; else transport.valid = false;
            transport.playing = pos->getIsPlaying();
        }

    float* left = buffer.getWritePointer (0);
    float* right = numCh > 1 ? buffer.getWritePointer (1) : scratchR.data();
    const int maxChunk = numCh > 1 ? juce::jmax (1, n) : (int) scratchR.size();
    // Stereo is rendered in one call. Mono is rendered through a scratch buffer of fixed size, so a
    // block larger than that is split; each part gets the events that fall into it, at their own
    // positions (the events are in order: on-screen notes at 0, then the host's).
    int done = 0, firstEvent = 0;
    do
    {
        const int len = juce::jmin (n - done, maxChunk);
        int endEvent = numEvents;
        if (done + len < n)
            for (endEvent = firstEvent; endEvent < numEvents && eventBuffer[(size_t) endEvent].offset < done + len;) ++endEvent;
        for (int i = firstEvent; i < endEvent; ++i) eventBuffer[(size_t) i].offset = juce::jmax (0, eventBuffer[(size_t) i].offset - done);
        engine.process (left + done, right + (numCh > 1 ? done : 0), len, eventBuffer.data() + firstEvent, endEvent - firstEvent, host, transport);
        firstEvent = endEvent;
        if (numCh == 1)
            for (int i = 0; i < len; ++i) left[done + i] = 0.5f * (left[done + i] + right[i]);
        if (transport.playing) transport.ppq += (double) len / currentSampleRate * transport.bpm / 60.0;
        done += len;
    } while (done < n);
    for (int ch = 2; ch < numCh; ++ch) buffer.clear (ch, 0, n);
}

juce::AudioProcessorEditor* FmlumeAudioProcessor::createEditor() { return new FmlumeAudioProcessorEditor (*this); }

// ---------------------------------------------------------------------------------------- state
// Binary ValueTree holding the complete canonical model (same JSON as a .fmlume file) plus every
// host-owned value, so a project restores without any preset file on disk (SPEC §12.1).
void FmlumeAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    std::string json, error;
    {
        std::lock_guard<std::recursive_mutex> lock (modelMutex);
        const HostParams host = currentHostParams();
        if (! stateToJson (controller.presetForSave (host), host, json, &error, controller.isDirty (host))) return;
    }
    juce::ValueTree tree ("FMLUME_STATE");
    tree.setProperty ("version", 1, nullptr);
    tree.setProperty ("json", juce::String (juce::CharPointer_UTF8 (json.c_str())), nullptr);
    juce::MemoryOutputStream out (destData, false);
    tree.writeToStream (out);
}

void FmlumeAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0) return;
    // A refused blob leaves the plug-in exactly as it was, but the user is told (the editor
    // shows the reason in its status line) instead of silently getting another sound.
    const auto refuse = [this] (const juce::String& why) {
        std::lock_guard<std::recursive_mutex> lock (modelMutex);
        stateError = why;
        modelVersion.fetch_add (1);
    };
    const auto tree = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! tree.isValid() || ! tree.hasType ("FMLUME_STATE")) { refuse ("the saved data is not FMLUME state"); return; }
    const std::string json = tree.getProperty ("json").toString().toStdString();

    // Parse and validate completely before touching anything: a bad blob leaves the plug-in as it was.
    Preset preset;
    HostParams host;
    std::string error;
    std::vector<std::string> warnings;
    bool edited = false;
    if (! stateFromJson (json, preset, host, &error, &warnings, &edited)) { refuse (juce::String (juce::CharPointer_UTF8 (error.c_str()))); return; }

    // Apply as one transaction: the audio is silent while parameters and patch change together (processBlock
    // does not run the engine while `restoringState` is set). JUCE's suspendProcessing is not used for this:
    // the wrappers do not call processBlock at all then, and the MIDI of such a block, a Note Off included,
    // would be lost (D-100). The callback lock is taken as suspendProcessing takes it, and for as long: a
    // block that is being processed right now ends before anything changes.
    // The patch goes first: if it is refused, no host parameter has been touched either.
    // Everything happens on the calling thread and is complete on return (no message loop needed).
    // The host hears about the parameters after modelMutex is released (`notifications` is declared
    // before the lock), and still before this function returns.
    HostNotifier::Deferral notifications (hostNotifier);
    {
        const juce::ScopedLock sl (getCallbackLock());
        restoringState.fetch_add (1, std::memory_order_acq_rel);
    }
    bool applied = false;
    juce::String refusal;
    {
        std::lock_guard<std::recursive_mutex> lock (modelMutex);
        applied = controller.setState (preset, edited);
        if (applied)
        {
            setParam ("master.gainDb", host.gainDb);
            setParam ("master.pan", host.pan);
            setParam ("master.quality", (float) host.quality);
            setParam ("fx.bypassAll", host.fxBypassAll ? 1.0f : 0.0f);
            applyHostValues (host);
            if (! warnings.empty()) stateNotice = juce::String (juce::CharPointer_UTF8 (warnings.front().c_str()));
        }
        else
        {
            // copied while the lock is held: an edit on another thread may replace this text (LEGACY-016)
            refusal = juce::String (juce::CharPointer_UTF8 (controller.lastError().c_str()));
            if (refusal.isEmpty()) refusal = "the sound was refused";
        }
    }
    {
        const juce::ScopedLock sl (getCallbackLock());
        restoringState.fetch_sub (1, std::memory_order_acq_rel);
    }
    if (! applied) { refuse (refusal); return; }
    modelVersion.fetch_add (1);
}

// ---------------------------------------------------------------------------------------- presets
juce::String FmlumeAudioProcessor::loadPresetIndex (int listIndex)
{
    Preset p;
    std::string error;
    if (! presets.load (listIndex, p, &error)) return error;
    withModel ([&p] (PatchController& pc) { pc.loadPreset (p); return 0; });
    return {};
}

juce::String FmlumeAudioProcessor::takeStateError()
{
    std::lock_guard<std::recursive_mutex> lock (modelMutex);
    const juce::String e = stateError;
    stateError.clear();
    return e;
}

juce::String FmlumeAudioProcessor::takeStateNotice()
{
    std::lock_guard<std::recursive_mutex> lock (modelMutex);
    const juce::String n = stateNotice;
    stateNotice.clear();
    return n;
}

int FmlumeAudioProcessor::currentPresetIndex()
{
    std::lock_guard<std::recursive_mutex> lock (modelMutex);
    return presets.findById (controller.preset().meta.patchId);
}

void FmlumeAudioProcessor::stepPreset (int delta)
{
    const int count = (int) presets.entries().size();
    if (count == 0) return;
    int idx = currentPresetIndex();
    idx = idx < 0 ? 0 : ((idx + delta) % count + count) % count;
    loadPresetIndex (idx);
}

juce::String FmlumeAudioProcessor::savePreset (const juce::String& name, const files::FileStamp* replacing, PresetManager::SaveOutcome* outcomeOut)
{
    // 1. Take the sound as it is now.
    Preset p;
    HostParams host;
    uint64_t generation = 0;
    {
        std::lock_guard<std::recursive_mutex> lock (modelMutex);
        host = currentHostParams();
        p = controller.presetForSave (host);
        generation = controller.soundGeneration();
    }
    if (p.meta.author.empty() || p.meta.author == "FMLUME") p.meta.author = "User";

    // 2. Write it. Not inside modelMutex: this may wait for another instance's folder lock, and a
    //    host thread saving or restoring the project must not wait for a disk.
    std::string error;
    Preset saved;
    const auto outcome = presets.saveUser (p, name.toStdString(), replacing, &error, &saved);
    if (outcomeOut != nullptr) *outcomeOut = outcome;
    if (outcome != PresetManager::SaveOutcome::saved) return error.empty() ? juce::String ("the preset could not be saved") : juce::String (juce::CharPointer_UTF8 (error.c_str()));

    // 3. Adopt the saved identity (id / name) so the header shows the user preset and Dirty clears.
    //    Only if the current sound is still the one that was written: a project state restored on
    //    another thread meanwhile is not that preset, and must not be given its name or its "saved" mark.
    std::lock_guard<std::recursive_mutex> lock (modelMutex);
    if (controller.soundGeneration() == generation)
    {
        controller.markSaved (saved);
        controller.setHostBaseline (host); // the file holds the host values as they were at step 1
    }
    else modelVersion.fetch_add (1);
    return {};
}

juce::String FmlumeAudioProcessor::exportPreset (const juce::File& chosen, juce::File* written)
{
    Preset p;
    {
        std::lock_guard<std::recursive_mutex> lock (modelMutex);
        p = controller.presetForSave (currentHostParams());
    }
    if (p.meta.patchId.empty()) p.meta.patchId = makePatchId();

    // The file gets the extension ".fmlume", in exactly this spelling (the browser lists only that).
    const juce::File target = chosen.getFileExtension() == ".fmlume" ? chosen : chosen.withFileExtension ("fmlume");
    if (written != nullptr) *written = target;
    // The save dialog asked before replacing the file it returned. That covers the target when it
    // is that very name, or another spelling of the same file on a disk that ignores case
    // ("a.FMLUME" / "a.fmlume"). Any other file that happens to have the completed name was never
    // shown to the user and is not replaced.
    const std::string chosenPath = chosen.getFullPathName().toStdString(), targetPath = target.getFullPathName().toStdString();
    const bool confirmed = targetPath == chosenPath || files::sameExistingFile (chosenPath, targetPath);
    std::string error;
    if (confirmed) return PresetManager::exportTo (targetPath, p, &error) ? juce::String() : juce::String (juce::CharPointer_UTF8 (error.c_str()));
    if (PresetManager::exportAsNew (targetPath, p, &error)) return {};
    if (target.existsAsFile()) return target.getFileName() + " already exists and was not the file chosen in the dialog, so it was not replaced. Choose that file to replace it";
    return juce::String (juce::CharPointer_UTF8 (error.c_str()));
}

juce::String FmlumeAudioProcessor::importPreset (const juce::File& file, juce::String* importedName, juce::String* notice)
{
    // The file becomes a user preset of its own (new id, numbered name if taken). Loading it under
    // the id stored in the file would make it pose as the preset it was exported from: an edited
    // export of a factory preset looked as if it had replaced the factory one (D-056).
    // The file work is done outside modelMutex; nothing in the user folder is ever replaced.
    Preset p;
    std::string error;
    std::vector<std::string> warnings;
    if (! presets.importIntoUser (file.getFullPathName().toStdString(), p, &error, &warnings)) return juce::String (juce::CharPointer_UTF8 (error.c_str()));
    withModel ([&p] (PatchController& pc) { pc.loadPreset (p); return 0; });
    if (importedName != nullptr) *importedName = juce::String (juce::CharPointer_UTF8 (p.meta.displayName.c_str()));
    if (notice != nullptr && ! warnings.empty()) *notice = juce::String (juce::CharPointer_UTF8 (warnings.front().c_str()));
    return {};
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FmlumeAudioProcessor(); }
