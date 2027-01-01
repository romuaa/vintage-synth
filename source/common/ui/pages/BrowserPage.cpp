#include "common/ui/pages/BrowserPage.h"

#include "common/ui/ClickFocus.h"
#include "common/ui/models/SaveModel.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace vs::ui
{
namespace
{
using namespace metrics;

juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

constexpr int kStripX = 12, kStripY = 8, kStripW = 1224, kStripH = 68;
constexpr int kGridX = 12, kGridY = 88;
constexpr int kPanelX = 888, kPanelY = 88, kPanelW = 348, kPanelH = 578, kPanelGap = 10;
constexpr int kLineY = kPanelY + kPanelH + 8, kLineH = 30; // the Current program line: under the grid, full width
} // namespace

// =================================================================================================
// ProgramGrid
// =================================================================================================

ProgramGrid::ProgramGrid (const Theme& t) : theme (t)
{
    setSize (kWidth, kHeight);
    setWantsKeyboardFocus (true);
    setTitle ("Programs");
    setComponentID ("browser.grid");
}

std::unique_ptr<juce::AccessibilityHandler> ProgramGrid::createAccessibilityHandler()
{
    juce::AccessibilityActions actions;
    juce::Component::SafePointer<ProgramGrid> self (this);
    actions.addAction (juce::AccessibilityActionType::press, [self] {
        if (self != nullptr && self->onLoad)
            self->onLoad (self->selectedSlot);
    });
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::list, std::move (actions));
}

void ProgramGrid::setSelectionDescription (const juce::String& selected)
{
    const auto title = "Programs, selected " + selected;
    if (title == getTitle())
        return;
    setTitle (title);
    if (auto* h = getAccessibilityHandler())
        h->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
}

juce::Rectangle<int> ProgramGrid::cellBounds (int slot) const
{
    const int row = slot / 8, col = slot % 8;
    return { kLabelW + col * (kCellW + kGap), kHeaderH + row * (kCellH + kGap), kCellW, kCellH };
}

int ProgramGrid::slotAt (juce::Point<int> p) const
{
    for (int s = 0; s < numSlots(); ++s)
        if (cellBounds (s).contains (p))
            return s;
    return -1;
}

size_t ProgramGrid::cacheBytes() const noexcept
{
    size_t n = 0;
    for (const auto& c : cells)
        n += c.name.memoryBytes() + c.position.memoryBytes();
    for (const auto& l : columnLabels)
        n += l.memoryBytes();
    for (const auto& l : rowLabels)
        n += l.memoryBytes();
    return n;
}

void ProgramGrid::repaintCell (int slot)
{
    if (slot >= 0 && slot < numSlots())
        repaint (cellRepaintArea (slot));
}

void ProgramGrid::setSlots (const std::vector<model::SlotInfo>& infos, const std::vector<std::string>& positions,
                            const std::vector<juce::Colour>& stripes)
{
    ++rebuildCount;
    const bool same = cells.size() == infos.size();
    cells.resize (infos.size());
    const auto nameFont = theme.font (kText);
    const auto posFont = theme.font (kTextSmall);
    for (size_t i = 0; i < infos.size(); ++i)
    {
        auto& c = cells[i];
        if (! same)
            c.lit = true;
        const auto r = cellBounds (static_cast<int> (i)).toFloat();
        c.name.set (utf8 (infos[i].name), nameFont, { r.getX() + 10.0f, r.getY() + 7.0f, r.getWidth() - 16.0f, 36.0f }, juce::Justification::topLeft, 2);
        c.position.set (i < positions.size() ? utf8 (positions[i]) : juce::String(), posFont,
                        { r.getX() + 10.0f, r.getBottom() - 20.0f, r.getWidth() - 16.0f, 14.0f }, juce::Justification::centredRight, 1);
        c.empty = infos[i].empty;
        c.stripe = i < stripes.size() ? stripes[i] : colour (Tok::TextSecondary);
    }
    // Row letters and column numbers come from the position names ("A3": letter, then number).
    columnLabels.assign (8, {});
    rowLabels.assign (8, {});
    const auto labelFont = theme.font (kText, true);
    for (int k = 0; k < 8; ++k)
    {
        const auto col = static_cast<size_t> (k);
        const auto row = static_cast<size_t> (k * 8);
        const juce::String colName = col < positions.size() ? utf8 (positions[col]).substring (1) : juce::String (k + 1);
        const juce::String rowName = row < positions.size() ? utf8 (positions[row]).substring (0, 1) : juce::String();
        const auto cb = cellBounds (k);
        columnLabels[col].set (colName, labelFont, { static_cast<float> (cb.getX()), 0.0f, static_cast<float> (kCellW), static_cast<float> (kHeaderH) },
                               juce::Justification::centred);
        const auto rb = cellBounds (k * 8);
        rowLabels[col].set (rowName, labelFont, { 0.0f, static_cast<float> (rb.getY()), static_cast<float> (kLabelW), static_cast<float> (kCellH) },
                            juce::Justification::centred);
    }
    repaint(); // the whole bank changed
}

void ProgramGrid::setLit (const std::vector<bool>& lit)
{
    for (size_t i = 0; i < cells.size(); ++i)
    {
        const bool l = i < lit.size() ? lit[i] : true;
        if (cells[i].lit != l)
        {
            cells[i].lit = l;
            repaintCell (static_cast<int> (i));
        }
    }
}

void ProgramGrid::setState (int selectedSlot_, int currentSlot_, bool modified)
{
    const int oldSelected = selectedSlot, oldCurrent = currentSlot;
    const bool oldModified = modifiedDot;
    selectedSlot = selectedSlot_;
    currentSlot = currentSlot_;
    modifiedDot = modified;
    if (oldSelected != selectedSlot)
    {
        repaintCell (oldSelected);
        repaintCell (selectedSlot);
    }
    if (oldCurrent != currentSlot)
    {
        repaintCell (oldCurrent);
        repaintCell (currentSlot);
    }
    else if (oldModified != modified)
        repaintCell (currentSlot);
}

