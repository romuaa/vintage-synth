#include "bside/ui/TableTextEditor.h"

#include "common/ui/ClickFocus.h"
#include "common/presets/PresetModel.h"
#include "common/ui/PreparedText.h"

#include <array>

namespace bs::ui
{
using vs::ui::accentFor;
using vs::ui::colour;
using vs::ui::Tok;
using namespace vs::ui::metrics;

namespace
{
constexpr int kToolbar = 28, kButtonW = 84, kGap = 6, kRowH = 18, kVisibleRows = 4, kSizeLineH = 18, kNewBarH = 32, kErrorBarH = 40;
constexpr float kCodeFont = 13.0f;
const juce::Colour kAppliedGreen { 0xff8fd18au };

juce::String fromUtf8 (const std::string& s) { return juce::String::fromUTF8 (s.data(), static_cast<int> (s.size())); }

/** "32 768", "1024": from five digits on in groups of three separated by a space, as the contract writes the limits. */
juce::String grouped (std::size_t n)
{
    auto digits = juce::String (static_cast<juce::int64> (n));
    if (n < 10000)
        return digits;
    juce::String out;
    const int len = digits.length();
    for (int i = 0; i < len; ++i)
    {
        if (i > 0 && (len - i) % 3 == 0)
            out << " ";
        out << digits.substring (i, i + 1);
    }
    return out;
}

juce::String partName (int part) { return part == 0 ? "Lower" : "Upper"; }
} // namespace

// ---- StatusChip: the state pill and the note beside it (display only) ------------------------------------------------------

class TableTextEditor::StatusChip final : public juce::Component
{
public:
    explicit StatusChip (const vs::ui::Theme& theme) : font (theme.font (kText, true)), noteFont (theme.font (kText))
    {
        setInterceptsMouseClicks (false, false);
        setComponentID ("table.text.status");
    }
    void setState (const juce::String& chipText, juce::Colour chipColour, const juce::String& noteText)
    {
        if (chipText == text && noteText == note && chipColour == tint && prepared)
            return;
        text = chipText;
        note = noteText;
        tint = chipColour;
        setTitle (note.isEmpty() ? text : text + ". " + note);
        layout();
        repaint();
    }
    const juce::String& getText() const noexcept { return text; }
    void resized() override { layout(); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (tint.withAlpha (0.14f));
        g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
        g.setColour (tint);
        g.drawRoundedRectangle (pill, pill.getHeight() * 0.5f, 1.5f);
        chipLine.draw (g);
        g.setColour (colour (Tok::TextSecondary));
        noteLine.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    void layout()
    {
        prepared = true;
        const float w = vs::ui::PreparedText::widthOf (text, font) + 24.0f;
        pill = juce::Rectangle<float> (1.0f, 1.0f, juce::jmin (w, static_cast<float> (getWidth()) - 2.0f), static_cast<float> (getHeight()) - 2.0f);
        chipLine.setLine (text, font, pill, juce::Justification::centred);
        const auto noteArea = juce::Rectangle<float> (pill.getRight() + 14.0f, 0.0f, juce::jmax (0.0f, static_cast<float> (getWidth()) - pill.getRight() - 14.0f),
                                                      static_cast<float> (getHeight()));
        noteLine.setLine (note, noteFont, noteArea, juce::Justification::centredLeft);
    }

    juce::Font font, noteFont;
    juce::String text, note;
    juce::Colour tint { kAppliedGreen };
    juce::Rectangle<float> pill;
    vs::ui::PreparedText chipLine, noteLine;
    bool prepared = false;
};

// ---- NoticeBar: the new-table bar (with its two buttons) or the red session-error bar ---------------------------------------

class TableTextEditor::NoticeBar final : public juce::Component
{
public:
    NoticeBar (const vs::ui::Theme& theme, juce::TextButton& showButton, juce::TextButton& keepButton)
        : font (theme.font (kText)), show (showButton), keep (keepButton)
    {
        setInterceptsMouseClicks (false, true);
        setComponentID ("table.text.bar");
        addChildComponent (show);
        addChildComponent (keep);
    }
    /** kind 0: none, 1: new table, 2: session error. */
    void setNotice (int noticeKind, const juce::String& message)
    {
        if (noticeKind == kind && message == text)
            return;
        kind = noticeKind;
        text = message;
        setTitle (text);
        show.setVisible (kind == 1);
        keep.setVisible (kind == 1);
        resized();
        repaint();
    }
    int getKind() const noexcept { return kind; }
    const juce::String& getText() const noexcept { return text; }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 0);
        if (kind == 1)
        {
            keep.setBounds (r.removeFromRight (120).withSizeKeepingCentre (120, 24));
            r.removeFromRight (kGap);
            show.setBounds (r.removeFromRight (150).withSizeKeepingCentre (150, 24));
            r.removeFromRight (kGap);
        }
        textArea = r.toFloat().reduced (6.0f, 2.0f);
        prepared.set (text, font, textArea, juce::Justification::centredLeft, kind == 2 ? 2 : 1);
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const auto c = kind == 2 ? colour (Tok::Warn) : accentFor (part);
        g.setColour (c.withAlpha (0.16f));
        g.fillRoundedRectangle (r, kRadiusControl);
        g.setColour (c);
        g.drawRoundedRectangle (r, kRadiusControl, 1.0f);
        g.setColour (colour (Tok::TextPrimary));
        prepared.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
    }
    int part = 0;

private:
    juce::Font font;
    juce::TextButton& show;
    juce::TextButton& keep;
    int kind = 0;
    juce::String text;
    juce::Rectangle<float> textArea;
    vs::ui::PreparedText prepared;
};

