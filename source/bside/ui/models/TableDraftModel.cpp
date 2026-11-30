#include "bside/ui/models/TableDraftModel.h"

namespace bs::ui::model
{
std::string TableDraftModel::checkLines (const std::vector<std::string>& lines) const
{
    return check_ ? check_ (lines) : std::string();
}
} // namespace bs::ui::model