void ProgramGrid::select (int slot)
{
    slot = juce::jlimit (0, juce::jmax (0, numSlots() - 1), slot);
    if (slot != selectedSlot && onSelect)
        onSelect (slot);
}

void ProgramGrid::mouseDown (const juce::MouseEvent& e)
{
    const int s = slotAt (e.getPosition());
    if (s >= 0)
        select (s);
    grabKeyboardFocus();
}

void ProgramGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int s = slotAt (e.getPosition());
    if (s < 0)
        return;
    select (s);
    if (onLoad)
        onLoad (s);
}

bool ProgramGrid::keyPressed (const juce::KeyPress& k)
{
    using M = model::Move;
    const int code = k.getKeyCode();
    std::optional<M> move;
    if (code == juce::KeyPress::leftKey) move = M::Left;
    else if (code == juce::KeyPress::rightKey) move = M::Right;
    else if (code == juce::KeyPress::upKey) move = M::Up;
    else if (code == juce::KeyPress::downKey) move = M::Down;
    else if (code == juce::KeyPress::homeKey) move = k.getModifiers().isCommandDown() ? M::First : M::RowStart;
    else if (code == juce::KeyPress::endKey) move = k.getModifiers().isCommandDown() ? M::Last : M::RowEnd;
    if (move)
    {
        select (model::moveSelection (selectedSlot, *move, 8, 8));
        return true;
    }
    if (code == juce::KeyPress::returnKey)
    {
        if (onLoad)
            onLoad (selectedSlot);
        return true;
    }
    return false;
}

void ProgramGrid::paint (juce::Graphics& g)
{
    // Nothing is allocated here: the text is prepared, the shapes are drawn by the context.
    const auto clip = g.getClipBounds();
    g.setColour (colour (Tok::TextSecondary));
    for (const auto& a : columnLabels)
        a.draw (g);
    for (const auto& a : rowLabels)
        a.draw (g);
    for (size_t i = 0; i < cells.size(); ++i)
    {
        const int slot = static_cast<int> (i);
        if (! cellRepaintArea (slot).intersects (clip))
            continue;
        const auto& c = cells[i];
        const auto r = cellBounds (slot).toFloat();
        const float alpha = c.lit ? 1.0f : 0.3f;
        const bool isSelected = slot == selectedSlot, isCurrent = slot == currentSlot;
        g.setColour ((isSelected ? colour (Tok::BgTrack) : colour (Tok::BgPanel)).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, metrics::kRadiusControl);
        if (! c.empty)
        {
            g.setColour (c.stripe.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r.withWidth (5.0f), 2.0f);
        }
        g.setColour (colour (c.empty ? Tok::TextSecondary : Tok::TextPrimary).withMultipliedAlpha (alpha)); // an empty slot is dimmed
        c.name.draw (g);
        g.setColour (colour (Tok::TextSecondary).withMultipliedAlpha (alpha));
        c.position.draw (g);
        if (isCurrent)
        {
            g.setColour (colour (Tok::TextPrimary).withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (r.reduced (1.0f), metrics::kRadiusControl, 2.0f);
            if (modifiedDot)
            {
                g.setColour (colour (Tok::Warn));
                g.fillEllipse (r.getRight() - 16.0f, r.getY() + 6.0f, 8.0f, 8.0f);
            }
        }
    }
    if (hasKeyboardFocus (false) && selectedSlot >= 0 && selectedSlot < numSlots())
        drawFocusRing (g, cellBounds (selectedSlot).toFloat(), 4.0f);
}

// =================================================================================================
// ChipStrip
// =================================================================================================

ChipStrip::ChipStrip (const Theme& t) : theme (t)
{
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
    setTitle ("Categories");
    setComponentID ("browser.chips");
    setSize (766, 2 * kChipH + kGap);
}

void ChipStrip::setChips (std::vector<Chip> list, int activeIndex)
{
    chips = std::move (list);
    activeChip = juce::jlimit (0, numChips(), activeIndex);
    rebuildLayout();
    focusSlot = juce::jlimit (0, juce::jmax (0, static_cast<int> (layout.size()) - 1), focusSlot);
    repaint();
}

void ChipStrip::rebuildLayout()
{
    layout.clear();
    const int width = getWidth();
    const auto font = theme.font (kText, false);
    const int total = 1 + numChips();

    // Width of each chip: its text between a minimum and a maximum; text above the maximum is cut in the middle.
    struct Measured
    {
        int w;
        juce::String shown;
    };
    std::vector<Measured> measured;
    for (int i = 0; i < total; ++i)
    {
        if (i == 0)
        {
            measured.push_back ({ kAllW, "All" });
            continue;
        }
        const auto full = chips[static_cast<size_t> (i - 1)].label;
        const float room = static_cast<float> (kMaxW - kDot - 2 * kPad);
        juce::String shown = full;
        if (PreparedText::widthOf (full, font) > room)
        {
            const auto utf = full.toStdString();
            for (size_t n = static_cast<size_t> (full.length()); n > 1; --n)
            {
                shown = utf8 (model::middleEllipsis (utf, n));
                if (PreparedText::widthOf (shown, font) <= room)
                    break;
            }
        }
        const int w = juce::jlimit (kMinW, kMaxW, static_cast<int> (std::ceil (PreparedText::widthOf (shown, font))) + kDot + 2 * kPad);
        measured.push_back ({ w, shown });
    }

    struct Cursor
    {
        int x = 0, row = 0;
    };
    const auto tryPlace = [width] (Cursor& cur, int w, juce::Rectangle<int>& out) {
        if (cur.x + w > width)
        {
            if (cur.row == 1 || w > width)
                return false;
            cur.row = 1;
            cur.x = 0;
        }
        out = { cur.x, cur.row * (kChipH + kGap), w, kChipH };
        cur.x += w + kGap;
        return true;
    };

    Cursor all;
    juce::Rectangle<int> r;
    bool everythingFits = true;
    for (int i = 0; i < total && everythingFits; ++i)
        everythingFits = tryPlace (all, measured[static_cast<size_t> (i)].w, r);

    Cursor cur;
    for (int i = 0; i < total; ++i)
    {
        Cursor probe = cur;
        if (! tryPlace (probe, measured[static_cast<size_t> (i)].w, r))
            break;
        if (! everythingFits)
        {
            Cursor after = probe;
            juce::Rectangle<int> more;
            if (! tryPlace (after, kMoreW, more)) // keep room for "More..." after this chip
                break;
        }
        cur = probe;
        layout.push_back ({ r, i, {}, measured[static_cast<size_t> (i)].shown });
    }
    if (! everythingFits && tryPlace (cur, kMoreW, r))
        layout.push_back ({ r, -1, {}, "More..." });

    for (auto& s : layout)
    {
        auto text = s.bounds.toFloat().reduced (static_cast<float> (kPad), 0.0f);
        if (s.chip > 0)
            text.removeFromLeft (static_cast<float> (kDot));
        s.text.set (s.shown, font, text, s.chip == 0 ? juce::Justification::centred : juce::Justification::centredLeft, 1);
    }
}

juce::Rectangle<int> ChipStrip::chipBounds (int index) const
{
    for (const auto& s : layout)
        if (s.chip == index)
            return s.bounds;
    return {};
}

juce::Rectangle<int> ChipStrip::moreBounds() const
{
    return chipBounds (-1);
}

juce::String ChipStrip::shownLabel (int index) const
{
    for (const auto& s : layout)
        if (s.chip == index)
            return s.shown;
    return {};
}

int ChipStrip::chipAt (juce::Point<int> p) const
{
    for (const auto& s : layout)
        if (s.bounds.contains (p))
            return s.chip;
    return -2;
}

juce::String ChipStrip::activeLabel() const
{
    return activeChip == 0 ? juce::String ("All") : chips[static_cast<size_t> (activeChip - 1)].label;
}

std::unique_ptr<juce::AccessibilityHandler> ChipStrip::createAccessibilityHandler()
{
    struct Value final : juce::AccessibilityTextValueInterface
    {
        explicit Value (ChipStrip& s) : strip (s) {}
        bool isReadOnly() const override { return false; }
        juce::String getCurrentValueAsString() const override { return strip.activeLabel(); }
        void setValueAsString (const juce::String& text) override
        {
            if (text.equalsIgnoreCase ("All"))
                strip.choose (0);
            for (int i = 0; i < strip.numChips(); ++i)
                if (strip.chips[static_cast<size_t> (i)].label.equalsIgnoreCase (text.trim()))
                    strip.choose (i + 1);
        }
        ChipStrip& strip;
    };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group, juce::AccessibilityActions{},
                                                         juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
}

void ChipStrip::choose (int index)
{
    index = juce::jlimit (0, numChips(), index);
    if (index == activeChip)
        return;
    activeChip = index;
    if (auto* h = getAccessibilityHandler())
        h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
    repaint();
    if (onChoose)
        onChoose (index);
}

void ChipStrip::showMore()
{
    juce::PopupMenu menu;
    int lastShown = 0;
    for (const auto& s : layout)
        lastShown = juce::jmax (lastShown, s.chip);
    for (int i = lastShown + 1; i <= numChips(); ++i)
        menu.addItem (i + 1, chips[static_cast<size_t> (i - 1)].label, true, i == activeChip);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                        [safe = juce::Component::SafePointer<ChipStrip> (this)] (int result) {
                            if (safe != nullptr && result > 0)
                                safe->choose (result - 1);
                        });
}

