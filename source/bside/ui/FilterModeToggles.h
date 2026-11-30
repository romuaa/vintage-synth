#pragma once

// The three latching toggles of `<p>.filter.mode` (docs/architecture.md 9.9.4.6; model: models/FilterModeBits.h).
// STUB (E1c): a neutral placeholder with the final constructor; the Filter + Chip page binds `filter.mode` with a plain
// segmented switch until E4 builds the toggles (bound to the same parameter, three buttons, one gesture per flip).

#include "bside/ui/PageSupport.h"

namespace bs::ui
{
class FilterModeToggles final : public PicturePlaceholder
{
public:
    FilterModeToggles (vs::ui::UiContext& ctx, int part) : PicturePlaceholder (ctx.theme, "Passes: Low, Band, High (step E4)", "Filter passes"), partIndex (part) {}
    int getPart() const noexcept { return partIndex; }

private:
    int partIndex;
};
} // namespace bs::ui
