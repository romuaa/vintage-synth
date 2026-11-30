#pragma once

// The table texts being edited (docs/architecture.md 9.9.6, "Where the text lives"). JUCE-free. Owned by the
// processor, used on the message thread only; never saved, never read by the audio thread. A draft is the table
// text of one part as lines, with the generation of the applied table it started from.
// E1c declares the container; E6 (TableEditorTests) fills in what the editor needs of it.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bs::ui
{
struct TableDraft
{
    bool edited = false;                 // the draft differs from the applied table's lines
    std::vector<std::string> lines;      // the text, split into lines (no final empty line)
    std::uint32_t generation = 0;        // PresetManager::tableGeneration the draft started from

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