// ---- MistakeList: the messages under the text; a click or Return jumps there ------------------------------------------------

class TableTextEditor::MistakeList final : public juce::Component
{
public:
    /** One visible row as an accessible item: its message as the name, and, when the row has a place in the text, the press
        action that jumps there. No mouse and no focus of its own (the list takes both; the keys move its selection). */
    class RowItem final : public juce::Component
    {
    public:
        RowItem (MistakeList& l) : list (l)
        {
            setInterceptsMouseClicks (false, false);
            setWantsKeyboardFocus (false);
        }
        void setRow (int newRow, const juce::String& text, bool canJump)
        {
            if (newRow == row && text == getTitle() && canJump == jumpable)
                return;
            row = newRow;
            const bool roleChanges = canJump != jumpable;
            jumpable = canJump;
            setTitle (text);
            if (roleChanges)
            {
                // the role follows jumpable: only then is a new handler needed (a new handler loses a screen reader's focus)
                ++handlerResets;
                invalidateAccessibilityHandler();
            }
            else if (auto* h = getAccessibilityHandler())
                h->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged); // the message is the item's name
        }
        int getRow() const noexcept { return row; }
        /** How often the handler was replaced (tests: only when the role changes). */
        int accessibilityHandlerResets() const noexcept { return handlerResets; }
        bool canJump() const noexcept { return jumpable; }
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            if (! jumpable)
                return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
            return std::make_unique<juce::AccessibilityHandler> (
                *this, juce::AccessibilityRole::button,
                juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [this] { list.owner.jumpTo (row); }));
        }

    private:
        MistakeList& list;
        int row = -1;
        bool jumpable = false;
        int handlerResets = 0;
    };

    MistakeList (const vs::ui::Theme& theme, TableTextEditor& ownerEditor) : font (theme.font (kText)), owner (ownerEditor)
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
        setComponentID ("table.text.mistakes");
        setTitle (partName (owner.getPart()) + " table text: mistakes");
        for (auto& item : items)
        {
            item = std::make_unique<RowItem> (*this);
            addChildComponent (*item);
        }
    }
    /** The accessible item of visible row `i` (tests). */
    RowItem& getItem (int i) noexcept { return *items[static_cast<size_t> (i)]; }
    int visibleItemCount() const noexcept { return shownRows; }
    /** The rows: the stored messages, then "and N more" when there were more. `jumpable` rows have a place in the text. */
    void setRows (std::vector<juce::String> newRows, int jumpableRows)
    {
        if (newRows == rows && jumpableRows == jumpable)
            return; // typing changes nothing here until the next check: the scroll, the selection and screen readers stay put
        ++rebuilds;
        rows = std::move (newRows);
        jumpable = jumpableRows;
        selected = juce::jlimit (0, juce::jmax (0, static_cast<int> (rows.size()) - 1), selected);
        first = 0;
        layout();
        if (auto* h = getAccessibilityHandler())
            h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
    }
    int rowCount() const noexcept { return static_cast<int> (rows.size()); }
    juce::String rowText (int i) const { return i >= 0 && i < rowCount() ? rows[static_cast<size_t> (i)] : juce::String(); }
    int getSelected() const noexcept { return selected; }
    /** How often the rows were rebuilt (and announced as a changed value). */
    int rebuildCount() const noexcept { return rebuilds; }
    void resized() override { layout(); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (colour (Tok::Warn).withAlpha (0.08f));
        g.fillRoundedRectangle (r, kRadiusControl);
        g.setColour (colour (Tok::Warn));
        g.drawRoundedRectangle (r, kRadiusControl, 1.0f);
        if (hasKeyboardFocus (false) && selected >= first && selected < first + shownRows)
        {
            g.setColour (colour (Tok::BgTrack));
            g.fillRect (rowBounds (selected - first));
        }
        for (int i = 0; i < shownRows; ++i)
        {
            g.setColour (colour (Tok::Warn));
            marks[static_cast<size_t> (i)].draw (g);
            g.setColour (colour (Tok::TextPrimary));
            texts[static_cast<size_t> (i)].draw (g);
        }
        if (hasKeyboardFocus (false))
            vs::ui::drawFocusRing (g, getLocalBounds().toFloat().reduced (2.0f), kRadiusControl);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        vs::ui::focusSurfaceOf (*this); // a row with a place in the text then gives the focus to the text (jumpTo)
        const int row = first + (e.y - 4) / kRowH;
        if (row >= 0 && row < rowCount())
        {
            selected = row;
            repaint();
            owner.jumpTo (row);
        }
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        scrollTo (first + (w.deltaY < 0.0f ? 1 : -1));
    }
    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key.isKeyCode (juce::KeyPress::downKey))
            return select (selected + 1);
        if (key.isKeyCode (juce::KeyPress::upKey))
            return select (selected - 1);
        if (key.isKeyCode (juce::KeyPress::returnKey) || key.isKeyCode (juce::KeyPress::spaceKey))
        {
            owner.jumpTo (selected);
            return true;
        }
        return false;
    }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        class Value final : public juce::AccessibilityTextValueInterface
        {
        public:
            explicit Value (MistakeList& l) : list (l) {}
            bool isReadOnly() const override { return true; }
            juce::String getCurrentValueAsString() const override { return list.rowText (list.selected); }
            void setValueAsString (const juce::String&) override {}

        private:
            MistakeList& list;
        };
        return std::make_unique<juce::AccessibilityHandler> (
            *this, juce::AccessibilityRole::list,
            juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [this] { owner.jumpTo (selected); }),
            juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
    }

