#include "UI/Advanced/ModUi.h"

namespace ui
{
using namespace fmlume;

namespace modui
{
namespace
{
const char* const kFxNames[kNumFx] = { "EQ", "Drive", "Chorus", "Phaser", "Flanger", "Compressor", "Bitcrusher", "Delay", "Reverb" };

bool readsBipolar (const ModSlot& m)
{
    return m.polarity == RoutePolarity::Bipolar || (m.polarity == RoutePolarity::Auto && modSourceIsBipolar (m.source));
}

// Is anything moved by this macro (an assignment, or a route that reads it)?
bool macroDoesSomething (const Preset& p, int macro)
{
    if (p.data.sound.macros[(size_t) macro].numMappings > 0) return true;
    const auto src = (ModSource) ((int) ModSource::Macro1 + macro);
    for (const auto& m : p.data.sound.matrix)
        if (m.enabled && m.source == src && m.target >= 0) return true;
    return false;
}

void addDestinationItems (const Preset& p, const std::function<void (const juce::String&)>& heading,
                          const std::function<void (int code, const juce::String& name)>& item, ModSource source = ModSource::None)
{
    // a voice source: the per-note destinations first (marked), then the others (the newest note)
    if (modSourceIsVoice (source))
    {
        auto voiceSection = [&] (const juce::String& name, int from, int to, bool perVoice) {
            bool header = false;
            for (int c = from; c < to; ++c)
            {
                if (! isModTarget (c) || ! targetAvailable (p, c) || isVoiceTarget (c) != perVoice) continue;
                if (! header) { heading (name); header = true; }
                item (c, paramDisplayName (c));
            }
        };
        voiceSection ("Each note by itself: FM amounts", pc::edgeBase, pc::filterCutoff, true);
        for (int k = 0; k < kNumOps; ++k) voiceSection ("Each note by itself: Operator " + juce::String (k + 1), pc::op (k, 0), pc::op (k + 1, 0), true);
        voiceSection ("Each note by itself: Pitch", pc::pitch, pc::pitch + 1, true);
        voiceSection ("The newest note: filter / global", pc::filterCutoff, pc::matrixDepthBase, false);
        voiceSection ("The newest note: effects", pc::fxBase, pc::fxEnd, false);
        heading ("The newest note: macros");
        for (int i = 0; i < kNumMacros; ++i) item (pc::macroDest (i), "Macro " + juce::String (i + 1));
        return;
    }
    auto section = [&] (const juce::String& name, int from, int to) {
        bool header = false;
        for (int c = from; c < to; ++c)
        {
            if (! isModTarget (c) || ! targetAvailable (p, c)) continue;
            if (! header) { heading (name); header = true; }
            item (c, paramDisplayName (c));
        }
    };
    section ("FM amounts", pc::edgeBase, pc::filterCutoff);
    for (int k = 0; k < kNumOps; ++k) section ("Operator " + juce::String (k + 1), pc::op (k, 0), pc::op (k + 1, 0));
    section ("Filter / global", pc::filterCutoff, pc::matrixDepthBase);
    section ("Effects", pc::fxBase, pc::fxEnd);
    heading ("Macros");
    for (int i = 0; i < kNumMacros; ++i) item (pc::macroDest (i), "Macro " + juce::String (i + 1));
}
} // namespace

bool routeIsEmpty (const ModSlot& m)
{
    return m.source == ModSource::None && m.target < 0 && ! m.enabled;
}

int freeRoute (const Preset& p)
{
    for (int j = 0; j < kNumModRoutes; ++j)
        if (routeIsEmpty (p.data.sound.matrix[(size_t) j])) return j;
    return -1;
}

int usedRoutes (const Preset& p)
{
    int n = 0;
    for (const auto& m : p.data.sound.matrix) n += routeIsEmpty (m) ? 0 : 1;
    return n;
}

bool targetAvailable (const Preset& p, int c)
{
    if (pc::isMacroDest (c)) return true;
    if (! isModTarget (c) || ! paramExists (p.data, c)) return false;
    if (pc::isOp (c) && ! p.data.sound.engine.operators[(size_t) (c / kOpFieldCount)].enabled) return false;
    return true;
}

bool canRoute (const Preset& p, ModSource s, int code)
{
    return s != ModSource::None && (int) s < (int) ModSource::Count && targetAvailable (p, code) && ! routeWouldLoop (p.data.sound, s, code);
}

juce::String dropProblem (const Preset& p, ModSource s, int code)
{
    if (code < 0 || ! isRouteTarget (code)) return "this knob is not a modulation destination";
    if (! pc::isMacroDest (code) && ! paramExists (p.data, code)) return "this setting is not used in this sound";
    if (pc::isOp (code) && ! p.data.sound.engine.operators[(size_t) (code / kOpFieldCount)].enabled)
        return "Operator " + juce::String (code / kOpFieldCount + 1) + " is off";
    if (routeWouldLoop (p.data.sound, s, code)) return "it would make a loop (this setting moves " + sourceName (s) + ")";
    if (freeRoute (p) < 0) return "all 16 routes are in use (remove one in Filter & Mod > Matrix)";
    if (! canRoute (p, s, code)) return "this route is not possible";
    return {};
}

int addRoute (Preset& p, ModSource s, int code, float depth)
{
    if (! canRoute (p, s, code)) return -1;
    const int j = freeRoute (p);
    if (j < 0) return -1;
    ModSlot& m = p.data.sound.matrix[(size_t) j];
    m = ModSlot {};
    m.source = s;
    m.target = (int16_t) code;
    m.depth = depth;
    m.enabled = true;
    return j;
}

juce::String fxName (int type) { return type >= 0 && type < kNumFx ? kFxNames[type] : ""; }
juce::String sourceName (ModSource s) { return s == ModSource::None ? "(none)" : labels::modSource[(size_t) s]; }

juce::String shortSourceName (ModSource s)
{
    switch (s)
    {
        case ModSource::LFO1: return "LFO 1";
        case ModSource::LFO2: return "LFO 2";
        case ModSource::ModEnv: return "Env 1";
        case ModSource::ModEnv2: return "Env 2";
        case ModSource::Velocity: return "Vel";
        case ModSource::Keytrack: return "Key";
        case ModSource::ModWheel: return "Wheel";
        case ModSource::Aftertouch: return "AT";
        case ModSource::VoiceVelocity: return "Vel";
        case ModSource::VoiceKeytrack: return "Key";
        case ModSource::VoiceLFO: return "LFO";
        case ModSource::VoiceModEnv: return "Env";
        default: break;
    }
    if (modSourceIsMacro (s)) return "M" + juce::String ((int) s - (int) ModSource::Macro1 + 1);
    return "-";
}

bool routeRunsPerVoice (const ModSlot& m) { return m.target >= 0 && routeIsPerVoice (m.source, m.target); }

juce::String scopeText (const ModSlot& m)
{
    if (routeRunsPerVoice (m)) return "each note by itself";
    if (modSourceIsVoice (m.source) && m.target >= 0) return "the newest note";
    return {};
}

SourceGroup sourceGroup (ModSource s)
{
    if (modSourceIsVoice (s)) return SourceGroup::voice;
    if (modSourceIsMacro (s)) return SourceGroup::macro;
    return SourceGroup::global;
}

juce::String sourceGroupName (SourceGroup g)
{
    return g == SourceGroup::voice ? "Voice (each note)" : g == SourceGroup::macro ? "Macros" : "Global (all notes)";
}

juce::String sourceTip (ModSource s)
{
    switch (s)
    {
        case ModSource::Velocity: return "Velocity (global): the last note's velocity, the same for every sounding note.";
        case ModSource::Keytrack: return "Key Track (global): the last note's key (middle C = 0), the same for every sounding note.";
        case ModSource::VoiceVelocity: return "Voice Velocity: each note's own velocity. Into an operator, an FM amount or Pitch it acts on each note by itself; elsewhere it reads the newest note.";
        case ModSource::VoiceKeytrack: return "Voice Key Track: each note's own key (middle C = 0, -1 to +1). Per note into an operator, an FM amount or Pitch; elsewhere the newest note.";
        case ModSource::VoiceLFO: return "Voice LFO: an LFO that runs for each note (settings in Filter & Mod > Voice). Per note into an operator, an FM amount or Pitch; elsewhere the newest note.";
        case ModSource::VoiceModEnv: return "Voice Mod Envelope: an envelope that starts with each note (settings in Filter & Mod > Voice). Per note into an operator, an FM amount or Pitch; elsewhere the newest note.";
        default: break;
    }
    if (modSourceIsMacro (s)) return sourceName (s) + " (global): the macro's value, after the routes that move it.";
    return sourceName (s) + " (global): one value for every sounding note.";
}

juce::String depthText (float depth)
{
    const int pct = juce::roundToInt (depth * 100.0f);
    return (pct > 0 ? "+" : "") + juce::String (pct) + " %";
}

juce::String routeEffect (const ModSlot& m)
{
    const int pct = juce::roundToInt (std::fabs (m.depth) * 100.0f);
    const juce::String sign = readsBipolar (m) ? juce::String::fromUTF8 ("\xc2\xb1") : (m.depth < 0.0f ? "-" : "+");
    // the Scope column says Voice / Global; a voice source on the global side also says which note it reads
    const bool newest = modSourceIsVoice (m.source) && ! routeRunsPerVoice (m);
    return sign + juce::String (pct) + (pc::isMacroDest (m.target) ? " % of the macro" : " % of the range") + (newest ? ", newest note" : "");
}

juce::String routeProblem (const Preset& p, const HostParams& host, int j)
{
    const auto& m = p.data.sound.matrix[(size_t) j];
    if (routeIsEmpty (m)) return {};
    // a loop first: the model switches such a route off, and "Off" alone would not say why
    if (pc::isMacroDest (m.target) && modSourceIsMacro (m.source)) return "Loop: a macro cannot modulate a macro";
    if (isRouteLoop (m.source, m.target)) return "Loop: an LFO cannot modulate its own rate";
    {
        bool loops[kNumModRoutes];
        findRouteLoops (p.data.sound, loops);
        if (loops[j]) return "Loop: comes back to its own source"; // through another route or a macro (the guide explains)
    }
    if (! m.enabled) return "Off";
    if (m.source == ModSource::None) return "Choose a source";
    if (m.target < 0) return "Choose a destination";
    if (! isRouteTarget (m.target)) return "This destination cannot be modulated";
    const auto& e = p.data.sound.engine;
    const int c = m.target;
    if (pc::isOp (c))
    {
        const int k = c / kOpFieldCount, f = c % kOpFieldCount;
        const auto& op = e.operators[(size_t) k];
        if (! op.enabled) return "Operator " + juce::String (k + 1) + " is off";
        if (f == kOpRatio && op.pitchMode == PitchMode::Fixed) return "Op " + juce::String (k + 1) + " uses Fixed Hz: Ratio is not used";
        if (f == kOpFixedHz && op.pitchMode == PitchMode::Ratio) return "Op " + juce::String (k + 1) + " uses Ratio: Fixed Hz is not used";
    }
    if (pc::isEdge (c) && ! paramExists (p.data, c))
        return "FM " + juce::String ((c - pc::edgeBase) / kNumOps + 1) + ">" + juce::String ((c - pc::edgeBase) % kNumOps + 1) + " is not connected";
    if ((c == pc::filterCutoff || c == pc::filterRes) && e.filter.type == FilterType::Off) return "The filter is off";
    if ((c == pc::lfo1Rate && e.lfo[0].sync) || (c == pc::lfo2Rate && e.lfo[1].sync))
        return "LFO " + juce::String (c == pc::lfo1Rate ? 1 : 2) + " follows the tempo: Rate is not used";
    if (pc::isFx (c))
    {
        const int t = (c - pc::fxBase) / kFxParams;
        if (! p.data.fx.proc[(size_t) t].enabled) return juce::String (kFxNames[t]) + " is off";
        if (host.fxBypassAll) return "All effects are bypassed (FX Bypass)";
    }
    if (pc::isMacroDest (c) && ! macroDoesSomething (p, c - pc::macroDestBase))
        return "Macro " + juce::String (c - pc::macroDestBase + 1) + " has no assignments: moving it changes nothing";
    bool depthByMacro = false;
    if (j < kNumModSlots)
        for (const auto& mac : p.data.sound.macros)
            for (int k = 0; k < mac.numMappings; ++k) depthByMacro = depthByMacro || mac.mappings[(size_t) k].target == pc::matrixDepthBase + j;
    if (m.depth == 0.0f && ! depthByMacro) return "Amount is 0";
    return {};
}

bool routeReadsBipolar (const ModSlot& m) { return readsBipolar (m); }

ModelKnob::Ring ringRange (const Preset& p, int code, const kit::ModFocus& focus)
{
    ModelKnob::Ring r;
    if (code < 0) return r;
    const HostParams none;
    std::vector<kit::ModKnobRoute> working;
    for (int j = 0; j < kNumModRoutes; ++j)
    {
        const auto& m = p.data.sound.matrix[(size_t) j];
        if (m.target != code || routeIsEmpty (m)) continue;
        ++r.routeCount; // also a route that is switched off: the count is what the popup lists
        if (! routeProblem (p, none, j).isEmpty()) continue;
        const float lo = readsBipolar (m) ? -1.0f : 0.0f;
        const float a = m.depth * lo, b = m.depth;
        const auto key = ModHost::focusKey (m.source);
        r.shown = true;
        r.low += std::min (a, b);
        r.high += std::max (a, b);
        if (focus.isSource (key))
        {
            r.focused = true;
            r.focusLow += std::min (a, b);
            r.focusHigh += std::max (a, b);
        }
        working.push_back ({ j, key, m.depth });
    }
    for (const auto& h : kit::visibleHandles (working, focus)) r.handles.push_back ({ h.route, h.amount });
    r.dimmed = r.shown && focus.active() && ! r.focused;
    return r;
}

void fillDestinations (juce::ComboBox& box, const Preset& p)
{
    box.clear (juce::dontSendNotification);
    box.addItem ("(none)", kNoneId);
    addDestinationItems (p, [&box] (const juce::String& h) { box.addSectionHeading (h); },
                         [&box] (int c, const juce::String& name) { box.addItem (name, c + 1); });
}

juce::PopupMenu destinationMenu (const Preset& p, ModSource s)
{
    juce::PopupMenu menu;
    const bool full = freeRoute (p) < 0;
    menu.addSectionHeader (full ? "All 16 routes are in use" : sourceName (s) + " modulates ...");
    addDestinationItems (p, [&menu] (const juce::String& h) { menu.addSectionHeader (h); },
                         [&] (int c, const juce::String& name) { menu.addItem (c + 1, name, ! full && canRoute (p, s, c)); }, s);
    return menu;
}
} // namespace modui

// ================================================================================ ModSourceBar
struct ModSourceBar::Chip final : public juce::Component, public juce::SettableTooltipClient
{
    Chip (ModSourceBar& o, ModSource s) : owner (o), source (s)
    {
        if (s == ModSource::None)
        {
            setTooltip ("Show every source's routes (Esc). Drag a source onto a knob (operators, filter, LFO rate, effects) to add a route; "
                        "click a source to see and edit only its routes; right-click a knob to edit its routes.");
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            return;
        }
        setTooltip (modui::sourceTip (s) + " Click: show and edit only this source's routes. Drag onto a knob to modulate it. Right-click: a list of destinations.");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }
    // the count badge: the whole chip, as the Kit places it (its hit area is larger than the badge)
    bool overCount (juce::Point<int> pos) const { return source != ModSource::None && kit::modChipBadge::hit (getLocalBounds(), count, pos); }
    juce::String getTooltip() override
    {
        if (count > 0 && overCount (getMouseXYRelative()))
            return modui::sourceName (source) + ": " + juce::String (count) + (count == 1 ? " route" : " routes") + ". Click the number to list and edit them.";
        return SettableTooltipClient::getTooltip();
    }
    void mouseMove (const juce::MouseEvent& e) override { setCountHover (overCount (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override { setCountHover (false); }
    void setCountHover (bool over)
    {
        if (over == countHover) return;
        countHover = over;
        setMouseCursor (over ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::DraggingHandCursor);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f, 3.0f);
        if (source == ModSource::None)
        {
            // ALL: lit while no source is selected
            const bool on = owner.selected == ModSource::None;
            g.setColour (on ? col::accent.withAlpha (0.28f) : col::panel);
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (on ? col::accent : col::outline);
            g.drawRoundedRectangle (r, 5.0f, on ? 1.4f : 1.0f);
            g.setColour (on ? col::text : col::textDim);
            g.setFont (font (11.5f, true));
            g.drawText ("ALL", r, juce::Justification::centred, false);
            return;
        }
        const bool isSelected = owner.selected == source;
        // the group's colour (Global: cyan, Voice: green, Macros: violet), also on the live bar
        const auto group = modui::sourceGroup (source);
        const juce::Colour tone = group == modui::SourceGroup::voice ? col::good : group == modui::SourceGroup::macro ? col::violet : col::accent;
        g.setColour (isSelected ? tone.withAlpha (0.38f) : (used ? col::panelHi : col::panel));
        g.fillRoundedRectangle (r, 5.0f);
        // the selected source: filled with its tone, a thick bright outline
        g.setColour (isSelected ? col::text : (used ? tone : (group == modui::SourceGroup::voice ? col::good.withAlpha (0.45f) : col::outline)));
        g.drawRoundedRectangle (isSelected ? r.reduced (0.5f) : r, 5.0f, isSelected ? 2.0f : (used ? 1.4f : 1.0f));
        // live value: a thin bar along the bottom
        auto bar = r.reduced (4.0f, 0.0f).removeFromBottom (3.0f).translated (0.0f, -2.0f);
        g.setColour (col::outline.withAlpha (0.6f));
        g.fillRect (bar);
        g.setColour (tone.withAlpha (used ? 1.0f : 0.6f));
        g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, live)));
        g.setColour (col::text);
        g.setFont (font (11.5f, true));
        // the name keeps clear of the count badge (top right); on a narrow chip it is squeezed a little, not cut
        const auto badge = kit::modChipBadge::bounds (getLocalBounds(), count);
        auto name = r.withTrimmedBottom (4.0f);
        if (! badge.isEmpty()) name = name.withTrimmedLeft (2.0f).withRight (badge.getX() - 1.0f);
        g.drawFittedText (modui::shortSourceName (source), name.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        kit::modChipBadge::paint (g, getLocalBounds(), count, tone, kit::themeOf (*this), countHover, countPressed);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        menuClick = e.mods.isPopupMenu();
        countPressed = ! menuClick && overCount (e.getPosition());
        if (countPressed) repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (source == ModSource::None || menuClick || dragging || e.getDistanceFromDragStart() < 4) return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
        {
            dragging = true;
            container->startDragging (kit::modSourceDrag::description (modSourceDragPrefix, juce::String ((int) source)), this, juce::ScaledImage (createComponentSnapshot (getLocalBounds())));
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const bool onCount = std::exchange (countPressed, false);
        if (onCount) repaint();
        if (std::exchange (dragging, false) || ! e.mouseWasClicked()) return;
        // pressed and released on the count, without moving: the routes of this source. Moved: the drag, as before
        if (onCount && kit::modChipBadge::isClick (e) && overCount (e.getPosition())) countClicked();
        else clicked (menuClick);
    }
    void countClicked()
    {
        if (count > 0 && owner.onChipRoutes) owner.onChipRoutes (source, *this);
    }
    void clicked (bool rightButton)
    {
        if (source == ModSource::None) { if (owner.onAllClicked) owner.onAllClicked(); }
        else if (rightButton) { if (owner.onChipMenu) owner.onChipMenu (source, *this); }
        else if (owner.onChipClicked) owner.onChipClicked (source, *this);
    }
    ModSourceBar& owner;
    ModSource source;
    float live = 0.0f;
    int count = 0; // routes from this source: every one that is set, also switched off (the badge)
    bool used = false, dragging = false, menuClick = false, countHover = false, countPressed = false;
};

ModSourceBar::ModSourceBar (Ctx& c) : ctx (c)
{
    // three groups: Global (one value for all notes), Voice (each note, D-082), Macros
    const ModSource order[] = { ModSource::LFO1, ModSource::LFO2, ModSource::ModEnv, ModSource::ModEnv2, ModSource::Velocity, ModSource::Keytrack,
                                ModSource::ModWheel, ModSource::Aftertouch,
                                ModSource::VoiceLFO, ModSource::VoiceModEnv, ModSource::VoiceVelocity, ModSource::VoiceKeytrack,
                                ModSource::Macro1, ModSource::Macro2, ModSource::Macro3, ModSource::Macro4,
                                ModSource::Macro5, ModSource::Macro6, ModSource::Macro7, ModSource::Macro8 };
    for (auto s : order) { chips.push_back (std::make_unique<Chip> (*this, s)); addAndMakeVisible (*chips.back()); }
    for (int g = 0; g < 3; ++g)
    {
        static const char* const names[3] = { "GLOBAL", "VOICE", "MACRO" };
        static const char* const tips[3] = { "Global sources: one value for every sounding note.",
                                             "Voice sources: each note has its own value. Into an operator, an FM amount or Pitch they act on each note by itself; into anything else they read the newest note.",
                                             "Macros: their value after the routes that move them." };
        styleLabel (groupLabel[g], 9.5f, g == 1 ? col::good : col::textDim, juce::Justification::centred);
        groupLabel[g].setText (names[g], juce::dontSendNotification);
        groupLabel[g].setTooltip (tips[g]);
        addAndMakeVisible (groupLabel[g]);
    }
    all = std::make_unique<Chip> (*this, ModSource::None);
    addAndMakeVisible (*all);
}

juce::Component& ModSourceBar::allChip() { return *all; }

void ModSourceBar::setFocus (ModSource s)
{
    if (s == selected) return;
    selected = s;
    repaint();
}

void ModSourceBar::clickChip (int i, bool rightButton) { chips[(size_t) i]->clicked (rightButton); }
void ModSourceBar::clickChipCount (int i) { chips[(size_t) i]->countClicked(); }
int ModSourceBar::chipRouteCount (int i) const { return chips[(size_t) i]->count; }
juce::Rectangle<int> ModSourceBar::chipCountArea (int i) const { return kit::modChipBadge::hitArea (chips[(size_t) i]->getLocalBounds(), chips[(size_t) i]->count); }

ModSourceBar::~ModSourceBar() = default;
juce::Component& ModSourceBar::chip (int i) { return *chips[(size_t) i]; }
ModSource ModSourceBar::chipSource (int i) const { return chips[(size_t) i]->source; }

void ModSourceBar::paint (juce::Graphics& g)
{
    g.setColour (col::outline.withAlpha (0.5f));
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());
}

void ModSourceBar::resized()
{
    auto r = getLocalBounds().reduced (8, 0);
    const int n = (int) chips.size();
    {
        auto left = r.removeFromLeft (70);
        all->setBounds (left.withTrimmedTop (9).withTrimmedRight (16)); // beside the chips, below the captions' line
    }
    // groups: 8 global, 4 voice, 8 macros; a macro chip ("M1") is narrower; each group has a small caption
    const int gap = 10, caption = 9;
    float units = 0.0f;
    for (int i = 0; i < n; ++i) units += modui::sourceGroup (chips[(size_t) i]->source) == modui::SourceGroup::macro ? 0.8f : 1.0f;
    const float unit = (float) (r.getWidth() - 2 * gap) / units;
    float x = (float) r.getX();
    auto chipArea = r.withTrimmedTop (caption);
    float groupStart = x;
    int group = 0;
    for (int i = 0; i < n; ++i)
    {
        const auto g = (int) modui::sourceGroup (chips[(size_t) i]->source);
        if (g != group)
        {
            groupLabel[group].setBounds (juce::roundToInt (groupStart), r.getY(), juce::roundToInt (x - groupStart), caption + 1);
            group = g;
            x += (float) gap;
            groupStart = x;
        }
        const float w = unit * (g == (int) modui::SourceGroup::macro ? 0.8f : 1.0f);
        chips[(size_t) i]->setBounds (juce::roundToInt (x), chipArea.getY(), juce::roundToInt (x + w) - juce::roundToInt (x), chipArea.getHeight());
        x += w;
    }
    groupLabel[group].setBounds (juce::roundToInt (groupStart), r.getY(), juce::roundToInt (x - groupStart), caption + 1);
}

void ModSourceBar::refresh (const Preset& p)
{
    for (auto& chip : chips)
    {
        bool used = false;
        int count = 0;
        for (const auto& m : p.data.sound.matrix)
        {
            used = used || (m.enabled && m.source == chip->source && m.target >= 0);
            if (m.source == chip->source && ! modui::routeIsEmpty (m)) ++count;
        }
        if (used != chip->used || count != chip->count) { chip->used = used; chip->count = count; chip->repaint(); }
    }
}

void ModSourceBar::tickLive()
{
    for (auto& chip : chips)
    {
        float v = ctx.proc.getLiveSource (chip->source);
        if (modSourceIsBipolar (chip->source)) v = 0.5f * (v + 1.0f);
        if (std::fabs (v - chip->live) > 0.004f) { chip->live = v; chip->repaint(); }
    }
}

// ================================================================================ ModMatrixView
struct ModMatrixView::Row final : public juce::Component
{
    Row (Ctx& c, int i)
        : ctx (c), index (i),
          on (c, "", "Switch this route on or off",
              [i] (const Preset& p) { return p.data.sound.matrix[(size_t) i].enabled; },
              [i] (Preset& p, bool v) { p.data.sound.matrix[(size_t) i].enabled = v; }),
          source (c, "Modulation source", labels::list (labels::modSource),
                  [i] (const Preset& p) { return (int) p.data.sound.matrix[(size_t) i].source; },
                  [i] (Preset& p, int v) {
                      auto& m = p.data.sound.matrix[(size_t) i];
                      const bool wasEmpty = modui::routeIsEmpty (m);
                      m.source = (ModSource) v;
                      if (wasEmpty && v != 0) { m.enabled = true; if (m.depth == 0.0f) m.depth = modui::kNewRouteDepth; }
                  }),
          polarity (c, "How the route reads its source. Auto: as the source is (LFOs and Key Track -1..1, the others 0..1)",
                    labels::list (labels::routePolarity),
                    [i] (const Preset& p) { return (int) p.data.sound.matrix[(size_t) i].polarity; },
                    [i] (Preset& p, int v) { p.data.sound.matrix[(size_t) i].polarity = (RoutePolarity) v; }),
          curve (c, "Response curve", labels::list (labels::curve),
                 [i] (const Preset& p) { return (int) p.data.sound.matrix[(size_t) i].curve; },
                 [i] (Preset& p, int v) { p.data.sound.matrix[(size_t) i].curve = (Curve) v; }),
          amount (c, "", -100.0f, 100.0f, 0.1f, 0.0f, " %",
                  [i] (const Preset& p) { return p.data.sound.matrix[(size_t) i].depth * 100.0f; },
                  [i] (Preset& p, float v) { p.data.sound.matrix[(size_t) i].depth = juce::jlimit (-1.0f, 1.0f, v * 0.01f); })
    {
        number.setText (juce::String (i + 1), juce::dontSendNotification);
        styleLabel (number, 12.0f, col::textDim, juce::Justification::centredRight);
        amount.captionWidth = 0;
        amount.slider.setTooltip ("Amount: 100 % moves the destination across its whole range (a macro: from 0 to 100 %). Negative values move it the other way. Small values go a long way for pitch and ratio.");
        dest.setTooltip ("Destination. Only what exists in this sound is listed: the matrix never creates new FM connections or switches anything on.");
        dest.onChange = [this] {
            const int id = dest.getSelectedId();
            if (id == 0) return;
            const int code = id == modui::kNoneId ? -1 : id - 1;
            ctx.edit ([this, code] (Preset& p) {
                auto& m = p.data.sound.matrix[(size_t) index];
                const bool wasEmpty = modui::routeIsEmpty (m);
                m.target = (int16_t) code;
                if (code < 0) m.enabled = false;
                else if (wasEmpty) { m.enabled = true; if (m.depth == 0.0f) m.depth = modui::kNewRouteDepth; }
            });
        };
        remove.setButtonText (juce::String::fromUTF8 ("\xc3\x97"));
        remove.setTooltip ("Remove this route");
        remove.onClick = [this] { ctx.edit ([this] (Preset& p) { p.data.sound.matrix[(size_t) index] = ModSlot {}; }); };
        styleLabel (note, 11.5f);
        styleLabel (scope, 11.0f, col::textDim, juce::Justification::centred);
        for (auto* comp : std::initializer_list<juce::Component*> { &on, &number, &source, &scope, &dest, &amount, &polarity, &curve, &remove, &note }) addAndMakeVisible (comp);
    }
    struct Columns { juce::Rectangle<int> on, number, source, scope, dest, amount, polarity, curve, remove, note; };
    static Columns columns (juce::Rectangle<int> r)
    {
        Columns c;
        c.on = r.removeFromLeft (40);
        c.number = r.removeFromLeft (20);
        r.removeFromLeft (4);
        c.source = r.removeFromLeft (juce::jlimit (108, 132, r.getWidth() * 14 / 100));
        c.scope = r.removeFromLeft (52);
        c.dest = r.removeFromLeft (juce::jlimit (140, 210, r.getWidth() * 21 / 100));
        c.amount = r.removeFromLeft (juce::jlimit (150, 240, r.getWidth() * 25 / 100));
        c.polarity = r.removeFromLeft (92);
        c.curve = r.removeFromLeft (84);
        c.remove = r.removeFromLeft (28);
        r.removeFromLeft (8);
        c.note = r;
        return c;
    }
    void resized() override
    {
        const auto c = columns (getLocalBounds());
        on.setBounds (c.on);
        number.setBounds (c.number);
        source.setBounds (c.source.reduced (2, 1));
        scope.setBounds (c.scope.reduced (2, 2));
        dest.setBounds (c.dest.reduced (2, 1));
        amount.setBounds (c.amount.reduced (2, 0));
        polarity.setBounds (c.polarity.reduced (2, 1));
        curve.setBounds (c.curve.reduced (2, 1));
        remove.setBounds (c.remove.reduced (2, 1));
        note.setBounds (c.note);
    }
    void refresh (const Preset& p, const HostParams& host)
    {
        const auto& m = p.data.sound.matrix[(size_t) index];
        on.refreshFrom (p); source.refreshFrom (p); polarity.refreshFrom (p); curve.refreshFrom (p); amount.refreshFrom (p);
        dest.setSelectedId (m.target >= 0 ? m.target + 1 : modui::kNoneId, juce::dontSendNotification);
        if (m.target >= 0 && dest.getSelectedId() != m.target + 1) dest.setText (utf8 (routeTargetName (m.target)) + " (not here)", juce::dontSendNotification);
        const bool empty = modui::routeIsEmpty (m);
        for (auto* comp : std::initializer_list<juce::Component*> { &on, &amount, &polarity, &curve, &remove }) comp->setEnabled (! empty);
        // Global / Voice (D-082)
        const bool perVoice = modui::routeRunsPerVoice (m);
        scope.setText (empty || m.source == ModSource::None ? juce::String() : (perVoice ? "Voice" : "Global"), juce::dontSendNotification);
        scope.setColour (juce::Label::textColourId, perVoice ? col::good : col::textDim);
        scope.setColour (juce::Label::outlineColourId, empty ? juce::Colours::transparentBlack : (perVoice ? col::good.withAlpha (0.6f) : col::outline));
        scope.setTooltip (perVoice ? "Voice: this route runs for each note by itself."
                                   : modSourceIsVoice (m.source) ? "Global: a voice source into a destination shared by all notes reads the newest sounding note."
                                                                 : "Global: one value for every sounding note.");
        problem = modui::routeProblem (p, host, index);
        note.setText (empty ? juce::String() : (problem.isNotEmpty() ? problem : modui::routeEffect (m)), juce::dontSendNotification);
        note.setColour (juce::Label::textColourId, problem.isNotEmpty() ? col::warm : col::textDim);
        note.setTooltip (note.getText());
        setAlpha (empty ? 0.72f : 1.0f);
    }
    Ctx& ctx;
    int index;
    BoundToggle on;
    juce::Label number;
    BoundCombo source, polarity, curve;
    juce::ComboBox dest;
    BoundSlider amount;
    juce::TextButton remove;
    juce::Label scope, note;
    juce::String problem;
};

ModMatrixView::ModMatrixView (Ctx& c) : ctx (c)
{
    for (int i = 0; i < kNumModRoutes; ++i) { rows.push_back (std::make_unique<Row> (ctx, i)); addAndMakeVisible (*rows.back()); }
}

ModMatrixView::~ModMatrixView() = default;

juce::String ModMatrixView::problemText (int i) const { return rows[(size_t) i]->problem; }

void ModMatrixView::paint (juce::Graphics& g)
{
    if (rows.empty()) return;
    const auto c = Row::columns (getLocalBounds().withHeight (kHeaderHeight));
    g.setColour (col::textDim);
    g.setFont (font (11.0f));
    g.drawText ("On", c.on.reduced (4, 0), juce::Justification::centredLeft);
    g.drawText ("Source", c.source.reduced (4, 0), juce::Justification::centredLeft);
    g.drawText ("Scope", c.scope, juce::Justification::centred);
    g.drawText ("Destination", c.dest.reduced (4, 0), juce::Justification::centredLeft);
    g.drawText ("Amount", c.amount.reduced (4, 0), juce::Justification::centredLeft);
    g.drawText ("Polarity", c.polarity.reduced (4, 0), juce::Justification::centredLeft);
    g.drawText ("Curve", c.curve.reduced (4, 0), juce::Justification::centredLeft);
    g.drawText ("Effect", c.note, juce::Justification::centredLeft);
    if (flashRow >= 0)
    {
        const auto elapsed = juce::Time::getMillisecondCounter() - flashStart;
        if (elapsed < 1500)
        {
            g.setColour (col::accent.withAlpha (0.18f * (1.0f - (float) elapsed / 1500.0f)));
            g.fillRoundedRectangle (rows[(size_t) flashRow]->getBounds().toFloat(), 4.0f);
        }
        else flashRow = -1;
    }
}

void ModMatrixView::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (kHeaderHeight);
    const int rh = juce::jlimit (kMinRowHeight, kMaxRowHeight, r.getHeight() / kNumModRoutes);
    for (auto& row : rows) row->setBounds (r.removeFromTop (rh).reduced (0, 1));
}

void ModMatrixView::highlight (int route)
{
    flashRow = route;
    flashStart = juce::Time::getMillisecondCounter();
    repaint();
}

void ModMatrixView::refresh (const Preset& p)
{
    // the destination lists depend on what exists in the sound
    juce::String sig;
    const auto& s = p.data.sound;
    for (auto& op : s.engine.operators) sig << (op.enabled ? '1' : '0');
    for (int i = 0; i < s.engine.numEdges; ++i) sig << (int) s.engine.edges[(size_t) i].from << (int) s.engine.edges[(size_t) i].to;
    for (auto& pr : p.data.fx.proc) sig << (pr.enabled ? 'e' : 'd');
    if (sig != targetSignature)
    {
        targetSignature = sig;
        for (auto& row : rows) modui::fillDestinations (row->dest, p);
    }
    const HostParams host = ctx.proc.currentHostParams();
    for (auto& row : rows) row->refresh (p, host);
    if (flashRow >= 0) repaint();
}
juce::Component& ModMatrixView::rowComponent (int i) { return *rows[(size_t) i]; }
} // namespace ui
