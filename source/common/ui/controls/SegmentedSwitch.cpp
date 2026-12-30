#include "common/ui/controls/SegmentedSwitch.h"

#include "common/ui/ClickFocus.h"

#include <algorithm>

namespace vs::ui
{
namespace
{
double now() { return juce::Time::getMillisecondCounterHiRes(); }

int choiceCount (ParamHandle& h)
{
    const int steps = h.numSteps();
    return steps >= 2 ? steps : 2;
}

juce::StringArray defaultCaptions (ParamHandle& h)
{
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (&h.param()))
        return c->choices;
    juce::StringArray s;
    const int n = choiceCount (h);
    for (int i = 0; i < n; ++i)
        s.add (h.param().getText (static_cast<float> (i) / static_cast<float> (n - 1), 1024));
    return s;
}

/** Screen readers: the full choice text as the value. */
class ChoiceValue final : public juce::AccessibilityTextValueInterface
{
public:
    ChoiceValue (BoundComponent& c, ParamHandle& h) : comp (c), handle (h) {}
    bool isReadOnly() const override { return false; }
    juce::String getCurrentValueAsString() const override { return comp.shownText(); }
    void setValueAsString (const juce::String& t) override
    {
        float v = 0.0f;
        if (handle.parse (t, v))
            model::writeOnce (handle, v);
    }

private:
    BoundComponent& comp;
    ParamHandle& handle;
};

model::Key keyFor (int code, bool& known)
{
    known = true;
    if (code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey)
        return model::Key::Increase;
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::downKey)
        return model::Key::Decrease;
    if (code == juce::KeyPress::homeKey)
        return model::Key::Home;
    if (code == juce::KeyPress::endKey)
        return model::Key::End;
    known = false;
    return model::Key::Reset;
}
} // namespace

SegmentedSwitch::SegmentedSwitch (UiContext& c, const juce::String& paramId, const juce::String& labelText, int partIndex,
                                  juce::StringArray aliases, Placement placement)
    : BoundComponent (c, paramId, labelText, partIndex, "SegmentedSwitch", placement, 0),
      captions (aliases.isEmpty() ? defaultCaptions (handle) : aliases),
      model (handle, choiceCount (handle)),
      captionFont (c.theme.fonts().text),
      captionBoldFont (c.theme.fonts().textBold)
{
    // The registry entry was made by the base; record the caption count now that it is known.
    ctx.registry.setCaptions (this, captions.size());
    jassert (captions.size() == model.numSegments()); // alias count must equal the choice count
    refresh();
}

SegmentedSwitch::~SegmentedSwitch()
{
    model.cancel();
}

float SegmentedSwitch::shownValue() const
{
    // While this switch writes, the live value (the next tick shows it everywhere else too).
    return model.isInGesture() ? handle.value() : BoundComponent::shownValue();
}

int SegmentedSwitch::litSegment() const
{
    return model.indexOf (drawnValue());
}

bool SegmentedSwitch::showsMirroredValue (juce::String& why) const
{
    if (! BoundComponent::showsMirroredValue (why))
        return false;
    const int expected = model.indexOf (ctx.mirror.value (handle.getIndex()));
    if (litSegment() != expected)
    {
        why << getComponentID() << ": lit segment " << litSegment() << ", expected " << expected;
        return false;
    }
    return true;
}

void SegmentedSwitch::resized()
{
    auto r = getLocalBounds().toFloat();
    labelArea = label.isNotEmpty() ? r.removeFromTop (static_cast<float> (metrics::kLabelRow)) : juce::Rectangle<float>();
    if (! rowCounts.empty())
    {
        // Rows from the top of the area below the label; `row` is their union (focus ring, hit area).
        rowAreas.clear();
        const float h = static_cast<float> (rowHeightPx);
        for (size_t k = 0; k < rowCounts.size(); ++k)
            rowAreas.push_back ({ r.getX(), r.getY() + static_cast<float> (k) * (h + static_cast<float> (rowGap)), r.getWidth(), h });
        row = rowAreas.front().getUnion (rowAreas.back());
    }
    else
        row = cardLayout ? r : r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), static_cast<float> (rowHeightPx)));
    prepareText();
}

void SegmentedSwitch::prepareText()
{
    if (! labelArea.isEmpty())
        labelPrepared.setLine (label, ctx.theme.fonts().text, labelArea, juce::Justification::centredLeft);
    else
        labelPrepared.clear();
    captionPrepared.resize (static_cast<size_t> (model.numSegments()));
    captionBoldPrepared.resize (static_cast<size_t> (model.numSegments()));
    for (int i = 0; i < model.numSegments(); ++i)
    {
        const auto seg = segmentBounds (i).reduced (1.0f);
        const auto area = cardLayout ? seg.withTrimmedTop (seg.getHeight() - 20.0f).reduced (2.0f, 0.0f) : seg.reduced (2.0f, 0.0f);
        captionPrepared[static_cast<size_t> (i)].setLine (captions[i], captionFont, area, juce::Justification::centred);
        captionBoldPrepared[static_cast<size_t> (i)].setLine (captions[i], captionBoldFont, area, juce::Justification::centred);
    }
}