private:
    juce::Rectangle<int> rowBounds (int visibleRow) const { return { 4, 4 + visibleRow * kRowH, getWidth() - 8, kRowH }; }
    bool select (int row)
    {
        if (rowCount() == 0)
            return false;
        selected = juce::jlimit (0, rowCount() - 1, row);
        if (selected < first)
            scrollTo (selected);
        else if (selected >= first + kVisibleRows)
            scrollTo (selected - kVisibleRows + 1);
        if (auto* h = getAccessibilityHandler())
            h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
        repaint();
        return true;
    }
    void scrollTo (int newFirst)
    {
        const int top = juce::jlimit (0, juce::jmax (0, rowCount() - kVisibleRows), newFirst);
        if (top == first)
            return;
        first = top;
        layout();
        repaint();
    }
    void layout()
    {
        shownRows = juce::jmin (kVisibleRows, rowCount() - first);
        for (int i = 0; i < kVisibleRows; ++i)
        {
            auto& mark = marks[static_cast<size_t> (i)];
            auto& line = texts[static_cast<size_t> (i)];
            auto& item = *items[static_cast<size_t> (i)];
            if (i >= shownRows)
            {
                mark.clear();
                line.clear();
                item.setVisible (false);
                continue;
            }
            const int row = first + i;
            const auto r = rowBounds (i).toFloat();
            item.setBounds (rowBounds (i));
            item.setRow (row, rows[static_cast<size_t> (row)], row < jumpable);
            item.setVisible (true);
            mark.setLine (row < jumpable ? "x" : "", font, r.withWidth (16.0f).translated (6.0f, 0.0f), juce::Justification::centredLeft);
            line.setLine (rows[static_cast<size_t> (row)], font, r.withTrimmedLeft (24.0f), juce::Justification::centredLeft);
        }
    }

    juce::Font font;
    TableTextEditor& owner;
    std::vector<juce::String> rows;
    int jumpable = 0, selected = 0, first = 0, shownRows = 0, rebuilds = 0;
    std::array<vs::ui::PreparedText, kVisibleRows> marks, texts;
    std::array<std::unique_ptr<RowItem>, kVisibleRows> items;
};

