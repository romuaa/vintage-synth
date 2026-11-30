#pragma once

// The table draft model (docs/architecture.md 9.9.6): text to lines, the injected check, the mistakes, the status.
// JUCE-free. STUB (E1c): declares the injected check; E6 builds the model on it.

#include <functional>
#include <string>
#include <vector>

namespace bs::ui::model
{
/** The check the editor injects: the lines in, an empty string when the shape and the instrument's validator accept
    them, else the message. */
using TableCheck = std::function<std::string (const std::vector<std::string>&)>;

class TableDraftModel
{
public:
    explicit TableDraftModel (TableCheck check) : check_ (std::move (check)) {}
    /** Message of the check for these lines ("" for none). */
    std::string checkLines (const std::vector<std::string>& lines) const { return check_ ? check_ (lines) : std::string(); }

private:
    TableCheck check_;
};
} // namespace bs::ui::model