void SegmentedSwitch::setLargeStyle (float px, int rowHeight)
{
    captionPx = px;
    rowHeightPx = rowHeight;
    captionFont = ctx.theme.font (px);
    captionBoldFont = ctx.theme.font (px, true);
    resized();
    repaint();
}

void SegmentedSwitch::setRowLayout (std::vector<int> segmentsPerRow, int rowGapPx)
{
    int sum = 0;
    for (const int n : segmentsPerRow)
        sum += n > 0 ? n : 0;
    const bool valid = ! segmentsPerRow.empty() && sum == model.numSegments()
                       && std::all_of (segmentsPerRow.begin(), segmentsPerRow.end(), [] (int n) { return n > 0; });
    jassert (segmentsPerRow.empty() || valid); // the rows must hold every segment
    jassert (! cardLayout);                    // card segments are one row
    rowCounts = valid && ! cardLayout ? std::move (segmentsPerRow) : std::vector<int>();
    rowAreas.clear();
    rowGap = juce::jmax (0, rowGapPx);
    resized();
    repaint();
}

void SegmentedSwitch::rowOf (int index, int& rowIndex, int& inRow) const noexcept
{
    rowIndex = 0;
    inRow = index;
    while (rowIndex + 1 < static_cast<int> (rowCounts.size()) && inRow >= rowCounts[static_cast<size_t> (rowIndex)])
        inRow -= rowCounts[static_cast<size_t> (rowIndex++)];
}

int SegmentedSwitch::segmentAtInRows (juce::Point<float> pos) const
{
    // The same tolerance as one row: 4 px above the first row and below the last; the gap between two rows is
    // split at its middle. Then the segment by x within that row.
    if (rowAreas.size() != rowCounts.size() || rowAreas.empty())
        return -1;
    const auto last = rowAreas.size() - 1;
    int first = 0;
    for (size_t k = 0; k < rowAreas.size(); ++k)
    {
        const auto& area = rowAreas[k];
        const float top = k == 0 ? area.getY() - 4.0f : (rowAreas[k - 1].getBottom() + area.getY()) * 0.5f;
        const float bottom = k == last ? area.getBottom() + 4.0f : (area.getBottom() + rowAreas[k + 1].getY()) * 0.5f;
        const int n = rowCounts[k];
        if (pos.y >= top && pos.y < bottom)
        {
            const float x = pos.x - area.getX();
            if (! (x >= 0.0f) || ! (x < area.getWidth()))
                return -1;
            const int j = juce::jmin (n - 1, static_cast<int> (x / area.getWidth() * static_cast<float> (n)));
            return first + j;
        }
        first += n;
    }
    return -1;
}

int SegmentedSwitch::segmentAbove (int index, int rowStep) const
{
    // The segment of the next row up (rowStep -1) or down (+1) under the centre of `index`; -1 at the edge.
    int k = 0, j = 0;
    rowOf (index, k, j);
    const int target = k + rowStep;
    if (target < 0 || target >= static_cast<int> (rowCounts.size()) || rowAreas.size() != rowCounts.size())
        return -1;
    const auto centre = segmentBounds (index).getCentreX();
    const auto& area = rowAreas[static_cast<size_t> (target)];
    const int n = rowCounts[static_cast<size_t> (target)];
    const int jt = juce::jlimit (0, n - 1, static_cast<int> ((centre - area.getX()) / area.getWidth() * static_cast<float> (n)));
    int first = 0;
    for (int r = 0; r < target; ++r)
        first += rowCounts[static_cast<size_t> (r)];
    return first + jt;
}

void SegmentedSwitch::setSegmentPainter (SegmentPainter p, bool cards)
{
    jassert (! (cards && ! rowCounts.empty())); // card segments are one row (as setRowLayout refuses cards)
    painter = std::move (p);
    cardLayout = cards && rowCounts.empty();
    resized();
    repaint();
}

juce::Rectangle<float> SegmentedSwitch::segmentBounds (int index) const
{
    if (! rowCounts.empty() && rowAreas.size() == rowCounts.size())
    {
        int k = 0, j = 0;
        rowOf (index, k, j);
        const auto& area = rowAreas[static_cast<size_t> (k)];
        const float rw = area.getWidth() / static_cast<float> (rowCounts[static_cast<size_t> (k)]);
        return { area.getX() + rw * static_cast<float> (j), area.getY(), rw, area.getHeight() };
    }
    const float w = row.getWidth() / static_cast<float> (model.numSegments());
    return { row.getX() + w * static_cast<float> (index), row.getY(), w, row.getHeight() };
}

