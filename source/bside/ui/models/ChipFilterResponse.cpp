#include "bside/ui/models/ChipFilterResponse.h"

namespace bs::ui::model
{
void ChipFilterResponse::prepare (double internalRate)
{
    rate = internalRate;
}

void ChipFilterResponse::update (const PartParams&, double) {}

double ChipFilterResponse::mainDb (double) const
{
    return 0.0;
}

double ChipFilterResponse::otherDb (double) const
{
    return 0.0;
}
} // namespace bs::ui::model