void ChipStrip::setHoverLabel (const juce::String& label)
{
    getProperties().set (helpLabelProperty(), label);
}

void ChipStrip::mouseMove (const juce::MouseEvent& e)
{
    const int chip = chipAt (e.getPosition());
    if (chip > 0)
        setHoverLabel ("Category " + chips[static_cast<size_t> (chip - 1)].label); // the full name, also when the chip shows a cut one
    else if (chip == -1)
        setHoverLabel ("More categories");
    else
        setHoverLabel ("Category");
}

void ChipStrip::mouseExit (const juce::MouseEvent&)
{
    setHoverLabel ("Category");
}

void ChipStrip::mouseDown (const juce::MouseEvent& e)
{
    focusSurfaceOf (*this);
    const int chip = chipAt (e.getPosition());
    if (chip == -2)
        return;
    for (size_t i = 0; i < layout.size(); ++i)
        if (layout[i].chip == chip)
            focusSlot = static_cast<int> (i);
    if (chip < 0)
        showMore();
    else
        choose (chip);
}

bool ChipStrip::keyPressed (const juce::KeyPress& k)
{
    const int n = static_cast<int> (layout.size());
    if (n == 0)
        return false;
    if (k.isKeyCode (juce::KeyPress::leftKey) || k.isKeyCode (juce::KeyPress::rightKey))
    {
        focusSlot = juce::jlimit (0, n - 1, focusSlot + (k.isKeyCode (juce::KeyPress::rightKey) ? 1 : -1));
        repaint();
        return true;
    }
    if (k.isKeyCode (juce::KeyPress::returnKey) || k.isKeyCode (juce::KeyPress::spaceKey))
    {
        const int chip = layout[static_cast<size_t> (juce::jlimit (0, n - 1, focusSlot))].chip;
        if (chip < 0)
            showMore();
        else
            choose (chip);
        return true;
    }
    return false;
}

