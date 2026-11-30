#pragma once

// The table draft model (docs/architecture.md 9.9.6): the text of one part's table while it is edited, as lines, and the
// rules of the event table: what the text shows when the editor opens or a new table arrives, when the new-table bar or the
// session-error bar shows, the check 150 ms after the last change (the injected check, then program::readTable for the
// structured messages), Apply, Show the new table, Keep my edits. JUCE-free and message thread only; it writes the part's
// TableDraft (owned by the processor, so a draft outlives the editor window) on every change. The editor (TableTextEditor)
// owns the document and its undo history and calls this model; the PresetManager is reached only through the functions the
// editor passes to apply().
//
// Text to lines: CR LF and a lone CR become LF, then the text is split as presets::splitTableText splits (an LF ends a line;
// one empty line after the final LF is not a line), without its limits: a text over a limit still becomes lines, and the check
// reports the limit (the shape check of presets::checkTableShape, inside the injected check). An empty text means no table:
// valid, and neither the check nor the reader runs.

#include "bside/ui/TableDrafts.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace bs::ui::model
{
/** The check the editor injects: the lines in, an empty string when the shape and the instrument's validator accept
    them, else the message. */
using TableCheck = std::function<std::string (const std::vector<std::string>&)>;

/** The part's applied table as PresetManager reports it: currentTable (part, gen) and tableError (part). */
struct AppliedTable
{
    std::vector<std::string> lines;
    std::uint32_t generation = 0;
    std::string error; // the session's table could not be read ("" = nothing wrong)
};

/** One mistake of the text. */
struct Mistake
{
    int line = 0;       // 1-based; 0: the text as a whole (a limit, or a message without a place)
    int byteColumn = 0; // 1-based byte offset in the line, as the reader reports it
    int column = 0;     // 1-based character (code point) column: what the user sees and where the caret jumps
    int endColumn = 0;  // exclusive end of the token the mistake starts (at least column + 1)
    std::string what, expected;

    /** "line L, column C: <what> (expected <expected>)" with C in characters; the message alone for line 0. */
    std::string text() const;
};

enum class DraftStatus
{
    applied,  // "Applied: this is what you hear"
    edited,   // "Edited, not applied"
    mistakes  // "Not applied: N mistakes"
};

enum class DraftBar
{
    none,
    newTable,     // "This part got a new table. Show the new table / Keep my edits"
    sessionError  // red: the session's table could not be read (wins over the new-table bar)
};

/** CR LF and lone CR to LF, then lines as presets::splitTableText (no limits). */
std::vector<std::string> linesOfText (std::string_view utf8);
/** The lines with one LF after each (presets::joinTableLines). */
std::string joinLines (const std::vector<std::string>& lines);
/** Bytes as presets::checkTableShape counts them: the line lengths plus one per line. */
std::size_t tableBytes (const std::vector<std::string>& lines) noexcept;
/** The 1-based character column of the 1-based byte column `byteColumn` in a UTF-8 line (bytes that continue a character
    do not count; a column past the end counts the missing bytes as characters). */
int characterColumn (std::string_view line, int byteColumn) noexcept;

class TableDraftModel
{
public:
    static constexpr double kCheckDelayMs = 150.0;
    static constexpr int kMaxShown = 8; // stored messages; the rest are counted ("and N more")

    TableDraftModel (TableDraft& draft, TableCheck check, int maxLines, std::size_t maxBytes);

    // ---- events of 9.9.6 ----
    /** The editor opens or shows the part: returns the lines the text must show (the draft's, or the applied table's). Shows
        the new-table bar when the applied table changed since the draft started (and differs from that table), and the red bar
        for a session error. Checks the text at once. */
    const std::vector<std::string>& open (const AppliedTable& applied);

    enum class Arrival
    {
        nothing,     // nothing visible (the same lines, or a draft that now equals the new table)
        replaceText, // not edited: the editor replaces its text with lines() (and clears the undo history)
        bar          // edited: the draft is kept and the new-table bar shows
    };
    /** A new generation of the applied table (program, tone, Init, session restore, a host program change). */
    Arrival tableArrived (const AppliedTable& applied);

    /** The document's text changed (typing, paste, undo, Revert, Clear): new lines into the draft; the check waits. */
    void textChanged (std::string_view utf8);
    /** The editor's tick: runs the check once kCheckDelayMs passed since the first tick after the last change. True when it ran. */
    bool idle (double nowMs);
    /** Runs a waiting check now (Apply does). */
    void checkNow();

    /** Edited, and the last check found nothing (a waiting check does not count against it: apply() runs it first). */
    bool canApply() const noexcept { return draft_.edited && mistakes_.empty(); }
    /** Apply (button, Cmd/Ctrl+Return). Runs a waiting check; with mistakes nothing is called and their message is returned.
        Otherwise `setTable` gets the lines (PresetManager::setTable); "" from it means success: the draft is cleared and the
        applied table is read back with `readApplied`, so the editor adopts the new generation without touching its text. A
        message from `setTable` is listed as a mistake and nothing changes. Not edited: nothing happens, "" returned. */
    std::string apply (const std::function<std::string (const std::vector<std::string>&)>& setTable,
                       const std::function<AppliedTable()>& readApplied);
    /** "Show the new table": the lines the text becomes; the draft is dropped. */
    const std::vector<std::string>& showNewTable();
    /** "Keep my edits": closes the bar; the draft now counts from the new table. */
    void keepMyEdits();
    /** The text Revert puts in the document (the applied table's lines). */
    const std::vector<std::string>& appliedLines() const noexcept { return applied_.lines; }

    // ---- state ----
    const std::vector<std::string>& lines() const noexcept { return lines_; }
    bool edited() const noexcept { return draft_.edited; }
    bool checkPending() const noexcept { return pending_; }
    DraftStatus status() const noexcept;
    DraftBar bar() const noexcept;
    /** The stored mistakes (at most kMaxShown) and how many there were in all. */
    const std::vector<Mistake>& mistakes() const noexcept { return mistakes_; }
    int totalMistakes() const noexcept { return total_; }
    std::uint32_t appliedGeneration() const noexcept { return applied_.generation; }
    const std::string& sessionError() const noexcept { return applied_.error; }
    int lineCount() const noexcept { return static_cast<int> (lines_.size()); }
    std::size_t byteCount() const noexcept { return bytes_; }
    bool overLimit() const noexcept { return lineCount() > maxLines_ || bytes_ > maxBytes_; }
    int maxLines() const noexcept { return maxLines_; }
    std::size_t maxBytes() const noexcept { return maxBytes_; }
    /** Checks run since the model was made (the tests' view of "checked once, 150 ms after the last change"). */
    int checksRun() const noexcept { return checks_; }

private:
    void setLines (std::vector<std::string> lines);
    void runCheck();
    void clearMistakes();

    TableDraft& draft_;
    TableCheck check_;
    int maxLines_;
    std::size_t maxBytes_;
    AppliedTable applied_;
    std::vector<std::string> lines_;
    std::size_t bytes_ = 0;
    bool pending_ = false;
    double pendingSince_ = -1.0;
    bool newTableBar_ = false;
    std::vector<Mistake> mistakes_; // a message without a place (a limit) is a mistake on line 0
    int total_ = 0;
    int checks_ = 0;
};
} // namespace bs::ui::model
