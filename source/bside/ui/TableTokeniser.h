#pragma once

// The colouring of the table text (docs/architecture.md 9.9.6): section headers, labels, comments, the `bside-table 1`
// header and numbers. STUB (E1c): declared so that E6 adds no file; the editor's code component does not use it yet.

namespace bs::ui
{
/** Token kinds of a table line. */
enum class TableToken
{
    Plain,
    Header,
    Section,
    Label,
    Comment,
    Number
};

/** The kind of the token at the start of `line` (stub: Plain). */
TableToken firstTokenOf (const char* line) noexcept;
} // namespace bs::ui