void ChipStrip::paint (juce::Graphics& g)
{
    // Nothing is allocated here. The active chip may be one of those in "More": then "More..." is lit.
    bool activeVisible = false;
    for (const auto& s : layout)
        activeVisible |= s.chip == activeChip;
    for (size_t i = 0; i < layout.size(); ++i)
    {
        const auto& s = layout[i];
        const auto r = s.bounds.toFloat();
        const bool more = s.chip < 0;
        const bool active = s.chip == activeChip || (more && ! activeVisible);
        g.setColour (active ? colour (Tok::BgTrack) : colour (Tok::BgWindow));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (active ? colour (Tok::TextPrimary) : colour (Tok::BgTrack));
        g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f);
        if (s.chip > 0)
        {
            g.setColour (chips[static_cast<size_t> (s.chip - 1)].colour);
            g.fillEllipse (r.getX() + static_cast<float> (kPad), r.getCentreY() - 4.0f, 8.0f, 8.0f);
        }
        g.setColour (colour (Tok::TextPrimary));
        s.text.draw (g);
        if (hasKeyboardFocus (false) && static_cast<int> (i) == focusSlot)
            drawFocusRing (g, r, r.getHeight() * 0.5f);
    }
}

// =================================================================================================
// Selected program info and the tone source switch
// =================================================================================================

class BrowserPage::SelectedInfo final : public juce::Component
{
public:
    explicit SelectedInfo (const Theme& t) : nameFont (t.font (kTextLarge, true)), fonts (t)
    {
        setInterceptsMouseClicks (false, false);
        setAccessible (false);
    }
    void setProgram (const juce::String& n, const juce::String& m, const juce::String& cat, juce::Colour c)
    {
        if (n == name && m == meta && cat == category && c == dot)
            return;
        name = n;
        meta = m;
        category = cat;
        dot = c;
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colour (Tok::TextPrimary));
        g.setFont (nameFont);
        drawFittedText (g, name, r.removeFromTop (32.0f), juce::Justification::centredLeft);
        g.setColour (colour (Tok::TextSecondary));
        g.setFont (fonts.text);
        drawFittedText (g, meta, r.removeFromTop (20.0f), juce::Justification::centredLeft);
        if (category.isEmpty())
            return; // an empty slot
        auto row = r.removeFromTop (22.0f);
        g.setColour (dot);
        g.fillEllipse (row.getX(), row.getCentreY() - 5.0f, 10.0f, 10.0f);
        g.setColour (colour (Tok::TextPrimary));
        drawFittedText (g, category, row.withTrimmedLeft (18.0f), juce::Justification::centredLeft);
    }
    const juce::String& shownName() const noexcept { return name; }

private:
    juce::Font nameFont; // fonts made once: paint() allocates nothing (9.5)
    PaintFonts fonts;
    juce::String name, meta, category;
    juce::Colour dot;
};

// The instrument's extra line (setExtraLine): a caption and up to two lines of text, display only.
class BrowserPage::ExtraLine final : public juce::Component
{
public:
    ExtraLine (const Theme& t, const juce::String& captionIn) : fonts (t), caption (captionIn)
    {
        setTitle (caption);
    }
    void setText (const juce::String& t)
    {
        if (t == text)
            return;
        text = t;
        // the name says what the line is and what it shows; the description stays the help text that setHelp stored
        setTitle (text.isEmpty() ? caption : caption + ": " + text);
        layoutText();
        repaint();
        // the text is in the name, so a screen reader is told that the name changed (the line has no value)
        if (auto* h = getAccessibilityHandler())
            h->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
    }
    const juce::String& getText() const noexcept { return text; }
    void resized() override { layoutText(); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (colour (Tok::BgWindow));
        g.fillRoundedRectangle (box, kRadiusControl);
        g.setColour (colour (Tok::TextSecondary));
        captionText.draw (g);
        g.setColour (colour (Tok::TextPrimary));
        valueText.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    void layoutText()
    {
        box = getLocalBounds().toFloat();
        const auto inner = box.reduced (8.0f, 3.0f);
        captionText.setLine (caption, fonts.small, inner.withHeight (14.0f), juce::Justification::centredLeft);
        valueText.set (text, fonts.smallBold, inner.withTrimmedTop (14.0f), juce::Justification::topLeft, 2);
    }

    PaintFonts fonts;
    juce::String caption, text;
    juce::Rectangle<float> box;
    PreparedText captionText, valueText;
};

// The "Current program" line (docs/architecture.md 6b.6): what is current and where it is kept. Display only; the
// program's position and name in bold. Its text is its accessibility name.
class BrowserPage::CurrentLine final : public juce::Component
{
public:
    explicit CurrentLine (const Theme& t) : fonts (t)
    {
        setTitle ("Current program");
        setComponentID ("browser.current");
    }
    void setParts (const model::LineParts& p)
    {
        const auto t = utf8 (p.text());
        if (t == text)
            return;
        parts = p;
        text = t;
        setTitle (text);
        layoutText();
        repaint();
        if (auto* h = getAccessibilityHandler())
            h->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
    }
    const juce::String& getText() const noexcept { return text; }
    void resized() override { layoutText(); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (colour (Tok::BgPanel));
        g.fillRoundedRectangle (r, kRadiusControl);
        g.setColour (colour (Tok::BgTrack));
        g.drawRoundedRectangle (r.reduced (0.5f), kRadiusControl, 1.0f);
        g.setColour (colour (Tok::TextSecondary));
        lead.draw (g);
        tail.draw (g);
        g.setColour (colour (Tok::TextPrimary));
        bold.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    void layoutText()
    {
        // Three runs side by side, measured once per change (never in paint).
        auto area = getLocalBounds().toFloat().reduced (12.0f, 0.0f);
        const auto run = [&area] (PreparedText& out, const std::string& s, const juce::Font& f) {
            const auto str = utf8 (s);
            const float w = juce::jmin (area.getWidth(), PreparedText::widthOf (str, f) + 1.0f);
            out.setLine (str, f, area.removeFromLeft (w), juce::Justification::centredLeft);
        };
        run (lead, parts.lead, fonts.text);
        run (bold, parts.bold, fonts.textBold);
        tail.setLine (utf8 (parts.tail), fonts.text, area, juce::Justification::centredLeft);
    }

    PaintFonts fonts;
    model::LineParts parts;
    juce::String text;
    PreparedText lead, bold, tail;
};

class BrowserPage::ToneSourceSwitch final : public juce::Component
{
public:
    explicit ToneSourceSwitch (const Theme& t) : fonts (t)
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
        setTitle ("Take its tone");
    }
    int selected() const noexcept { return index; }
    void set (int i, bool notify)
    {
        i = i == 1 ? 1 : 0;
        if (i == index)
            return;
        index = i;
        repaint();
        if (auto* h = getAccessibilityHandler())
            h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
        if (notify && onChange)
            onChange (index);
    }
    std::function<void (int)> onChange;
    void paint (juce::Graphics& g) override
    {
        const float w = static_cast<float> (getWidth()) * 0.5f;
        for (int i = 0; i < 2; ++i)
        {
            const auto r = juce::Rectangle<float> (static_cast<float> (i) * w, 0.0f, w, static_cast<float> (getHeight())).reduced (1.0f);
            const bool on = i == index;
            g.setColour (on ? accentFor (i) : colour (Tok::BgWindow));
            g.fillRoundedRectangle (r, metrics::kRadiusControl);
            g.setColour (colour (Tok::BgTrack));
            g.drawRoundedRectangle (r, metrics::kRadiusControl, 1.0f);
            g.setColour (on ? colour (Tok::TextOnAccent) : colour (Tok::TextPrimary));
            g.setFont (on ? fonts.textBold : fonts.text);
            drawFittedText (g, names[i], r, juce::Justification::centred);
        }
        if (hasKeyboardFocus (false))
            drawFocusRing (g, getLocalBounds().toFloat().reduced (1.0f), 4.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        focusSurfaceOf (*this);
        set (e.x * 2 >= getWidth() ? 1 : 0, true);
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.isKeyCode (juce::KeyPress::leftKey)) { set (0, true); return true; }
        if (k.isKeyCode (juce::KeyPress::rightKey)) { set (1, true); return true; }
        if (k.isKeyCode (juce::KeyPress::spaceKey)) { set (1 - index, true); return true; }
        return false;
    }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        struct Value final : juce::AccessibilityTextValueInterface
        {
            explicit Value (ToneSourceSwitch& s) : sw (s) {}
            bool isReadOnly() const override { return false; }
            juce::String getCurrentValueAsString() const override { return sw.names[sw.index]; }
            void setValueAsString (const juce::String& text) override { sw.set (text.containsIgnoreCase ("upper") ? 1 : 0, true); }
            ToneSourceSwitch& sw;
        };
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group, juce::AccessibilityActions{},
                                                             juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
    }

private:
    PaintFonts fonts;
    const juce::String names[2] { "Lower tone", "Upper tone" }; // made once: paint() allocates nothing (9.5)
    int index = 0;
};