// ---- SizeLine: "L lines, B bytes (at most 1024 lines and 32 768 bytes)" ------------------------------------------------------

class TableTextEditor::SizeLine final : public juce::Component
{
public:
    explicit SizeLine (const vs::ui::Theme& theme) : font (theme.font (kTextSmall + 1.0f))
    {
        setInterceptsMouseClicks (false, false);
        setComponentID ("table.text.size");
    }
    void setText (const juce::String& t, bool over)
    {
        if (t == text && over == overLimit && prepared.isPrepared())
            return;
        text = t;
        overLimit = over;
        setTitle (t);
        resized();
        repaint();
    }
    const juce::String& getText() const noexcept { return text; }
    void resized() override { prepared.setLine (text, font, getLocalBounds().toFloat(), juce::Justification::centredLeft); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (overLimit ? colour (Tok::Warn) : colour (Tok::TextSecondary));
        prepared.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    juce::Font font;
    juce::String text;
    bool overLimit = false;
    vs::ui::PreparedText prepared;
};

// ---- MarkOverlay: the mistake marks over the code component (never takes the mouse) -----------------------------------------

class TableTextEditor::MarkOverlay final : public juce::Component
{
public:
    static constexpr int kMaxMarks = model::TableDraftModel::kMaxShown;

    MarkOverlay()
    {
        setInterceptsMouseClicks (false, false);
        setAccessible (false);
        setComponentID ("table.text.marks");
    }
    /** Lays the marks out for the code component's current scroll position (outside paint: allocates). */
    void update (juce::CodeEditorComponent& editor, juce::CodeDocument& doc, const std::vector<model::Mistake>& mistakes)
    {
        count = 0;
        const int lineH = editor.getLineHeight();
        const int firstLine = editor.getFirstLineOnScreen();
        const int lastLine = firstLine + editor.getNumLinesOnScreen();
        const auto numberFont = editor.getFont().withHeight (juce::jmin (13.0f, static_cast<float> (lineH) * 0.8f));
        for (const auto& m : mistakes)
        {
            if (m.line <= 0 || count >= kMaxMarks)
                continue;
            const int line = m.line - 1;
            if (line < firstLine || line > lastLine || line >= doc.getNumLines())
                continue;
            auto& mark = marks[static_cast<size_t> (count++)];
            const int y = (line - firstLine) * lineH;
            mark.band = { gutter, y, getWidth() - gutter, lineH };
            mark.gutter = { 0, y, gutter, lineH };
            const juce::CodeDocument::Position from (doc, line, m.column - 1), to (doc, line, m.endColumn - 1);
            const auto a = editor.getCharacterBounds (from);
            const auto b = editor.getCharacterBounds (to);
            // scrolled sideways: the part left of the text area is not drawn, and a token entirely to the left has no underline
            const int x0 = juce::jmax (gutter, a.getX());
            const int x1 = juce::jmax (a.getX() + 4, b.getX());
            mark.underline = x1 > x0 ? juce::Rectangle<int> (x0, y + lineH - 3, x1 - x0, 2) : juce::Rectangle<int>();
            mark.number.setLine (juce::String (m.line), numberFont, mark.gutter.toFloat().withTrimmedRight (2.0f), juce::Justification::centredRight);
        }
        repaint();
    }
    /** The hint shown over an empty text (no table). Laid out here, drawn by paint. */
    void setEmptyHint (bool show, const juce::Font& f)
    {
        if (show == hintShown && hint.isPrepared() && getWidth() == hintWidth)
            return;
        hintShown = show;
        hintWidth = getWidth();
        hint.setLine (show ? juce::String ("No table: this part follows its controls. Type a table here, or load a sound that has one.") : juce::String(), f,
                      juce::Rectangle<float> (static_cast<float> (gutter) + 6.0f, 4.0f, juce::jmax (0.0f, static_cast<float> (getWidth() - gutter) - 12.0f), 18.0f),
                      juce::Justification::centredLeft);
        repaint();
    }
    int getCount() const noexcept { return count; }
    bool isHintShown() const noexcept { return hintShown; }
    /** The width of the code component's line-number gutter (where its text starts when not scrolled sideways). */
    int gutter = 35;
    juce::Rectangle<int> underline (int i) const { return i >= 0 && i < count ? marks[static_cast<size_t> (i)].underline : juce::Rectangle<int>(); }
    juce::Colour gutterColour;

