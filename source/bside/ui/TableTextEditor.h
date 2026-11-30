#pragma once

// The table text editor of one part (docs/architecture.md 9.9.6, owner decision F20): the part's table as text, with Apply,
// Revert and Clear, a status chip, the list of mistakes, the size against the limits, and the bars for a table that arrived
// from outside while the text was edited and for a session table that could not be read.
//
// What it is made of: a plain juce::CodeEditorComponent (JUCE's widget, never subclassed) on this part's juce::CodeDocument
// (a member declared before it: the code component keeps a reference), coloured by TableCodeTokeniser; our overlay above it
// draws the mistake marks (a band on the line, the line number in red, an underline from the mistake's character to the end of
// its token); JUCE buttons; our chip, bar, mistake list and size line. The shell builds one TablePage, so one TableTextEditor,
// per part: each holds its part's document, bar, check and status.
//
// Where the text lives: the applied table in PresetManager; the draft's lines in the processor's TableDrafts (through
// TableDraftModel, on every change); the document and its undo history here, so closing the window loses the undo history,
// not the draft. Everything runs on the message thread: the editor is an idle client of the mirror, polls the part's table
// generation on every tick (one atomic load) and lets the model check the text 150 ms after the last change.
//
// Keys inside a plugin window: this component is a KeyListener of the code component (asked before it,
// ComponentPeer::handleKeyPress) and takes Esc (leave the text: the focus goes to the component after it in the Tab order,
// the mistake list or the page's next control), Shift+Tab (leave the text backwards, to the buttons), Cmd/Ctrl+Return (Apply)
// and Cmd/Ctrl+1 ... 7 (the page rail's pages, through PageServices::selectPage). Every other key is the code component's;
// Tab inserts spaces up to the next multiple of four, as JUCE does. Status changes are announced to screen readers (after
// Apply, a refused Apply, a check that changed the number of mistakes); the mistake list exposes its selected row as its
// value (rows of their own as accessible items: left to the polish step).

#include "bside/ui/PageSupport.h"
#include "bside/ui/TableTokeniser.h"
#include "bside/ui/models/TableDraftModel.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <memory>

namespace bs::ui
{
class TableTextEditor final : public juce::Component,
                              private juce::CodeDocument::Listener,
                              private juce::KeyListener,
                              private vs::ui::ParamMirror::IdleClient
{
public:
    TableTextEditor (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~TableTextEditor() override;

    using juce::Component::keyPressed; // the KeyListener overload below is the one this class adds
    int getPart() const noexcept { return partIndex; }
    PageServices& getServices() const noexcept { return svc; }

    void resized() override;
    void focusLost (FocusChangeType) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    // ---- actions (buttons, keys; public for the tests) ----
    /** Apply: true when the text became the part's table. */
    bool applyNow();
    /** Revert / Clear: the text becomes the applied table / empty, as one undoable edit. */
    void revert();
    void clearText();
    /** The new-table bar's two answers. */
    void showNewTable();
    void keepMyEdits();
    /** Moves the caret to mistake `index` of the list (and the focus to the text). */
    void jumpTo (int index);
    /** The keys this editor takes from the code component before it sees them (its KeyListener::keyPressed): true when taken.
        Esc, Cmd/Ctrl+Return, Cmd/Ctrl+1 ... 7. */
    bool takeKey (const juce::KeyPress& key);
    /** What a tick does: a new table from outside, the check when it is due, the marks after a scroll. */
    void poll (double nowMs);

    // ---- read by the tests ----
    juce::CodeEditorComponent& getCodeEditor() noexcept { return code; }
    juce::CodeDocument& getDocument() noexcept { return document; }
    const model::TableDraftModel& getModel() const noexcept { return *model; }
    juce::TextButton& getApplyButton() noexcept { return apply; }
    juce::TextButton& getRevertButton() noexcept { return revertButton; }
    juce::TextButton& getClearButton() noexcept { return clear; }
    juce::TextButton& getShowButton() noexcept { return showNew; }
    juce::TextButton& getKeepButton() noexcept { return keep; }
    juce::String getStatusText() const;
    juce::String getBarText() const;
    bool isBarShowing() const;
    juce::String getSizeText() const;
    juce::String getMistakeRowText (int row) const;
    int getMistakeRows() const;
    juce::Component& getMistakeList() noexcept;
    juce::Component& getOverlay() noexcept;
    /** Esc presses taken so far (the focus request itself needs a window, which the test rig has none of). */
    int escapesTaken() const noexcept { return escapes; }
    /** The overlay's marks as drawn: for mark i, the underline (in this component's coordinates). Empty when none. */
    juce::Rectangle<int> getUnderline (int mark) const;
    int getMarkCount() const;
    bool isEmptyHintShowing() const;
    /** Where the code component's text starts (its line-number gutter), measured from it when not scrolled sideways. */
    int getGutterWidth() const;
    int getMistakeListRebuilds() const;
    /** How often the mistake list's row items replaced their accessibility handler, all rows together (only when a row's role changes). */
    int getMistakeItemHandlerResets() const;
    /** Where Esc puts the focus: the component after the text in the Tab order (nullptr: none, the panel takes it). */
    juce::Component* escapeTarget();
    /** Screen-reader announcements made (after Apply, a refused Apply, a check that changed the number of mistakes). */
    int announcementsMade() const noexcept { return announcements; }
    const juce::String& lastAnnouncementText() const noexcept { return lastAnnouncement; }

    class StatusChip;
    class NoticeBar;
    class MistakeList;
    class SizeLine;
    class MarkOverlay;

private:
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    void codeDocumentTextInserted (const juce::String&, int) override;
    void codeDocumentTextDeleted (int, int) override;
    void mirrorIdle (double nowMs) override { poll (nowMs); }

    model::AppliedTable appliedNow() const;
    /** Puts lines into the document as a new text (no undo, caret at the start), without telling the model it was typed. */
    void loadLines (const std::vector<std::string>& lines);
    /** Replaces the whole text as one undoable edit (Revert, Clear): the model hears it as an edit. */
    void replaceAsEdit (const std::vector<std::string>& lines);
    void textEdited();
    /** Brings the chip, the buttons, the bar, the list, the size line and the marks up to date with the model. */
    void refreshViews();
    void layoutChildren();
    void leaveText();
    void announce();

    vs::ui::UiContext& ctx;
    int partIndex;
    PageServices& svc;
    juce::CodeDocument document; // before `code`: the code component keeps a reference to it
    TableCodeTokeniser tokeniser;
    juce::CodeEditorComponent code;
    std::unique_ptr<model::TableDraftModel> model;
    std::unique_ptr<StatusChip> chip;
    std::unique_ptr<NoticeBar> bar;
    std::unique_ptr<MistakeList> list;
    std::unique_ptr<SizeLine> sizeLine;
    std::unique_ptr<MarkOverlay> overlay;
    juce::TextButton apply { "Apply" }, revertButton { "Revert" }, clear { "Clear" }, showNew { "Show the new table" }, keep { "Keep my edits" };
    bool loading = false;
    int escapes = 0, announcements = 0, announcedMistakes = 0;
    juce::String lastAnnouncement;
    int shownBarKind = -1, shownListRows = -1;
    juce::Point<int> overlayKey { -1, -1 }; // first line on screen and the text's x: the marks are laid out again when it moves
};
} // namespace bs::ui
