// Mod Matrix editing on the Advanced page (docs/DECISIONS.md D-081): helpers on the model, the source chips and the
// list of the 16 routes. None of them keeps its own copy of the routes: they read the preset and edit it through Ctx.
#pragma once
#include "UI/Common/Bindings.h"

namespace ui
{
namespace modui
{
constexpr float kNewRouteDepth = 0.25f; // a route made by dropping a chip or from a menu
constexpr int kNoneId = 10000;          // "(none)" in a destination list (other items: code + 1)

bool routeIsEmpty (const fmlume::ModSlot&);
int freeRoute (const fmlume::Preset&);   // first empty route, -1 when all 16 are used
int usedRoutes (const fmlume::Preset&);
bool targetAvailable (const fmlume::Preset&, int code);                // the destination exists in this sound
bool canRoute (const fmlume::Preset&, fmlume::ModSource, int code);    // a valid destination, and not a loop
// Why a drop of `source` on the knob of `code` would add no route (empty: it would add one). Shown while dragging.
juce::String dropProblem (const fmlume::Preset&, fmlume::ModSource, int code);
int addRoute (fmlume::Preset&, fmlume::ModSource, int code, float depth = kNewRouteDepth); // route index, -1 if full / refused
// Why route j changes nothing now (empty when it works, and for an empty route).
juce::String routeProblem (const fmlume::Preset&, const fmlume::HostParams&, int j);
// What route j does, for a working route ("+25 % of the range").
juce::String routeEffect (const fmlume::ModSlot&);
// Range of the working routes into `code` (normalised offsets from the stored value: low <= 0 <= high), the handles
// to show for the source focus (none selected: only for a single route; a source selected: its routes), the number
// of routes into the knob and whether the selected source is among them (PS-002 R32).
ModelKnob::Ring ringRange (const fmlume::Preset&, int code, const kit::ModFocus& focus = {});
// Whether route m reads its source both ways (its polarity, or the source's own when Auto).
bool routeReadsBipolar (const fmlume::ModSlot&);
juce::String sourceName (fmlume::ModSource);
juce::String fxName (int type); // "Chorus"
juce::String shortSourceName (fmlume::ModSource);
// Global / Voice (D-082): "Voice" when the route runs for each note, "Global" otherwise; and a short line that
// says so ("each note by itself", "the newest note", "the same for every note").
bool routeRunsPerVoice (const fmlume::ModSlot&);
juce::String scopeText (const fmlume::ModSlot&);
// The source groups of the chips and of the "Add modulation" menus.
enum class SourceGroup { global, voice, macro };
SourceGroup sourceGroup (fmlume::ModSource);
juce::String sourceGroupName (SourceGroup);
juce::String sourceTip (fmlume::ModSource); // what a source is (chips, menus)
juce::String depthText (float depth); // "+25 %"
// Destinations for a route: every Mod Matrix target of this sound, then the macros. Item id = code + 1.
void fillDestinations (juce::ComboBox&, const fmlume::Preset&);
juce::PopupMenu destinationMenu (const fmlume::Preset&, fmlume::ModSource); // the same list, for a chip (loops greyed)
} // namespace modui

// The source chips. Drag one onto a knob to add a route. Click one to select that source (the source focus, PS-002
// R32): the knobs it moves stand out and the handles on the rings are its routes only; ALL at the left, the same chip
// again or Escape show every source again. Right-click one for a list of destinations (a click, before the focus).
// A chip whose source has routes shows how many (every route from it, also switched off, on whatever page; D-090);
// a click on that count lists them (the destinations, with Amount, Polarity, On, remove, and a way to each knob).
class ModSourceBar final : public juce::Component
{
public:
    explicit ModSourceBar (Ctx&);
    ~ModSourceBar() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    // used: sources of working routes; live values 0..1 for the small level bars
    void refresh (const fmlume::Preset&);
    void tickLive();
    std::function<void (fmlume::ModSource, juce::Component&)> onChipClicked; // select / release the source
    std::function<void (fmlume::ModSource, juce::Component&)> onChipMenu;    // right-click: the destinations
    std::function<void (fmlume::ModSource, juce::Component&)> onChipRoutes;  // a click on the count: its routes
    std::function<void()> onAllClicked;
    // The selected source (None: all), for drawing. The page owns the focus.
    void setFocus (fmlume::ModSource selected);
    fmlume::ModSource focusSource() const { return selected; }
    juce::Component& allChip();
    // A click as the mouse does it (tests): left = select, right = the destinations.
    void clickChip (int i, bool rightButton = false);
    void clickChipCount (int i);             // the count badge, as a click there does it
    int chipRouteCount (int i) const;        // the number on the chip (0: no badge)
    juce::Rectangle<int> chipCountArea (int i) const; // where a click counts as the badge (the chip's coordinates)
    static constexpr int kHeight = 38; // a caption for each group (Global, Voice, Macros) over the chips
    int numChips() const { return (int) chips.size(); }
    juce::Component& chip (int i);
    fmlume::ModSource chipSource (int i) const;

private:
    struct Chip;
    Ctx& ctx;
    std::vector<std::unique_ptr<Chip>> chips;
    std::unique_ptr<Chip> all; // ALL (source None): shows every source's routes
    juce::Label groupLabel[3];
    fmlume::ModSource selected = fmlume::ModSource::None;
};

// The 16 routes. One row: On, Source, Global / Voice, Destination, Amount, Polarity, Curve, remove, and what the
// route does (or why it does nothing).
class ModMatrixView final : public juce::Component
{
public:
    explicit ModMatrixView (Ctx&);
    ~ModMatrixView() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh (const fmlume::Preset&);
    void highlight (int route); // flashes a row (a route just made)
    static constexpr int kHeaderHeight = 20, kMinRowHeight = 22, kMaxRowHeight = 30;
    // Height that shows all 16 rows (the Matrix page is never shorter at the editor's minimum size).
    static constexpr int kMinHeight = kHeaderHeight + fmlume::kNumModRoutes * kMinRowHeight;

    struct Row;
    Row& row (int i) { return *rows[(size_t) i]; }
    juce::Component& rowComponent (int i); // tests: where a row is
    juce::String problemText (int i) const;

private:
    Ctx& ctx;
    std::vector<std::unique_ptr<Row>> rows;
    juce::String targetSignature;
    int flashRow = -1;
    juce::uint32 flashStart = 0;
};
} // namespace ui