    void paint (juce::Graphics& g) override
    {
        g.setColour (colour (Tok::TextDisabled));
        hint.draw (g);
        for (int i = 0; i < count; ++i)
        {
            const auto& m = marks[static_cast<size_t> (i)];
            g.setColour (colour (Tok::Warn).withAlpha (0.13f));
            g.fillRect (m.band);
            g.setColour (gutterColour);
            g.fillRect (m.gutter);
            g.setColour (colour (Tok::Warn));
            m.number.draw (g);
            if (! m.underline.isEmpty())
                g.fillRect (m.underline);
        }
    }

private:
    struct Mark
    {
        juce::Rectangle<int> band, gutter, underline;
        vs::ui::PreparedText number;
    };
    std::array<Mark, kMaxMarks> marks;
    int count = 0;
    vs::ui::PreparedText hint;
    bool hintShown = false;
    int hintWidth = -1;
};

// ---- TableTextEditor -------------------------------------------------------------------------------------------------------

TableTextEditor::TableTextEditor (vs::ui::UiContext& c, int part, PageServices& services)
    : ctx (c), partIndex (part), svc (services), tokeniser (accentFor (part)), code (document, &tokeniser)
{
    const auto& instrument = svc.presets.getSchema().instrument();
    model = std::make_unique<model::TableDraftModel> (
        svc.drafts.of (part),
        [&instrument] (const std::vector<std::string>& lines) { return vs::presets::validateTableLines (instrument, lines).toStdString(); },
        instrument.maxTableLines, instrument.maxTableBytes);

    setComponentID (juce::String ("table.text.") + (part == 0 ? "lower" : "upper"));
    setTitle (partName (part) + " table text");

    // the code component: LF line ends, the platform's monospaced face, our colours; JUCE's widget otherwise unchanged
    document.setNewLineCharacters ("\n");
    code.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), kCodeFont, juce::Font::plain)));
    code.setTabSize (4, true);
    code.setScrollbarThickness (10);
    code.setColour (juce::CodeEditorComponent::backgroundColourId, colour (Tok::BgWindow));
    code.setColour (juce::CodeEditorComponent::defaultTextColourId, colour (Tok::TextPrimary));
    code.setColour (juce::CodeEditorComponent::lineNumberBackgroundId, colour (Tok::BgPanel));
    code.setColour (juce::CodeEditorComponent::lineNumberTextId, colour (Tok::TextDisabled));
    code.setColour (juce::CodeEditorComponent::highlightColourId, accentFor (part).withAlpha (0.35f));
    code.setColour (juce::CaretComponent::caretColourId, colour (Tok::TextPrimary));
    code.setColourScheme (tokeniser.getDefaultColourScheme());
    code.setComponentID (juce::String ("table.text.code.") + (part == 0 ? "lower" : "upper"));
    code.setTitle (partName (part) + " table text");
    vs::ui::setHelp (code, "ui.table_text", "Table text", ctx.help);
    // JUCE's line-number gutter would take clicks without a role or a name: the clicks go to the code component instead
    // (which puts the caret on that line). The caret already takes none; the scroll bars are JUCE's (mouse only).
    for (auto* child : code.getChildren())
        if (dynamic_cast<juce::ScrollBar*> (child) == nullptr)
            child->setInterceptsMouseClicks (false, false);
    code.addKeyListener (this);
    document.addListener (this);
    addAndMakeVisible (code);

    overlay = std::make_unique<MarkOverlay>();
    overlay->gutterColour = colour (Tok::BgPanel);
    overlay->gutter = code.getCharacterBounds ({ document, 0, 0 }).getX(); // where the text starts, not scrolled sideways yet
    addAndMakeVisible (*overlay);

    chip = std::make_unique<StatusChip> (ctx.theme);
    addAndMakeVisible (*chip);

    for (auto* b : { &apply, &revertButton, &clear })
        addAndMakeVisible (*b);
    apply.setTitle ("Apply the " + partName (part) + " table text");
    revertButton.setTitle ("Revert the " + partName (part) + " table text");
    clear.setTitle ("Clear the " + partName (part) + " table text");
    showNew.setTitle ("Show the new " + partName (part) + " table");
    keep.setTitle ("Keep my edits of the " + partName (part) + " table text");
    apply.setComponentID ("table.text.apply");
    revertButton.setComponentID ("table.text.revert");
    clear.setComponentID ("table.text.clear");
    showNew.setComponentID ("table.text.show_new");
    keep.setComponentID ("table.text.keep");
    vs::ui::setHelp (apply, "ui.table_apply", "Apply", ctx.help);
    vs::ui::setHelp (revertButton, "ui.table_revert", "Revert", ctx.help);
    vs::ui::setHelp (clear, "ui.table_clear", "Clear", ctx.help);
    apply.onClick = [this] { applyNow(); };
    revertButton.onClick = [this] { revert(); };
    clear.onClick = [this] { clearText(); };
    showNew.onClick = [this] { showNewTable(); };
    keep.onClick = [this] { keepMyEdits(); };

    bar = std::make_unique<NoticeBar> (ctx.theme, showNew, keep);
    bar->part = part;
    addChildComponent (*bar);

    list = std::make_unique<MistakeList> (ctx.theme, *this);
    vs::ui::setHelp (*list, "ui.table_errors", "Mistakes", ctx.help);
    addChildComponent (*list);

    sizeLine = std::make_unique<SizeLine> (ctx.theme);
    addAndMakeVisible (*sizeLine);

    vs::ui::setHelp (*this, "ui.table_text", "Table text", ctx.help);

    // the editor opens: the draft if there is one, else the applied table (9.9.6, first row)
    loadLines (model->open (appliedNow()));
    refreshViews();
    ctx.mirror.addIdleClient (this);
}

