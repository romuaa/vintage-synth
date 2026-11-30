#pragma once

// What the applied table plays (docs/architecture.md 9.9.4.4): one column per step, display only. STUB (E1c): a neutral
// placeholder with the final constructor; E5 draws the timeline from models/TableTimelineModel.

#include "bside/ui/PageSupport.h"

namespace bs::ui
{
class TableTimelineView final : public PicturePlaceholder
{
public:
    TableTimelineView (vs::ui::UiContext& ctx, int part, PageServices& services)
        : PicturePlaceholder (ctx.theme, "What the table plays: step E5", "Table timeline"), partIndex (part), svc (services)
    {
    }
    int getPart() const noexcept { return partIndex; }
    PageServices& getServices() const noexcept { return svc; }

private:
    int partIndex;
    PageServices& svc;
};
} // namespace bs::ui
