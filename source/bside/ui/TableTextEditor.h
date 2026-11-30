#pragma once

// The table text editor (docs/architecture.md 9.9.6): a juce::CodeEditorComponent on a juce::CodeDocument with the mistake
// marks, Apply, Revert and Clear. STUB (E1c): a neutral placeholder with the final constructor; E6 builds the editor
// (documents per part, the injected check, the bars, the keys) and edits TablePage.* to place it.

#include "bside/ui/PageSupport.h"

namespace bs::ui
{
class TableTextEditor final : public PicturePlaceholder
{
public:
    TableTextEditor (vs::ui::UiContext& ctx, int part, PageServices& services)
        : PicturePlaceholder (ctx.theme, "Table text: step E6", "Table text"), partIndex (part), svc (services)
    {
    }
    int getPart() const noexcept { return partIndex; }
    PageServices& getServices() const noexcept { return svc; }

private:
    int partIndex;
    PageServices& svc;
};
} // namespace bs::ui