TableTextEditor::~TableTextEditor()
{
    ctx.mirror.removeIdleClient (this);
    code.removeKeyListener (this);
    document.removeListener (this);
}

model::AppliedTable TableTextEditor::appliedNow() const
{
    model::AppliedTable a;
    a.lines = svc.presets.currentTable (partIndex, a.generation);
    a.error = svc.presets.tableError (partIndex).toStdString();
    return a;
}

void TableTextEditor::loadLines (const std::vector<std::string>& lines)
{
    const juce::ScopedValueSetter<bool> guard (loading, true);
    code.loadContent (fromUtf8 (vs::presets::joinTableLines (lines))); // replaces the text, clears the undo history, caret at the start
}

void TableTextEditor::replaceAsEdit (const std::vector<std::string>& lines)
{
    document.newTransaction();
    document.replaceAllContent (fromUtf8 (vs::presets::joinTableLines (lines)));
    document.newTransaction();
}

void TableTextEditor::codeDocumentTextInserted (const juce::String&, int) { textEdited(); }
void TableTextEditor::codeDocumentTextDeleted (int, int) { textEdited(); }

void TableTextEditor::textEdited()
{
    if (loading)
        return;
    model->textChanged (document.getAllContent().toStdString());
    refreshViews();
}

void TableTextEditor::poll (double nowMs)
{
    // a new table from outside (program, tone, Init, session restore, a host program change): one atomic load per tick
    if (svc.presets.tableGeneration (partIndex) != model->appliedGeneration())
    {
        const auto arrival = model->tableArrived (appliedNow());
        if (arrival == model::TableDraftModel::Arrival::replaceText)
            loadLines (model->lines());
        refreshViews();
    }
    if (model->idle (nowMs))
    {
        refreshViews();
        if (model->totalMistakes() != announcedMistakes)
            announce(); // a check that changed the number of mistakes
    }
    // the marks follow the text when it scrolls
    if (overlay->getCount() > 0 || ! model->mistakes().empty())
    {
        const auto key = juce::Point<int> (code.getFirstLineOnScreen(), code.getCharacterBounds ({ document, 0, 0 }).getX());
        if (key != overlayKey)
        {
            overlayKey = key;
            overlay->update (code, document, model->mistakes());
        }
    }
    if (getWantsKeyboardFocus() && ! hasKeyboardFocus (false))
        setWantsKeyboardFocus (false); // Esc's focus stop lasts only while it has the focus
}

