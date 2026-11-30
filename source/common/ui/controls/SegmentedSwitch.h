#pragma once

// SegmentedSwitch and Toggle (docs/architecture.md 9.2.2). A segmented switch shows one segment
// per value of a choice or stepped parameter (captions = the choice labels unless the page gives
// aliases, which must be as many as the choices); a toggle is a latching Off/On button.

#include "common/ui/PreparedText.h"
#include "common/ui/controls/BoundComponent.h"
#include "common/ui/models/SegmentModel.h"

#include <functional>
#include <vector>

namespace vs::ui
{
class SegmentedSwitch final : public BoundComponent
{
public:
    /** `captions` empty: the parameter's own choice labels. `label` empty: no label row. */
    SegmentedSwitch (UiContext& ctx, const juce::String& paramId, const juce::String& label, int part,
                     juce::StringArray captions = {}, Placement placement = Placement::Primary);
    ~SegmentedSwitch() override;

    int numSegments() const noexcept { return model.numSegments(); }
    /** The lit segment as shown now. */
    int litSegment() const;
    const juce::StringArray& getCaptions() const noexcept { return captions; }
    juce::Rectangle<float> segmentBounds (int index) const;
    model::SegmentModel& getModel() noexcept { return model; }
    bool showsMirroredValue (juce::String& why) const override;
    void cancelInteraction() override { model.cancel(); }

    /** Optional decoration of a segment (pattern icons, per-segment colours): called after the
        lit fill and before the caption, with the segment's area. `cards`: the segments are as tall
        as the control (below the label) and the caption sits at the bottom of each, leaving the
        rest to the painter. Called from paint(): it must not allocate. */
    using SegmentPainter = std::function<void (juce::Graphics&, juce::Rectangle<float> segment, int index, bool lit)>;
    void setSegmentPainter (SegmentPainter painter, bool cards = false);
    /** A larger switch (the Arp + Seq mode switch): caption size and row height in logical px. */
    void setLargeStyle (float captionPx, int rowHeightPx);
    /** Lays the segments out in rows (docs/architecture.md 9.9.1): `segmentsPerRow` from the top, summing to
        numSegments() (e.g. { 5, 4 }), each row the regular row height, `rowGapPx` apart; segments keep their
        order (left to right, then the next row). Empty (the default): one row. Not with card segments.
        Keys in rows: Left / Right step through the order; Up / Down go to the row above / below at the same column. */
    void setRowLayout (std::vector<int> segmentsPerRow, int rowGapPx = 4);
    int numRows() const noexcept { return rowCounts.empty() ? 1 : static_cast<int> (rowCounts.size()); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void idle (double nowMs) override { model.idle (nowMs); }
    bool isInGesture() const override { return model.isInGesture(); }
    float shownValue() const override;
    /** Lays the label and the captions out (regular and bold) after a size or style change; paint() only draws. */
    void prepareText();
    /** Rows only: the row of segment `index` and its place in that row. */
    void rowOf (int index, int& rowIndex, int& inRow) const noexcept;
    /** Rows only: the segment under `pos` (-1 for none), with the one-row case's vertical tolerance. */
    int segmentAtInRows (juce::Point<float> pos) const;
    /** Rows only: the segment one row up (rowStep -1) or down (+1) at the same column, -1 past the edge. */
    int segmentAbove (int index, int rowStep) const;
    void paintRows (juce::Graphics&);

    juce::StringArray captions;
    model::SegmentModel model;
    juce::Rectangle<float> labelArea, row;
    SegmentPainter painter;
    bool cardLayout = false;
    float captionPx = metrics::kText;
    int rowHeightPx = metrics::kSegment;
    juce::Font captionFont, captionBoldFont;
    PreparedText labelPrepared;
    std::vector<PreparedText> captionPrepared, captionBoldPrepared;
    std::vector<int> rowCounts;                 // setRowLayout; empty: one row
    std::vector<juce::Rectangle<float>> rowAreas; // per row (rows only), made by resized()
    int rowGap = 4;
};

class Toggle final : public BoundComponent
{
public:
    Toggle (UiContext& ctx, const juce::String& paramId, const juce::String& caption, int part, Placement placement = Placement::Primary);
    ~Toggle() override;

    bool isOn() const;
    model::ToggleModel& getModel() noexcept { return model; }
    bool showsMirroredValue (juce::String& why) const override;
    void cancelInteraction() override { model.cancel(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void idle (double nowMs) override { model.idle (nowMs); }
    void valueChanged() override;
    void resized() override;
    float shownValue() const override;

    model::ToggleModel model;
    PreparedText labelPrepared, labelBoldPrepared; // regular when off, bold when on
};
} // namespace vs::ui
