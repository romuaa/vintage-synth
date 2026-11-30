#pragma once

// The table texts being edited (docs/architecture.md 9.9.6, "Where the text lives"). JUCE-free. Owned by the
// processor, used on the message thread only; never saved, never read by the audio thread. A draft is the table
// text of one part as lines, with the generation of the applied table it started from and that table's lines (so that a
// window opened again can tell a new table from the same table reselected). TableDraftModel is the only writer.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bs::ui
{
struct TableDraft
{
    bool edited = false;                 // the draft differs from the applied table's lines
    std::vector<std::string> lines;      // the text, split into lines (no final empty line); only while edited
    std::uint32_t generation = 0;        // PresetManager::tableGeneration the draft started from (or adopted, 9.9.6)
    std::vector<std::string> base;       // the applied table's lines at that generation

    void clear() { *this = TableDraft(); }
};

class TableDrafts
{
public:
    /** `part` 0 Lower, 1 Upper. Message thread only. */
    TableDraft& of (int part) noexcept { return drafts[part == 1 ? 1 : 0]; }
    const TableDraft& of (int part) const noexcept { return drafts[part == 1 ? 1 : 0]; }
    void clearAll() { drafts[0].clear(), drafts[1].clear(); }

private:
    std::array<TableDraft, 2> drafts;
};
} // namespace bs::ui