// =================================================================================================
// BrowserPage
// =================================================================================================

juce::Colour BrowserPage::categoryColour (int index)
{
    return vs::ui::categoryColour (index);
}

BrowserPage::BrowserPage (UiContext& c, presets::PresetManager& manager)
    : ctx (c),
      presets (manager),
      actions (manager),
      grid (c.theme),
      chips (c.theme),
      panel (c.theme, "Selected program", -1),
      hearPanel (c.theme, "What you hear", -1) // the current program: Save and the rest do not act on the selected cell
{
    setTitle ("Browser");
    setComponentID ("browser");
    keyModeIndex = presets.getSchema().indexOf ("key.mode");

    info = std::make_unique<SelectedInfo> (c.theme);
    toneSwitch = std::make_unique<ToneSourceSwitch> (c.theme);
    currentLine = std::make_unique<CurrentLine> (c.theme);

    addAndMakeVisible (grid);
    addAndMakeVisible (chips);
    addAndMakeVisible (bank);
    addAndMakeVisible (search);
    addAndMakeVisible (panel);
    addAndMakeVisible (hearPanel);
    addAndMakeVisible (*currentLine);
    panel.addAndMakeVisible (*info);
    panel.addAndMakeVisible (*toneSwitch);
    for (auto* l : { &takeLabel, &upperNote, &scratchLabel, &bankNote })
    {
        l->setInterceptsMouseClicks (false, false);
        l->setColour (juce::Label::textColourId, colour (Tok::TextSecondary));
        l->setFont (c.theme.font (kTextSmall + 1.0f));
        (l == &takeLabel || l == &upperNote ? panel : hearPanel).addAndMakeVisible (*l);
    }
    takeLabel.setText ("Take only the sound of one part:", juce::dontSendNotification);
    scratchLabel.setText ("Start from scratch", juce::dontSendNotification);
    bankNote.setMinimumHorizontalScale (1.0f);
    bankNote.setJustificationType (juce::Justification::topLeft);
    for (auto* b : { &loadProgram, &toLower, &toUpper })
        panel.addAndMakeVisible (*b);
    for (auto* b : { &saveButton, &saveAs, &moreButton, &initButton })
        hearPanel.addAndMakeVisible (*b);

    search.setTextToShowWhenEmpty ("Search name...", colour (Tok::TextSecondary));
    search.setColour (juce::TextEditor::backgroundColourId, colour (Tok::BgWindow));
    search.setColour (juce::TextEditor::textColourId, colour (Tok::TextPrimary));
    search.setColour (juce::TextEditor::outlineColourId, colour (Tok::BgTrack));
    search.setColour (juce::TextEditor::focusedOutlineColourId, colour (Tok::Focus));
    search.setFont (c.theme.font (kText));
    search.setTitle ("Search programs");
    search.setEscapeAndReturnKeysConsumed (false);
    search.onTextChange = [this] { refreshLit(); };
    search.onEscapeKey = [this] { search.clear(); };

    // Callbacks run on the message thread while this page exists; the page owns every source of them.
    grid.onSelect = [this] (int slot) { selectSlot (slot); };
    grid.onLoad = [this] (int slot) {
        selectSlot (slot);
        loadSelected();
    };
    chips.onChoose = [this] (int) { refreshLit(); };
    toneSwitch->onChange = [this] (int tone) { setToneSource (tone); };
    bank.onClick = [this] { showBankMenu(); };
    loadProgram.onClick = [this] { loadSelected(); };
    toLower.onClick = [this] { loadToneInto (0); };
    toUpper.onClick = [this] { loadToneInto (1); };
    saveButton.onClick = [this] { actions.save (saveButton); }; // into its slot, else the Save window (R40)
    saveAs.onClick = [this] { actions.saveAs (saveAs); };
    initButton.onClick = [this] { actions.newBlankProgram(); };
    moreButton.onClick = [this] { actions.showMoreMenu (moreButton); };

    setHelp (grid, "ui.program_cell", "Program", c.help);
    setHelp (chips, "ui.category", "Category", c.help);
    setHelp (bank, "ui.bank", "Bank", c.help);
    setHelp (search, "ui.search", "Search", c.help);
    setHelp (loadProgram, "ui.load_program", "Load program", c.help);
    setHelp (*toneSwitch, "ui.tone_source", "Take its", c.help);
    setHelp (toLower, "ui.load_tone_lower", "Load tone > Lower", c.help);
    setHelp (toUpper, "ui.load_tone_upper", "Load tone > Upper", c.help);
    setHelp (saveButton, "ui.save", "Save", c.help);
    setHelp (saveAs, "ui.save_as", "Save as new", c.help);
    setHelp (moreButton, "ui.more", "More", c.help);
    setHelp (initButton, "ui.init", "New blank program", c.help);
    setHelp (*currentLine, "ui.current_program", "Current program", c.help);
    bank.setTitle ("Bank");
    saveButton.setTitle ("Save"); // stays while the button reads "Saved"
    initButton.setTitle ("New blank program"); // the accessible name follows the label (R23)

    // Keyboard order is the reading order: bank, search, chips, grid, the two panels on the right (their own
    // children follow by position). The page itself sits at the frame's page order.
    bank.setExplicitFocusOrder (1);
    search.setExplicitFocusOrder (2);
    chips.setExplicitFocusOrder (3);
    grid.setExplicitFocusOrder (4);
    panel.setExplicitFocusOrder (5);
    hearPanel.setExplicitFocusOrder (6);
    currentLine->setExplicitFocusOrder (7); // read after the panels; static text, not a Tab stop

    selected = presets.isDetached() ? 0 : presets.linkedIndex(); // the current sound's slot, not a queued host request (R31)
    presets.changes().addChangeListener (this);
    ctx.mirror.addIdleClient (this);
    setSize (1248, 712);
    mirrorIdle (0.0);
}

