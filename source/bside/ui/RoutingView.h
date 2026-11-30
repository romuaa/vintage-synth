#pragma once

// "What goes through the filter" (docs/architecture.md 9.9.4.5): three oscillator boxes with their `oscN.filter` switches,
// lines into the Filter box or around it, the Volume box, `osc3.mute` below. STUB (E1c): a neutral placeholder with the
// final constructor; the Filter + Chip page binds the four controls plainly until E4 builds the picture around them.

#include "bside/ui/PageSupport.h"

namespace bs::ui
{
class RoutingView final : public PicturePlaceholder
{
public:
    RoutingView (vs::ui::UiContext& ctx, int part, PageServices& services)
        : PicturePlaceholder (ctx.theme, "", "Routing"), partIndex (part), svc (services)
    {
    }
    int getPart() const noexcept { return partIndex; }
    PageServices& getServices() const noexcept { return svc; }

private:
    int partIndex;
    PageServices& svc;
};
} // namespace bs::ui
