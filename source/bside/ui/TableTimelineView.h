#pragma once

// What the applied table plays (docs/architecture.md 9.9.4.4): one column per step for a held note and then the key released,
// display only. The page runs the table (models/TableTimelineModel, the engine's own code) and hands the result over with
// setPicture; this view lays out everything it draws there (blocks, lines, prepared texts), so paint() allocates nothing.
//
// Drawn per lane: Osc 1-3 a block per step at the relative pitch (semitones from note 60; an absolute pitch shows its note name),
// filled while the gate is on, grey after; the wave name where it changes; the pulse width as a line when the pulse lane writes.
// Filter: the cutoff line, resonance and mode where they change. A lane the table does not use says so. The song's beats are
// lines (solid under Follow tempo, dashed otherwise), the note starts on beat 1; the key release is a line. Role image, with a
// text summary as its accessibility description; no mouse, no focus.

#include "bside/program/Program.h"
#include "bside/ui/PageSupport.h"
#include "bside/ui/models/TableTimelineModel.h"
#include "common/ui/PreparedText.h"

#include <array>
#include <vector>

namespace bs::ui
{
class TableTimelineView final : public juce::Component
{
public:
    TableTimelineView (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~TableTimelineView() override;

    int getPart() const noexcept { return partIndex; }
    PageServices& getServices() const noexcept { return svc; }

    /** What to draw. `model` (owned by the page, kept alive while shown) holds the run; null or `hasTable` false: the sound has no
        table. `bpm` places the beat lines, solid when `followTempo`. `tempoNote` is the small text at the top right. */
    struct Picture
    {
        const model::TableTimelineModel* model = nullptr;
        bool hasTable = false;
        std::array<bool, vs::bside::program::kNumLanes> laneUsed {};
        double bpm = 120.0;
        bool followTempo = false;
        juce::String tempoNote;
        int chipModel = 1;      // chip.model (0 Model A, 1 Model B): the cutoff scale's Hz
        double variation = 0.5; // chip.variation as a fraction (Model A)
    };
    void setPicture (const Picture& p);

    /** The accessibility text (also the component's description): "Osc 1: +0 +5 +9 repeating; released at step 36". */
    const juce::String& getSummary() const noexcept { return summary; }
    /** Test aids: how many beat lines and step columns are drawn, and the x of a column's left edge / of a beat line. */
    int numBeatLines() const noexcept { return static_cast<int> (beatX.size()); }
    float beatLineX (int i) const noexcept { return beatX[static_cast<std::size_t> (i)]; }
    int numColumns() const noexcept { return columns; }
    float columnX (int k) const noexcept;
    float columnWidth() const noexcept { return colW; }
    /** The x of the key-release line (the note-off's own time), or a negative value when the window ends first. */
    float releaseX() const noexcept { return releaseLineX; }
    bool beatsSolid() const noexcept { return picture.followTempo; }

    void paint (juce::Graphics&) override;
    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    struct Rect
    {
        juce::Rectangle<float> r;
        juce::Colour c;
    };
    void rebuild();
    void layoutOsc (int n, juce::Rectangle<float> lane);
    void layoutFilter (juce::Rectangle<float> lane);
    void addText (const juce::String& text, juce::Rectangle<float> area, juce::Colour c, bool bold = false,
                  juce::Justification j = juce::Justification::centredLeft);
    juce::String buildSummary() const;
    /** Keeps `r` for a label when it overlaps no label placed before (rebuild). */
    bool placeIfFree (juce::Rectangle<float> r);
    /** A lane's "not used by the table" line; the beat lines leave its box out. */
    void addQuietText (const juce::String& text, juce::Rectangle<float> lane);

    int partIndex;
    PageServices& svc;
    vs::ui::PaintFonts fonts;
    Picture picture;
    juce::String summary;

    // laid out by rebuild (message thread, on a change), drawn by paint
    std::vector<Rect> rects;
    std::vector<vs::ui::PreparedText> texts;
    std::vector<juce::Colour> textColours;
    std::vector<float> beatX;
    std::vector<juce::Rectangle<float>> placed;
    std::vector<juce::Rectangle<float>> quiet;
    int columns = 0;
    float colW = 0.0f, gridX = 0.0f, releaseLineX = -1.0f;
    juce::Rectangle<float> plot;
};
} // namespace bs::ui