BrowserPage::~BrowserPage()
{
    presets.changes().removeChangeListener (this);
    ctx.mirror.removeIdleClient (this);
}

std::string BrowserPage::activeCategory() const
{
    const int a = chips.active();
    return a <= 0 || a > static_cast<int> (groups.size()) ? std::string() : groups[static_cast<size_t> (a - 1)].label;
}

void BrowserPage::setSearch (const juce::String& text)
{
    search.setText (text, false);
    refreshLit();
}

juce::String BrowserPage::bankText() const
{
    if (userUnreadable())
        return model::kUserUnreadableShort;
    switch (presets.bankStatus())
    {
        case presets::BankStatus::Factory: return "Factory";
        case presets::BankStatus::User: return presets.bankName();
        case presets::BankStatus::Pending: return presets.bankName() + " (loading)";
        case presets::BankStatus::Missing: return "bank not found: " + presets.bankName();
    }
    return {};
}

bool BrowserPage::userUnreadable() const
{
    if (presets.userBankState() != presets::UserBankState::Unreadable)
        return false;
    return presets.isUserBankShown() || (presets.bankStatus() == presets::BankStatus::Missing && presets.bankName() == presets::kUserBankName)
           || (chosenUser.has_value() && chosenUser->epoch == presets.programEpoch() && chosenUser->generation == presets.bankGeneration());
}

void BrowserPage::refreshBank()
{
    ++bankRefreshCount;
    // The active category survives a refresh by name; if it is gone the chips show All.
    const auto wanted = activeCategory();
    seenGeneration = presets.bankGeneration();
    shownUnreadable = userUnreadable();
    infos = shownUnreadable ? std::vector<model::SlotInfo>() : presets::slotInfos (presets); // R45: no cells
    groups = model::categoryGroups (infos);
    std::vector<juce::Colour> stripes (infos.size());
    for (size_t g = 0; g < groups.size(); ++g)
        for (int s : groups[g].slots)
            stripes[static_cast<size_t> (s)] = categoryColour (static_cast<int> (g));
    grid.setSlots (infos, presets::positionNames (presets), stripes);

    int active = 0;
    std::vector<ChipStrip::Chip> list;
    for (size_t g = 0; g < groups.size(); ++g)
    {
        list.push_back ({ utf8 (groups[g].label), categoryColour (static_cast<int> (g)) });
        if (! wanted.empty() && groups[g].label == wanted)
            active = static_cast<int> (g) + 1;
    }
    chips.setChips (std::move (list), active);
    bank.setButtonText (bankText());
    refreshLit();
}

void BrowserPage::refreshLit()
{
    std::vector<bool> lit (infos.size(), true);
    const int a = chips.active();
    const auto q = search.getText().toStdString();
    for (size_t i = 0; i < infos.size(); ++i)
    {
        bool ok = infos[i].empty ? search.getText().trim().isEmpty() : model::matchesSearch (infos[i].name, infos[i].category, q);
        if (ok && a > 0 && a <= static_cast<int> (groups.size()))
        {
            const auto& slots = groups[static_cast<size_t> (a - 1)].slots;
            ok = std::find (slots.begin(), slots.end(), static_cast<int> (i)) != slots.end();
        }
        lit[i] = ok;
    }
    grid.setLit (lit);
}

void BrowserPage::setExtraLine (const juce::String& caption, std::function<juce::String (int)> textForSlot, const juce::String& helpId)
{
    jassert (extraLine == nullptr); // set once
    if (extraLine != nullptr)
        return;
    extraTextFor = std::move (textForSlot);
    extraLine = std::make_unique<ExtraLine> (ctx.theme, caption);
    if (helpId.isNotEmpty())
        setHelp (*extraLine, helpId, caption, ctx.help);
    panel.addAndMakeVisible (*extraLine);
    resized();
    refreshState();
}

