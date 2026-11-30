#include "bside/ui/models/ChipScopeModel.h"

namespace bs::ui::model
{
void ChipScopeModel::update (const PartParams&, int, int)
{
    points.fill (0.0f);
}
} // namespace bs::ui::model