void SegmentedSwitch::paintRows (juce::Graphics& g)
{
    // As paint(), per row: each row its own rounded box, dividers only between neighbours in a row.
    if (! labelArea.isEmpty())
    {
        g.setColour (inactive ? colour (Tok::TextDisabled) : colour (Tok::TextSecondary));
        labelPrepared.draw (g);
    }
    for (const auto& area : rowAreas)
    {
        g.setColour (colour (Tok::BgWindow));
        g.fillRoundedRectangle (area, metrics::kRadiusControl);
    }
    const int lit = litSegment();
    const auto acc = inactive ? accent().withAlpha (metrics::kInactiveAlpha) : accent();
    for (int i = 0; i < model.numSegments(); ++i)
    {
        const auto seg = segmentBounds (i).reduced (1.0f);
        const bool on = i == lit;
        if (on)
        {
            g.setColour (acc);
            g.fillRoundedRectangle (seg, metrics::kRadiusSmall);
        }
        if (painter)
            painter (g, seg, i, on);
        g.setColour (on ? colour (Tok::TextOnAccent) : textColour());
        (on ? captionBoldPrepared : captionPrepared)[static_cast<size_t> (i)].draw (g);
        int k = 0, j = 0;
        rowOf (i, k, j);
        if (j > 0 && ! on && i - 1 != lit)
        {
            g.setColour (colour (Tok::BgTrack));
            g.drawVerticalLine (static_cast<int> (seg.getX() - 1.0f), seg.getY() + 6.0f, seg.getBottom() - 6.0f);
        }
    }
    g.setColour (colour (Tok::BgTrack));
    for (const auto& area : rowAreas)
        g.drawRoundedRectangle (area.reduced (0.5f), metrics::kRadiusControl, 1.0f);
    if (markerAlpha > 0.0f)
        drawExternalMarker (g, segmentBounds (lit).reduced (2.0f), {}, markerAlpha, ctx.theme, false);
    if (hasKeyboardFocus (false))
        drawFocusRing (g, row, 4.0f);
}

void SegmentedSwitch::paint (juce::Graphics& g)
{
    using namespace metrics;
    if (! rowCounts.empty())
    {
        paintRows (g);
        return;
    }
    if (! labelArea.isEmpty())
    {
        g.setColour (inactive ? colour (Tok::TextDisabled) : colour (Tok::TextSecondary));
        labelPrepared.draw (g);
    }
    g.setColour (colour (Tok::BgWindow));
    g.fillRoundedRectangle (row, metrics::kRadiusControl);
    const int lit = litSegment();
    const auto acc = inactive ? accent().withAlpha (metrics::kInactiveAlpha) : accent();
    for (int i = 0; i < model.numSegments(); ++i)
    {
        const auto seg = segmentBounds (i).reduced (1.0f);
        const bool on = i == lit;
        if (on)
        {
            g.setColour (acc);
            g.fillRoundedRectangle (seg, metrics::kRadiusSmall);
        }
        if (painter)
            painter (g, seg, i, on);
        g.setColour (on ? colour (Tok::TextOnAccent) : textColour());
        (on ? captionBoldPrepared : captionPrepared)[static_cast<size_t> (i)].draw (g);
        if (i > 0 && ! on && i - 1 != lit)
        {
            g.setColour (colour (Tok::BgTrack));
            g.drawVerticalLine (static_cast<int> (seg.getX() - 1.0f), seg.getY() + 6.0f, seg.getBottom() - 6.0f);
        }
    }
    g.setColour (colour (Tok::BgTrack));
    g.drawRoundedRectangle (row.reduced (0.5f), metrics::kRadiusControl, 1.0f);
    if (markerAlpha > 0.0f)
        drawExternalMarker (g, segmentBounds (lit).reduced (2.0f), {}, markerAlpha, ctx.theme, false);
    if (hasKeyboardFocus (false))
        drawFocusRing (g, row, 4.0f);
}

void SegmentedSwitch::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showContextMenu();
        return;
    }
    const int i = ! rowCounts.empty() ? segmentAtInRows (e.position) : model.indexAt (e.position.x - row.getX(), row.getWidth());
    if (i >= 0 && row.expanded (0.0f, 4.0f).contains (e.position))
    {
        model.press (i);
        refresh();
    }
}

void SegmentedSwitch::mouseUp (const juce::MouseEvent&)
{
    model.release();
    refresh();
}