juce::Component* BrowserPage::getExtraLine() const noexcept
{
    return extraLine.get();
}

juce::String BrowserPage::extraLineText() const
{
    return extraLine != nullptr ? extraLine->getText() : juce::String();
}

void BrowserPage::refreshState()
{
    const bool detached = presets.isDetached();
    // The mark pairs the slot with the current program's modified flag: the slot of that program, never a host request still
    // queued (R31); it moves when the request is applied.
    grid.setState (selected, detached ? -1 : presets.linkedIndex(), presets.isModified());
    const bool empty = isShownEmpty (selected), noProgram = shownUnreadable || empty;
    const auto position = presets.positionName (selected);
    if (shownUnreadable)
    {
        info->setProgram (model::kUserUnreadableShort, {}, {}, {});
        grid.setSelectionDescription ("none: " + juce::String (model::kUserUnreadableShort));
    }
    else if (empty)
    {
        info->setProgram (model::kEmptySlot, position, {}, {});
        grid.setSelectionDescription (position + ", empty");
    }
    else
    {
        const auto meta = presets.slotMeta (selected);
        const auto group = model::groupOfSlot (groups, selected);
        const auto categoryName = meta.category.trim().isEmpty() ? juce::String (model::kUncategorised) : meta.category.trim();
        info->setProgram (meta.name, position + (meta.author.isNotEmpty() ? "   by " + meta.author : juce::String()), categoryName,
                          categoryColour (group < 0 ? 0 : group));
        grid.setSelectionDescription (position + " " + meta.name);
    }
    for (auto* b : { &loadProgram, &toLower, &toUpper })
        b->setEnabled (! shownUnreadable);

    // The selected program's Upper tone is not heard when its key mode is Whole.
    bool heard = true;
    if (keyModeIndex >= 0 && ! noProgram)
    {
        const float v = presets.slotValue (selected, keyModeIndex);
        heard = std::isnan (v) || v >= 0.5f; // Whole is value 0; no value counts as heard
    }
    upperHeard = heard;
    upperNote.setText (heard ? juce::String() : juce::String ("Upper tone: not heard in this program (Whole mode)."), juce::dontSendNotification);
    // The note says what the bank shown is and what Save does there; for a User bank that cannot be read, why.
    const auto status = presets.bankStatus();
    if (shownUnreadable)
        bankNote.setText (presets.userBankError(), juce::dontSendNotification);
    else if (presets.isUserBankShown())
        bankNote.setText (model::kUserNote, juce::dontSendNotification);
    else if (status == presets::BankStatus::User)
    {
        const auto file = presets.bankFile();
        const auto reference = file.getParentDirectory() == presets.getLocations().banks() ? file.getFileName() : juce::String(); // the file name, when it is in Banks/
        bankNote.setText (utf8 (model::bankFileNote (presets.bankName().toStdString(), reference.toStdString())), juce::dontSendNotification);
    }
    else
        bankNote.setText (model::kFactoryNote, juce::dontSendNotification);

    // The Current program line (R13): what is current and where it is kept.
    model::CurrentProgram now;
    const bool inUserBank = status == presets::BankStatus::User || status == presets::BankStatus::Pending;
    now.factory = ! inUserBank;
    now.user = presets.isUserBankShown() || (status == presets::BankStatus::Pending && presets.bankName() == presets::kUserBankName);
    now.linked = ! detached;
    now.modified = presets.isModified();
    now.name = presets.currentName().toStdString();
    now.position = presets.positionName (presets.linkedIndex()).toStdString(); // with now.name: the same program (R31)
    now.bankName = presets.bankName().toStdString();
    if (! now.linked && ! now.modified && programFileOrigin && presets.currentName() == programFileName)
        now.fromProgramFile = true;
    else if (now.linked || now.modified)
        programFileOrigin = false; // that program file's program is not the current one any more
    currentLine->setParts (model::currentProgramParts (now));
    if (extraLine != nullptr)
        extraLine->setText (extraTextFor && ! noProgram ? extraTextFor (selected) : juce::String());
}

juce::Component& BrowserPage::getCurrentLine() noexcept
{
    return *currentLine;
}

juce::String BrowserPage::currentLineText() const
{
    return currentLine->getText();
}

void BrowserPage::noteProgramFile()
{
    programFileOrigin = true;
    programFileName = presets.currentName();
    refreshState();
}

bool BrowserPage::infosStale() const
{
    return ! shownUnreadable && infos != presets::slotInfos (presets);
}

void BrowserPage::mirrorIdle (double)
{
    // The cells are rebuilt only when the bank shown changed (its generation) or a slot's name or
    // category did (a rename of the current program does not change the generation).
    const bool changed = dirty.exchange (false, std::memory_order_relaxed);
    const bool unreadable = userUnreadable();
    if (! unreadable && presets.userBankState() != presets::UserBankState::Unreadable)
        chosenUser.reset();
    if (presets.bankGeneration() != seenGeneration || unreadable != shownUnreadable || (infos.empty() && ! unreadable) || (changed && infosStale()))
        refreshBank();
    const bool detached = presets.isDetached();
    const int current = presets.linkedIndex(); // the applied program (R31): the selection follows once a host request is applied
    StateKey key;
    key.current = current;
    key.detached = detached;
    key.modified = presets.isModified();
    key.status = static_cast<int> (presets.bankStatus());
    key.userBank = presets.userBankGeneration();
    const bool first = seenCurrent == -1;
    if (current != seenCurrent || key.detached != seenState.detached)
    {
        // The current program changed (another program, a host change): the selection follows it.
        if (! detached)
            selected = current;
        seenCurrent = current;
    }
    if (changed || first || ! (key == seenState))
    {
        seenState = key;
        bank.setButtonText (bankText());
        refreshState();
    }
}

