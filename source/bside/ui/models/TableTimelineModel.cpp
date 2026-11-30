#include "bside/ui/models/TableTimelineModel.h"

namespace bs::ui::model
{
void TableTimelineModel::run (const vs::bside::program::Program&, const vs::bside::engine::HostInputs&, const TimelineRun&)
{
    ticksRun = 0;
}
} // namespace bs::ui::model