void SegmentedSwitch::mouseDoubleClick (const juce::MouseEvent&)
{
    // The second click of a double-click selects its segment like any click (mouseDown did);
    // reset to default is on the context menu.
}

void SegmentedSwitch::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    // As Slider: about 0.125 per notch, reversed scrolling honoured, fractions accumulate.
    const float d = (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    model.wheel (d * 8.0f, now());
    refresh();
}

bool SegmentedSwitch::keyPressed (const juce::KeyPress& k)
{
    // In rows, Up and Down move to the row above or below at the same column (what a grid of segments suggests);
    // at the top or bottom row they do nothing. Left and Right keep the linear order across the rows.
    const int code = k.getKeyCode();
    if (! rowCounts.empty() && (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey))
    {
        const int target = segmentAbove (litSegment(), code == juce::KeyPress::upKey ? -1 : 1);
        if (target >= 0 && target != litSegment())
        {
            model.press (target);
            model.release();
            refresh();
        }
        return true;
    }
    bool known = false;
    const auto key = keyFor (k.getKeyCode(), known);
    if (! known)
        return false;
    model.key (key, now());
    refresh();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> SegmentedSwitch::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group, juce::AccessibilityActions{},
                                                         juce::AccessibilityHandler::Interfaces { std::make_unique<ChoiceValue> (*this, handle) });
}

// ---- Toggle ----

Toggle::Toggle (UiContext& c, const juce::String& paramId, const juce::String& caption, int partIndex, Placement placement)
    : BoundComponent (c, paramId, caption, partIndex, "Toggle", placement), model (handle)
{
    setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
    refresh();
}

Toggle::~Toggle()
{
    model.cancel();
}

float Toggle::shownValue() const
{
    return model.isInGesture() ? handle.value() : BoundComponent::shownValue();
}

bool Toggle::isOn() const
{
    return model::stepIndex (drawnValue(), 2) == 1;
}

bool Toggle::showsMirroredValue (juce::String& why) const
{
    if (! BoundComponent::showsMirroredValue (why))
        return false;
    if (isOn() != (model::stepIndex (ctx.mirror.value (handle.getIndex()), 2) == 1))
    {
        why << getComponentID() << ": toggle state differs";
        return false;
    }
    return true;
}

void Toggle::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool on = isOn();
    g.setColour (on ? (inactive ? accent().withAlpha (metrics::kInactiveAlpha) : accent()) : colour (Tok::BgWindow));
    g.fillRoundedRectangle (r, metrics::kRadiusControl);
    g.setColour (colour (Tok::BgTrack));
    g.drawRoundedRectangle (r.reduced (0.5f), metrics::kRadiusControl, 1.0f);
    g.setColour (on ? colour (Tok::TextOnAccent) : textColour());
    (on ? labelBoldPrepared : labelPrepared).draw (g);
    if (markerAlpha > 0.0f)
        drawExternalMarker (g, r.reduced (2.0f), {}, markerAlpha, ctx.theme, false);
    if (hasKeyboardFocus (false))
        drawFocusRing (g, r, 4.0f);
}

void Toggle::mouseDown (const juce::MouseEvent& e)
{
    focusSurfaceOf (*this);
    if (e.mods.isPopupMenu())
    {
        showContextMenu();
        return;
    }
    model.press();
    refresh();
}

void Toggle::mouseUp (const juce::MouseEvent&)
{
    model.release();
    refresh();
}

void Toggle::resized()
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f).reduced (4.0f, 0.0f);
    labelPrepared.setLine (label, ctx.theme.fonts().text, area, juce::Justification::centred);
    labelBoldPrepared.setLine (label, ctx.theme.fonts().textBold, area, juce::Justification::centred);
}

void Toggle::valueChanged()
{
    repaint();
    if (auto* h = getAccessibilityHandler())
        h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
}

bool Toggle::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey)
    {
        model.press();
        model.release();
        refresh();
        return true;
    }
    bool known = false;
    const auto key = keyFor (code, known);
    if (! known)
        return false;
    model.key (key, now());
    refresh();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> Toggle::createAccessibilityHandler()
{
    juce::AccessibilityActions actions;
    juce::Component::SafePointer<Toggle> self (this);
    actions.addAction (juce::AccessibilityActionType::toggle, [self] {
        if (self != nullptr)
        {
            self->model.press();
            self->model.release();
            self->refresh();
        }
    });
    return std::make_unique<CheckableHandler> (*this, juce::AccessibilityRole::toggleButton, std::move (actions), [this] { return isOn(); },
                                               juce::AccessibilityHandler::Interfaces { std::make_unique<ChoiceValue> (*this, handle) });
}
} // namespace vs::ui
