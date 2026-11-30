#include "bside/ui/TableTokeniser.h"

#include "common/ui/Theme.h"

#include <cstring>

namespace bs::ui
{
namespace
{
bool isBlank (juce::juce_wchar c) noexcept { return c == ' ' || c == '\t'; }
bool isDigit (juce::juce_wchar c) noexcept { return c >= '0' && c <= '9'; }
bool isNoteLetter (juce::juce_wchar c) noexcept { return (c >= 'a' && c <= 'g') || (c >= 'A' && c <= 'G'); }

/** Whether the token [from, to) of `line` spells `word` (ASCII). */
bool spells (const juce::juce_wchar* line, int from, int to, const char* word) noexcept
{
    const int n = static_cast<int> (std::strlen (word));
    if (to - from != n)
        return false;
    for (int i = 0; i < n; ++i)
        if (line[from + i] != static_cast<juce::juce_wchar> (static_cast<unsigned char> (word[i])))
            return false;
    return true;
}

/** The commands of 8.6.3, the [restart] keys of 8.6.4 and `ticks`. */
bool isCommandWord (const juce::juce_wchar* line, int from, int to) noexcept
{
    static constexpr const char* kWords[] = { "wave", "pitch",  "gate", "adsr", "set",  "sweep",   "pingpong", "cutoff",
                                              "res",  "volume", "mode", "route", "jump", "repeat", "end",      "lead",
                                              "ad",   "sr",     "gateoff", "firstwave", "ticks" };
    for (const char* w : kWords)
        if (spells (line, from, to, w))
            return true;
    return false;
}

/** A number, a relative or absolute pitch, `~`, a sweep count (`x16`) or a percentage. */
bool isNumberLike (const juce::juce_wchar* line, int from, int to) noexcept
{
    const auto c = line[from];
    if (isDigit (c) || c == '~')
        return true;
    if ((c == '+' || c == '-' || c == '=') && to - from > 1)
        return true;
    return c == 'x' && to - from > 1 && isDigit (line[from + 1]);
}
} // namespace

void tokeniseTableLine (const juce::juce_wchar* line, int length, std::vector<TableSpan>& out)
{
    out.clear();
    if (line == nullptr || length <= 0)
        return;
    bool first = true;          // the first token of the line
    bool statementStart = true; // a command may start here (the first token, or after ',')
    bool header = false;        // the line is the `bside-table 1` header
    int i = 0;
    while (i < length)
    {
        const auto c = line[i];
        const int start = i;
        if (isBlank (c))
        {
            while (i < length && isBlank (line[i]))
                ++i;
            out.push_back ({ start, i, TableToken::Plain });
            continue;
        }
        if (c == '#')
        {
            out.push_back ({ start, length, TableToken::Comment });
            return;
        }
        if (c == ',')
        {
            ++i;
            out.push_back ({ start, i, header ? TableToken::Header : TableToken::Plain });
            statementStart = true;
            first = false;
            continue;
        }
        // a token: up to white space, ',' or '#'; a '#' right after '=' and a note letter belongs to the note (=C#6)
        while (i < length)
        {
            const auto d = line[i];
            if (isBlank (d) || d == ',')
                break;
            if (d == '#' && ! (i == start + 2 && line[start] == '=' && isNoteLetter (line[start + 1])))
                break;
            ++i;
        }
        TableToken kind = TableToken::Plain;
        if (first && c == '[')
            kind = TableToken::Section;
        else if (first && spells (line, start, i, "bside-table"))
        {
            kind = TableToken::Header;
            header = true;
        }
        else if (header)
            kind = TableToken::Header;
        else if (first && i - start > 1 && line[i - 1] == ':')
            kind = TableToken::Label;
        else if (statementStart && isCommandWord (line, start, i))
            kind = TableToken::Command;
        else if (spells (line, start, i, "ticks"))
            kind = TableToken::Command;
        else if (isNumberLike (line, start, i))
            kind = TableToken::Number;
        out.push_back ({ start, i, kind });
        first = false;
        statementStart = false;
    }
}

TableToken firstTokenOf (const char* line) noexcept
{
    if (line == nullptr)
        return TableToken::Plain;
    juce::juce_wchar buffer[64];
    int n = 0;
    for (; n < 64 && line[n] != '\0'; ++n)
        buffer[n] = static_cast<juce::juce_wchar> (static_cast<unsigned char> (line[n]));
    int i = 0;
    while (i < n && isBlank (buffer[i]))
        ++i;
    if (i == n)
        return TableToken::Plain;
    std::vector<TableSpan> spans;
    tokeniseTableLine (buffer, n, spans);
    for (const auto& s : spans)
        if (s.start == i)
            return s.token;
    return TableToken::Plain;
}

TableCodeTokeniser::TableCodeTokeniser (juce::Colour sectionColour) : section (sectionColour)
{
    line.reserve (256);
    spans.reserve (32);
}

int TableCodeTokeniser::readNextToken (juce::CodeDocument::Iterator& source)
{
    if (source.isEOF())
        return static_cast<int> (TableToken::Plain);
    const auto next = source.peekNextChar();
    if (next == '\n' || next == '\r')
    {
        source.skip(); // a line end: plain, one character at a time
        return static_cast<int> (TableToken::Plain);
    }
    // the spans of the source's line, kept until another line is read (the code editor reads each line from its start, so a
    // read at the start of a line always takes the line's current text)
    int index = 0;
    const bool sameLine = source.getLine() == cachedLine;
    if (sameLine)
        index = source.getPosition() - lineStart;
    if (! sameLine || index <= 0 || index >= static_cast<int> (line.size()) || line[static_cast<std::size_t> (index)] != next)
    {
        auto it = source;
        it.skipToStartOfLine();
        lineStart = it.getPosition();
        cachedLine = it.getLine();
        line.clear();
        while (! it.isEOF() && it.getLine() == cachedLine)
        {
            const auto c = it.nextChar();
            if (c == '\n' || c == '\r' || c == 0)
                break;
            line.push_back (c);
        }
        // only the start of a long line is coloured (the reader refuses lines over 200 bytes anyway): the rest is one plain
        // token, so a 32 000-character line costs one pass, not one per token
        const int length = static_cast<int> (line.size());
        tokeniseTableLine (line.data(), juce::jmin (length, kMaxColouredChars), spans);
        if (length > kMaxColouredChars)
            spans.push_back ({ kMaxColouredChars, length, TableToken::Plain });
        cursor = 0;
        index = source.getPosition() - lineStart;
    }
    // the span holding `index`: the code editor reads a line's tokens in order, so the cursor moves forward; a jump elsewhere
    // (never seen from the code editor) is found by a binary search
    const int count = static_cast<int> (spans.size());
    if (cursor >= count || index < spans[static_cast<size_t> (cursor)].start)
        cursor = 0;
    ++lookupCount;
    if (cursor < count && index >= spans[static_cast<size_t> (cursor)].end)
    {
        ++cursor;
        ++lookupCount;
        if (cursor < count && index >= spans[static_cast<size_t> (cursor)].end)
        {
            int lo = cursor, hi = count - 1;
            while (lo < hi)
            {
                ++lookupCount;
                const int mid = (lo + hi) / 2;
                if (spans[static_cast<size_t> (mid)].end <= index)
                    lo = mid + 1;
                else
                    hi = mid;
            }
            cursor = lo;
        }
    }
    if (cursor < count && index >= spans[static_cast<size_t> (cursor)].start && index < spans[static_cast<size_t> (cursor)].end)
    {
        const auto& s = spans[static_cast<size_t> (cursor)];
        for (int k = index; k < s.end; ++k)
            source.skip();
        return static_cast<int> (s.token);
    }
    source.skip(); // not reached for a line the spans cover; never stall the editor
    return static_cast<int> (TableToken::Plain);
}

juce::CodeEditorComponent::ColourScheme TableCodeTokeniser::getDefaultColourScheme()
{
    using vs::ui::colour;
    using vs::ui::Tok;
    juce::CodeEditorComponent::ColourScheme scheme;
    // in TableToken order
    scheme.set ("Plain", colour (Tok::TextPrimary));
    scheme.set ("Header", colour (Tok::TextSecondary));
    scheme.set ("Section", section);
    scheme.set ("Label", juce::Colour (0xfff28fadu));
    scheme.set ("Command", juce::Colour (0xff9cc8ffu));
    scheme.set ("Number", juce::Colour (0xffe5c07bu));
    scheme.set ("Comment", colour (Tok::TextDisabled));
    return scheme;
}
} // namespace bs::ui