void TableTextEditor::refreshViews()
{
    const auto status = model->status();
    const int total = model->totalMistakes();
    switch (status)
    {
        case model::DraftStatus::applied: chip->setState ("Applied: this is what you hear", kAppliedGreen, {}); break;
        case model::DraftStatus::edited: chip->setState ("Edited, not applied", accentFor (partIndex), "You still hear the last applied table."); break;
        case model::DraftStatus::mistakes:
            chip->setState ("Not applied: " + juce::String (total) + (total == 1 ? " mistake" : " mistakes"), colour (Tok::Warn),
                            "You still hear the last applied table.");
            break;
    }
    apply.setEnabled (model->canApply());
    revertButton.setEnabled (model->edited());
    clear.setEnabled (model->lineCount() > 0);

    const auto barKind = model->bar();
    if (barKind == model::DraftBar::sessionError)
    {
        auto message = fromUtf8 (model->sessionError()).trimEnd();
        if (message.startsWith ("The session's ") && message.contains (": "))
            message = message.fromFirstOccurrenceOf (": ", false, false); // the bar says which table already
        if (message.endsWithChar ('.'))
            message = message.dropLastCharacters (1);
        bar->setNotice (2, "The table saved in this session could not be read: " + message + ". This part plays without a table.");
    }
    else if (barKind == model::DraftBar::newTable)
        bar->setNotice (1, "This part got a new table.");
    else
        bar->setNotice (0, {});

    std::vector<juce::String> rows;
    int jumpable = 0;
    for (const auto& m : model->mistakes())
    {
        rows.push_back (fromUtf8 (m.text()));
        if (m.line > 0)
            ++jumpable;
    }
    if (total > static_cast<int> (model->mistakes().size()))
        rows.push_back ("and " + juce::String (total - static_cast<int> (model->mistakes().size())) + " more");
    const int rowCount = static_cast<int> (rows.size());
    list->setRows (std::move (rows), jumpable);

    const int lines = model->lineCount();
    sizeLine->setText (grouped (static_cast<std::size_t> (lines)) + (lines == 1 ? " line, " : " lines, ") + grouped (model->byteCount())
                           + (model->byteCount() == 1 ? " byte" : " bytes") + " (at most " + grouped (static_cast<std::size_t> (model->maxLines()))
                           + " lines and " + grouped (model->maxBytes()) + " bytes)",
                       model->overLimit());

    const int kind = static_cast<int> (barKind);
    const int shownRows = juce::jmin (kVisibleRows, rowCount);
    if (kind != shownBarKind || shownRows != shownListRows)
    {
        shownBarKind = kind;
        shownListRows = shownRows;
        layoutChildren();
    }
    overlay->update (code, document, model->mistakes());
    overlay->setEmptyHint (document.getNumCharacters() == 0, ctx.theme.font (kText));
    overlayKey = juce::Point<int> (code.getFirstLineOnScreen(), code.getCharacterBounds ({ document, 0, 0 }).getX());
}

void TableTextEditor::resized() { layoutChildren(); }

void TableTextEditor::layoutChildren()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (kToolbar);
    clear.setBounds (top.removeFromRight (kButtonW));
    top.removeFromRight (kGap + 2);
    revertButton.setBounds (top.removeFromRight (kButtonW));
    top.removeFromRight (kGap + 2);
    apply.setBounds (top.removeFromRight (kButtonW));
    top.removeFromRight (kGap * 2);
    chip->setBounds (top);
    r.removeFromTop (kGap);

    const auto barKind = model->bar();
    bar->setVisible (barKind != model::DraftBar::none);
    if (barKind != model::DraftBar::none)
    {
        bar->setBounds (r.removeFromTop (barKind == model::DraftBar::sessionError ? kErrorBarH : kNewBarH));
        r.removeFromTop (kGap);
    }

    sizeLine->setBounds (r.removeFromBottom (kSizeLineH));
    r.removeFromBottom (4);
    const int rows = juce::jmin (kVisibleRows, list->rowCount());
    list->setVisible (rows > 0);
    if (rows > 0)
    {
        list->setBounds (r.removeFromBottom (rows * kRowH + 8));
        r.removeFromBottom (kGap);
    }
    code.setBounds (r);
    overlay->setBounds (r);
    overlay->update (code, document, model->mistakes());
    overlay->setEmptyHint (document.getNumCharacters() == 0, ctx.theme.font (kText));
}

void TableTextEditor::focusLost (FocusChangeType) { setWantsKeyboardFocus (false); }

std::unique_ptr<juce::AccessibilityHandler> TableTextEditor::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
}

bool TableTextEditor::applyNow()
{
    if (! model->edited())
        return false;
    const auto refused = model->apply ([this] (const std::vector<std::string>& lines) { return svc.presets.setTable (partIndex, lines).toStdString(); },
                                       [this] { return appliedNow(); });
    refreshViews();
    announce(); // applied, or refused with the number of mistakes
    return refused.empty() && ! model->edited();
}