void BrowserPage::selectSlot (int slot)
{
    slot = juce::jlimit (0, juce::jmax (0, presets.bankSize() - 1), slot);
    if (slot == selected)
        return;
    selected = slot;
    refreshState();
}

void BrowserPage::showStored()
{
    chosenUser.reset();
    if (! presets.isDetached())
        selected = presets.linkedIndex();
    dirty.store (true, std::memory_order_relaxed);
    mirrorIdle (0.0); // at once: the bank shown, its cells and the selection
}

void BrowserPage::showSaved (bool saved)
{
    saveButton.setButtonText (saved ? model::kSaved : "Save");
}

void BrowserPage::visibilityChanged()
{
    if (isVisible())
        presets.refreshUserBank(); // R44: the page opens with what the files hold now
}

void BrowserPage::loadSelected()
{
    if (shownUnreadable)
        return; // there are no cells
    presets.selectProgram (selected);
}

void BrowserPage::setToneSource (int tone)
{
    source = tone == 1 ? 1 : 0;
    toneSwitch->set (source, false);
}

void BrowserPage::loadToneInto (int part)
{
    if (shownUnreadable)
        return;
    actions.report (presets.applyToneFromSlot (selected, source, part));
}

void BrowserPage::showBankMenu()
{
    presets.refreshUserBank(); // R44
    juce::PopupMenu menu;
    const auto status = presets.bankStatus();
    const bool unreadable = userUnreadable(), userCannotBeRead = presets.userBankState() == presets::UserBankState::Unreadable;
    menu.addItem (1, "Factory", true, status == presets::BankStatus::Factory && ! unreadable);
    menu.addItem (2, userCannotBeRead ? model::kUserUnreadableShort : presets::kUserBankName, true, unreadable || presets.isUserBankShown());
    if (status == presets::BankStatus::User && ! presets.isUserBankShown())
        menu.addItem (5, presets.bankName(), unreadable, ! unreadable); // the way back from a User bank that cannot be read
    menu.addSeparator();
    menu.addItem (3, model::kOpenBankItem);
    actions.runMenu (std::move (menu), bank, [safe = juce::Component::SafePointer<BrowserPage> (this)] (int result) {
        if (safe != nullptr && result > 0)
            safe->chooseBank (result);
    });
}

void BrowserPage::chooseBank (int choice)
{
    if (choice == 1)
    {
        chosenUser.reset();
        // Show the factory bank; load its first program only when nothing would be lost (a modified sound is kept,
        // and then nothing waiting for the poll is dropped). One manager call drops before the switch (R32).
        if (presets.bankStatus() == presets::BankStatus::Factory)
            dirty.store (true, std::memory_order_relaxed); // shown already (User was chosen and cannot be read)
        else if (presets.isModified())
            presets.setBank ({}, juce::File());
        else
            presets.showFactoryBankFirstProgram();
    }
    else if (choice == 2)
    {
        if (presets.isUserBankShown())
            return;
        if (presets.showUser().isNotEmpty())
            chosenUser = ChosenUser { presets.programEpoch(), presets.bankGeneration() }; // R45: shown as what it is
        else
            chosenUser.reset();
        dirty.store (true, std::memory_order_relaxed);
    }
    else if (choice == 3)
        actions.loadBankFile();
    else if (choice == 5)
    {
        chosenUser.reset(); // the bank file is still the bank shown: its cells again
        dirty.store (true, std::memory_order_relaxed);
    }
}

void BrowserPage::resized()
{
    chips.setBounds (kStripX + 12 + 190 + 12 + 220 + 12, kStripY + 6, 766, 2 * ChipStrip::kChipH + ChipStrip::kGap);
    bank.setBounds (kStripX + 12, kStripY + 18, 190, 32);
    search.setBounds (kStripX + 12 + 190 + 12, kStripY + 18, 220, 32);
    grid.setBounds (kGridX, kGridY, ProgramGrid::kWidth, ProgramGrid::kHeight);
    const bool extra = extraLine != nullptr; // an instrument's line: 46 px under the name
    const int selectedH = metrics::kHeader + 16 + (extra ? 286 : 240);
    panel.setBounds (kPanelX, kPanelY, kPanelW, selectedH);
    hearPanel.setBounds (kPanelX, kPanelY + selectedH + kPanelGap, kPanelW, kPanelH - selectedH - kPanelGap);

    auto b = panel.body();
    const int x = b.getX(), w = b.getWidth(), half = (w - 12) / 2;
    int y = b.getY();
    info->setBounds (x, y, w, 74);
    y += extra ? 78 : 82;
    if (extra)
    {
        extraLine->setBounds (x, y, w, 46);
        y += 50;
    }
    loadProgram.setBounds (x, y, w, 40);
    y += 50;
    takeLabel.setBounds (x, y, w, 18);
    y += 20;
    toneSwitch->setBounds (x, y, w, 30);
    y += 32;
    upperNote.setBounds (x, y, w, 16);
    y += 20;
    toLower.setBounds (x, y, half, 32);
    toUpper.setBounds (x + half + 12, y, half, 32);

    b = hearPanel.body();
    y = b.getY();
    saveButton.setBounds (x, y, half, 32);
    saveAs.setBounds (x + half + 12, y, half, 32);
    y += 40;
    moreButton.setBounds (x, y, w, 32);
    y += 42;
    scratchLabel.setBounds (x, y, w, 18);
    y += 20;
    initButton.setBounds (x, y, half, 32);
    y += 38;
    bankNote.setBounds (x, y, w, 32);
    currentLine->setBounds (kGridX, kLineY, kStripW, kLineH);
}

void BrowserPage::paint (juce::Graphics& g)
{
    g.setColour (colour (Tok::BgPanel));
    g.fillRoundedRectangle (juce::Rectangle<float> (static_cast<float> (kStripX), static_cast<float> (kStripY), static_cast<float> (kStripW),
                                                   static_cast<float> (kStripH)),
                            static_cast<float> (kRadius));
}
} // namespace vs::ui
