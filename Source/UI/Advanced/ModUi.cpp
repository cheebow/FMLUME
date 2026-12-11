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
                          const std::function<void (int code, const juce::String& name)>& item)
{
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
    return s != ModSource::None && (int) s < (int) ModSource::Count && targetAvailable (p, code) && ! isRouteLoop (s, code);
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
        default: break;
    }
    if (modSourceIsMacro (s)) return "M" + juce::String ((int) s - (int) ModSource::Macro1 + 1);
    return "-";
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
    return sign + juce::String (pct) + (pc::isMacroDest (m.target) ? " % of the macro" : " % of the range");
}

juce::String routeProblem (const Preset& p, const HostParams& host, int j)
{
    const auto& m = p.data.sound.matrix[(size_t) j];
    if (routeIsEmpty (m)) return {};
    // a loop first: the model switches such a route off, and "Off" alone would not say why
    if (pc::isMacroDest (m.target) && modSourceIsMacro (m.source)) return "Loop: a macro cannot modulate a macro";
    if (isRouteLoop (m.source, m.target)) return "Loop: an LFO cannot modulate its own rate";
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

ModelKnob::Ring ringRange (const Preset& p, int code)
{
    ModelKnob::Ring r;
    if (code < 0) return r;
    const HostParams none;
    for (int j = 0; j < kNumModRoutes; ++j)
    {
        const auto& m = p.data.sound.matrix[(size_t) j];
        if (m.target != code || ! routeProblem (p, none, j).isEmpty() || routeIsEmpty (m)) continue;
        const float lo = readsBipolar (m) ? -1.0f : 0.0f;
        const float a = m.depth * lo, b = m.depth;
        r.shown = true;
        r.low += std::min (a, b);
        r.high += std::max (a, b);
    }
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
                         [&] (int c, const juce::String& name) { menu.addItem (c + 1, name, ! full && canRoute (p, s, c)); });
    return menu;
}
} // namespace modui

// ================================================================================ ModSourceBar
struct ModSourceBar::Chip final : public juce::Component, public juce::SettableTooltipClient
{
    Chip (ModSourceBar& o, ModSource s) : owner (o), source (s)
    {
        setTooltip (modui::sourceName (s) + ": drag onto a knob to modulate it, or click for a list of destinations.");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f, 3.0f);
        g.setColour (used ? col::panelHi : col::panel);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (used ? col::accent : col::outline);
        g.drawRoundedRectangle (r, 5.0f, used ? 1.4f : 1.0f);
        // live value: a thin bar along the bottom
        auto bar = r.reduced (4.0f, 0.0f).removeFromBottom (3.0f).translated (0.0f, -2.0f);
        g.setColour (col::outline.withAlpha (0.6f));
        g.fillRect (bar);
        g.setColour ((modSourceIsMacro (source) ? col::violet : col::accent).withAlpha (used ? 1.0f : 0.6f));
        g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, live)));
        g.setColour (col::text);
        g.setFont (font (11.5f, true));
        g.drawText (modui::shortSourceName (source), r.withTrimmedBottom (4.0f), juce::Justification::centred, false);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 4) return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
        {
            dragging = true;
            container->startDragging (modSourceDragPrefix + juce::String ((int) source), this, juce::ScaledImage (createComponentSnapshot (getLocalBounds())));
        }
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (! dragging && owner.onChipClicked) owner.onChipClicked (source, *this);
        dragging = false;
    }
    ModSourceBar& owner;
    ModSource source;
    float live = 0.0f;
    bool used = false, dragging = false;
};

ModSourceBar::ModSourceBar (Ctx& c) : ctx (c)
{
    const ModSource order[] = { ModSource::LFO1, ModSource::LFO2, ModSource::ModEnv, ModSource::ModEnv2, ModSource::Velocity, ModSource::Keytrack,
                                ModSource::ModWheel, ModSource::Aftertouch, ModSource::Macro1, ModSource::Macro2, ModSource::Macro3, ModSource::Macro4,
                                ModSource::Macro5, ModSource::Macro6, ModSource::Macro7, ModSource::Macro8 };
    for (auto s : order) { chips.push_back (std::make_unique<Chip> (*this, s)); addAndMakeVisible (*chips.back()); }
    styleLabel (hint, 11.5f);
    hint.setText ("MODULATE", juce::dontSendNotification);
    hint.setTooltip ("Drag a source onto a knob with a ring-capable value (operators, filter, LFO rate, effects) to add a route. Right-click a knob to edit its routes.");
    addAndMakeVisible (hint);
}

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
    hint.setBounds (r.removeFromLeft (78));
    const int n = (int) chips.size();
    const int gap = 8; // between the 8 performance sources and the 8 macros
    const float w = (float) (r.getWidth() - gap) / (float) n;
    float x = (float) r.getX();
    for (int i = 0; i < n; ++i)
    {
        if (i == 8) x += (float) gap;
        chips[(size_t) i]->setBounds (juce::roundToInt (x), r.getY(), juce::roundToInt (x + w) - juce::roundToInt (x), r.getHeight());
        x += w;
    }
}

void ModSourceBar::refresh (const Preset& p)
{
    for (auto& chip : chips)
    {
        bool used = false;
        for (const auto& m : p.data.sound.matrix) used = used || (m.enabled && m.source == chip->source && m.target >= 0);
        if (used != chip->used) { chip->used = used; chip->repaint(); }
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
        for (auto* comp : std::initializer_list<juce::Component*> { &on, &number, &source, &dest, &amount, &polarity, &curve, &remove, &note }) addAndMakeVisible (comp);
    }
    struct Columns { juce::Rectangle<int> on, number, source, dest, amount, polarity, curve, remove, note; };
    static Columns columns (juce::Rectangle<int> r)
    {
        Columns c;
        c.on = r.removeFromLeft (40);
        c.number = r.removeFromLeft (20);
        r.removeFromLeft (4);
        c.source = r.removeFromLeft (juce::jlimit (96, 128, r.getWidth() * 13 / 100));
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
    juce::Label note;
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