void TableTextEditor::announce()
{
    announcedMistakes = model->totalMistakes();
    lastAnnouncement = chip->getText();
    ++announcements;
    juce::AccessibilityHandler::postAnnouncement (lastAnnouncement, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

juce::Component* TableTextEditor::escapeTarget()
{
    // the component after the text in the Tab order (the mistake list, or the next control of the page), so that Tab and
    // Shift+Tab go on from there and Tab never lands in the text again by itself
    if (auto traverser = code.createKeyboardFocusTraverser())
        if (auto* next = traverser->getNextComponent (&code); next != nullptr && next != &code)
            return next;
    return nullptr;
}

void TableTextEditor::revert() { replaceAsEdit (model->appliedLines()); }

void TableTextEditor::clearText() { replaceAsEdit ({}); }

void TableTextEditor::showNewTable()
{
    loadLines (model->showNewTable()); // the new table replaces the text: the undo history goes with it
    refreshViews();
}

void TableTextEditor::keepMyEdits()
{
    model->keepMyEdits();
    refreshViews();
}

void TableTextEditor::jumpTo (int index)
{
    const auto& mistakes = model->mistakes();
    if (index < 0 || index >= static_cast<int> (mistakes.size()) || mistakes[static_cast<size_t> (index)].line <= 0)
        return;
    const auto& m = mistakes[static_cast<size_t> (index)];
    const int line = juce::jmin (m.line - 1, document.getNumLines() - 1);
    code.moveCaretTo (juce::CodeDocument::Position (document, line, m.column - 1), false);
    code.scrollToKeepCaretOnScreen();
    code.grabKeyboardFocus();
}

void TableTextEditor::leaveText()
{
    ++escapes;
    if (auto* next = escapeTarget())
    {
        next->grabKeyboardFocus();
        return;
    }
    setWantsKeyboardFocus (true); // nothing after the text: this panel, a focus stop only until it loses the focus
    grabKeyboardFocus();
}

bool TableTextEditor::keyPressed (const juce::KeyPress& key, juce::Component*) { return takeKey (key); }

bool TableTextEditor::takeKey (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int keyCode = key.getKeyCode();
    if (keyCode == juce::KeyPress::escapeKey && ! mods.isAnyModifierKeyDown())
    {
        leaveText();
        return true;
    }
    if (keyCode == juce::KeyPress::tabKey && mods.isShiftDown() && ! mods.isCommandDown() && ! mods.isAltDown())
    {
        code.moveKeyboardFocusToSibling (false); // Shift+Tab leaves the text backwards (Tab itself inserts spaces)
        return true;
    }
    if (! mods.isCommandDown() || mods.isAltDown())
        return false;
    if (keyCode == juce::KeyPress::returnKey && ! mods.isShiftDown())
    {
        applyNow();
        return true; // never a line break, applied or not
    }
    if (keyCode >= '1' && keyCode <= '7' && ! mods.isShiftDown())
    {
        if (svc.selectPage)
            svc.selectPage (keyCode - '1', partIndex);
        return true;
    }
    return false;
}

juce::String TableTextEditor::getStatusText() const { return chip->getText(); }
juce::String TableTextEditor::getBarText() const { return bar->getText(); }
bool TableTextEditor::isBarShowing() const { return bar->isVisible(); }
juce::String TableTextEditor::getSizeText() const { return sizeLine->getText(); }
juce::String TableTextEditor::getMistakeRowText (int row) const { return list->rowText (row); }
int TableTextEditor::getMistakeRows() const { return list->rowCount(); }
juce::Component& TableTextEditor::getMistakeList() noexcept { return *list; }
juce::Component& TableTextEditor::getOverlay() noexcept { return *overlay; }
juce::Rectangle<int> TableTextEditor::getUnderline (int mark) const
{
    const auto u = overlay->underline (mark);
    return u.isEmpty() ? u : u.translated (overlay->getX(), overlay->getY());
}
int TableTextEditor::getMarkCount() const { return overlay->getCount(); }
bool TableTextEditor::isEmptyHintShowing() const { return overlay->isHintShown(); }
int TableTextEditor::getGutterWidth() const { return overlay->gutter; }
int TableTextEditor::getMistakeListRebuilds() const { return list->rebuildCount(); }
int TableTextEditor::getMistakeItemHandlerResets() const
{
    int n = 0;
    for (int i = 0; i < kVisibleRows; ++i)
        n += list->getItem (i).accessibilityHandlerResets();
    return n;
}
} // namespace bs::ui
