#include "bside/ui/models/ChipFilterResponse.h"

namespace bs::ui::model
{
void ChipFilterResponse::prepare (double internalRate)
{
    rate = internalRate;
}

double ChipFilterResponse::magnitudeDb (const PartParams&, double, bool) const
{
    return 0.0;
}
} // namespace bs::ui::model
