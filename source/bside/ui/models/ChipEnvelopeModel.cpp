#include "bside/ui/models/ChipEnvelopeModel.h"

namespace bs::ui::model
{
void ChipEnvelopeModel::update (const PartParams&, int)
{
    curve.fill (0.0f);
}
} // namespace bs::ui::model
