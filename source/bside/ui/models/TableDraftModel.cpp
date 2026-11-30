#include "bside/ui/models/TableDraftModel.h"

#include "bside/program/TableReader.h"

#include <memory>

namespace bs::ui::model
{
namespace
{
bool endsToken (char c) noexcept { return c == ' ' || c == '\t' || c == ',' || c == '#'; }
} // namespace

std::string Mistake::text() const
{
    if (line <= 0)
        return what;
    std::string out = "line " + std::to_string (line) + ", column " + std::to_string (column) + ": " + what;
    if (! expected.empty())
    {
        // the reader's own wording, wrapped without nesting parentheses (an expectation may carry its own)
        if (expected.find ('(') != std::string::npos)
            out += "; expected " + expected;
        else
            out += " (expected " + expected + ")";
    }
    return out;
}

std::vector<std::string> linesOfText (std::string_view t)
{
    std::vector<std::string> out;
    std::string current;
    bool open = false; // a line has started that no line end closed yet
    for (std::size_t i = 0; i < t.size(); ++i)
    {
        const char c = t[i];
        if (c == '\r' || c == '\n')
        {
            out.push_back (std::move (current));
            current.clear();
            open = false;
            if (c == '\r' && i + 1 < t.size() && t[i + 1] == '\n')
                ++i; // CR LF is one line end
            continue;
        }
        current += c;
        open = true;
    }
    if (open)
        out.push_back (std::move (current));
    return out;
}

std::string joinLines (const std::vector<std::string>& lines)
{
    std::string out;
    out.reserve (tableBytes (lines));
    for (const auto& l : lines)
    {
        out += l;
        out += '\n';
    }
    return out;
}

std::size_t tableBytes (const std::vector<std::string>& lines) noexcept
{
    std::size_t n = 0;
    for (const auto& l : lines)
        n += l.size() + 1u;
    return n;
}

int characterColumn (std::string_view line, int byteColumn) noexcept
{
    if (byteColumn <= 1)
        return 1;
    const std::size_t before = static_cast<std::size_t> (byteColumn - 1);
    int chars = 0;
    const std::size_t inLine = before < line.size() ? before : line.size();
    for (std::size_t i = 0; i < inLine; ++i)
        if ((static_cast<unsigned char> (line[i]) & 0xc0u) != 0x80u)
            ++chars;
    chars += static_cast<int> (before - inLine);
    return chars + 1;
}

TableDraftModel::TableDraftModel (TableDraft& draft, TableCheck check, int maxLines, std::size_t maxBytes)
    : draft_ (draft), check_ (std::move (check)), maxLines_ (maxLines), maxBytes_ (maxBytes)
{
}

void TableDraftModel::setLines (std::vector<std::string> lines)
{
    lines_ = std::move (lines);
    bytes_ = tableBytes (lines_);
}

void TableDraftModel::clearMistakes()
{
    mistakes_.clear();
    total_ = 0;
}

const std::vector<std::string>& TableDraftModel::open (const AppliedTable& applied)
{
    applied_ = applied;
    newTableBar_ = false;
    if (draft_.edited && draft_.lines != applied_.lines)
    {
        setLines (draft_.lines);
        if (applied_.generation != draft_.generation)
        {
            if (applied_.lines == draft_.base)
            {
                // the same table again (the same program reselected while the window was closed): adopted, no bar
                draft_.generation = applied_.generation;
            }
            else
                newTableBar_ = true;
        }
    }
    else
    {
        // not edited (or a draft that equals the table now applied): the applied table
        draft_.clear();
        setLines (applied_.lines);
    }
    runCheck();
    return lines_;
}

TableDraftModel::Arrival TableDraftModel::tableArrived (const AppliedTable& applied)
{
    const bool sameLines = applied.lines == applied_.lines;
    applied_ = applied;
    if (! draft_.edited)
    {
        if (lines_ == applied_.lines)
            return Arrival::nothing;
        setLines (applied_.lines);
        pending_ = false;
        clearMistakes();
        return Arrival::replaceText;
    }
    if (lines_ == applied_.lines)
    {
        // the draft equals the new table: nothing is edited any more
        draft_.clear();
        newTableBar_ = false;
        clearMistakes();
        return Arrival::nothing;
    }
    if (applied_.lines == draft_.base)
    {
        // the table the draft started from is back (the original program reselected): adopted, and the bar closes, as when
        // the window was closed meanwhile (open())
        draft_.generation = applied_.generation;
        newTableBar_ = false;
        return Arrival::nothing;
    }
    if (sameLines)
    {
        // the same lines again (the same program reselected): the generation is adopted, nothing visible changes
        if (! newTableBar_)
        {
            draft_.generation = applied_.generation;
            draft_.base = applied_.lines;
        }
        return Arrival::nothing;
    }
    newTableBar_ = true;
    return Arrival::bar;
}

void TableDraftModel::textChanged (std::string_view utf8)
{
    setLines (linesOfText (utf8));
    pending_ = true;
    pendingSince_ = -1.0;
    if (lines_ != applied_.lines)
    {
        if (! draft_.edited)
        {
            draft_.generation = applied_.generation;
            draft_.base = applied_.lines;
        }
        draft_.edited = true;
        draft_.lines = lines_;
    }
    else
    {
        // the text equals the applied table again (undo, Revert): no draft, and the new-table bar closes
        draft_.clear();
        newTableBar_ = false;
    }
}

bool TableDraftModel::idle (double nowMs)
{
    if (! pending_)
        return false;
    if (pendingSince_ < 0.0)
    {
        pendingSince_ = nowMs; // counted from the first tick after the change: never earlier than 150 ms
        return false;
    }
    if (nowMs - pendingSince_ < kCheckDelayMs)
        return false;
    runCheck();
    return true;
}

void TableDraftModel::checkNow()
{
    if (pending_)
        runCheck();
}

void TableDraftModel::runCheck()
{
    pending_ = false;
    pendingSince_ = -1.0;
    ++checks_;
    clearMistakes();
    if (lines_.empty())
        return; // no table: valid, and the reader is not run
    const std::string message = check_ ? check_ (lines_) : std::string();
    if (message.empty())
        return;
    if (! overLimit())
    {
        // the structured messages: line, byte column, what, expected (the reader stores 8 and counts the rest)
        const auto result = std::make_unique<vs::bside::program::ReadResult> (vs::bside::program::readTable (joinLines (lines_)));
        if (! result->ok && ! result->errors.stored().empty())
        {
            for (const auto& e : result->errors.stored())
            {
                Mistake m;
                m.line = e.line;
                m.byteColumn = e.column;
                m.what = e.what;
                m.expected = e.expected;
                const std::string_view text = e.line >= 1 && e.line <= lineCount() ? std::string_view (lines_[static_cast<std::size_t> (e.line - 1)])
                                                                                  : std::string_view();
                m.column = characterColumn (text, e.column);
                // the token the mistake starts: up to white space, ',' or '#' (at least one character)
                std::size_t b = e.column >= 1 ? static_cast<std::size_t> (e.column - 1) : 0;
                std::size_t end = b;
                while (end < text.size() && ! endsToken (text[end]))
                    ++end;
                m.endColumn = end > b ? characterColumn (text, static_cast<int> (end) + 1) : m.column + 1;
                if (m.endColumn <= m.column)
                    m.endColumn = m.column + 1;
                mistakes_.push_back (std::move (m));
                if (static_cast<int> (mistakes_.size()) >= kMaxShown)
                    break;
            }
            total_ = result->errors.total();
            return;
        }
    }
    // a limit (the shape check), or a message the reader gives no place for
    Mistake m;
    m.what = message;
    mistakes_.push_back (std::move (m));
    total_ = 1;
}

std::string TableDraftModel::apply (const std::function<std::string (const std::vector<std::string>&)>& setTable,
                                    const std::function<AppliedTable()>& readApplied)
{
    if (! draft_.edited)
        return {};
    checkNow();
    if (! mistakes_.empty())
        return "The text has mistakes: nothing was applied.";
    const std::string refused = setTable (lines_);
    if (! refused.empty())
    {
        // setTable checks again and changes nothing on failure (8.14): listed, the draft stays
        Mistake m;
        m.what = refused;
        mistakes_.push_back (std::move (m));
        total_ = 1;
        return refused;
    }
    // our own Apply: the new generation is adopted, the text (and the editor's caret, scroll and undo) stays
    applied_ = readApplied();
    draft_.clear();
    newTableBar_ = false;
    clearMistakes();
    return {};
}

const std::vector<std::string>& TableDraftModel::showNewTable()
{
    setLines (applied_.lines);
    draft_.clear();
    newTableBar_ = false;
    pending_ = false;
    clearMistakes();
    return lines_;
}

void TableDraftModel::keepMyEdits()
{
    newTableBar_ = false;
    if (draft_.edited)
    {
        draft_.generation = applied_.generation;
        draft_.base = applied_.lines;
    }
}

DraftStatus TableDraftModel::status() const noexcept
{
    if (! draft_.edited)
        return DraftStatus::applied;
    return mistakes_.empty() ? DraftStatus::edited : DraftStatus::mistakes;
}

DraftBar TableDraftModel::bar() const noexcept
{
    if (! applied_.error.empty())
        return DraftBar::sessionError;
    return newTableBar_ ? DraftBar::newTable : DraftBar::none;
}
} // namespace bs::ui::model
