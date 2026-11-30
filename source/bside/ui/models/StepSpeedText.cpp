#include "bside/ui/models/StepSpeedText.h"

namespace bs::ui::model
{
namespace
{
const char* captionOf (const StepSpeed& s)
{
    return s.rate == 1 ? "Free rate" : (s.rate == 2 ? "Follow tempo" : "Fixed rate");
}
} // namespace

std::string stepSpeedSentence (const StepSpeed& speed)
{
    return speed.hasTable ? captionOf (speed) : "This sound has no table.";
}

std::string stepSpeedPlayLine (const StepSpeed& speed)
{
    return speed.hasTable ? captionOf (speed) : "No table";
}

std::string stepSpeedBrowserLine (const StepSpeed& speed)
{
    return speed.hasTable ? captionOf (speed) : "No table";
}
} // namespace bs::ui::model
