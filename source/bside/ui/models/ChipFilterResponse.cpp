#include "bside/ui/models/ChipFilterResponse.h"

#include "bside/engine/HostMapping.h"
#include "bside/params/PartMappings.h"
#include "bside/ui/models/FilterModeBits.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace bs::ui::model
{
using vs::bside::chip::Filter;
using vs::bside::chip::Model;

ChipFilterResponse::ChipFilterResponse()
{
    prepare (sampleRate);
}

double ChipFilterResponse::effectiveCutoff (const PartParams& params) noexcept
{
    // ProgramEngine::effCutoff without a table lane: hostCutoff () (the host value, finite or 1024, clamped), plus the
    // macro offset, clamped, rounded half up in Authentic. The host values are the sound's own (HostMapping.h).
    const auto host = vs::bside::engine::hostInputsAtRest (params, 60, 1.0);
    const auto finiteOr = [] (double v, double fallback) { return std::isfinite (v) ? v : fallback; };
    const double base = std::clamp (finiteOr (static_cast<double> (host.filter.cutoff), 1024.0), 0.0, 2047.0);
    const double v = std::clamp (base + finiteOr (static_cast<double> (host.macro.cutoffOffset), 0.0), 0.0, 2047.0);
    return params.chipResolution == 1 ? std::floor (v + 0.5) : v;
}

double ChipFilterResponse::parameterHz (const PartParams& params) noexcept
{
    const double cutoff = std::isfinite (params.filterCutoff) ? static_cast<double> (params.filterCutoff) : 0.0;
    return Filter::cutoffCurveHz (modelOf (params.chipModel), std::clamp (cutoff, 0.0, 2047.0),
                                  static_cast<double> (bs::map::percentToFraction (params.chipVariation)));
}

void ChipFilterResponse::prepare (double internalRate)
{
    sampleRate = internalRate > 1000.0 ? internalRate : 96000.0;
    filters[0].prepare (Model::A, sampleRate, 0.5f);
    filters[1].prepare (Model::B, sampleRate, 0.5f);
}

void ChipFilterResponse::update (const PartParams& params, double cutoffRegister)
{
    ++updateCount;
    own = modelOf (params.chipModel);
    cutoffReg = cutoffRegister;
    const float variation = bs::map::percentToFraction (params.chipVariation);
    const auto mode = static_cast<std::uint8_t> (filterModeBitsOfChoice (params.filterMode) << 4);
    for (int m = 0; m < 2; ++m)
    {
        auto& f = filters[static_cast<std::size_t> (m)];
        // Model A at the part's variation when it is the part's own model, else at 50 % (the dashed comparison)
        f.setVariation (m == 0 && own == Model::A ? variation : 0.5f);
        f.setCutoff (static_cast<float> (cutoffRegister));
        f.setResonance (params.filterResonance);
        f.setMode (mode);
        lin[static_cast<std::size_t> (m)] = f.linearPart();
    }
}

double ChipFilterResponse::dbOf (const Filter::Linear& l, double hz) const noexcept
{
    const double h = std::clamp (hz, 1.0, 0.499 * sampleRate);
    const double mag = std::abs (Filter::response (l, h, sampleRate));
    return mag > 1.0e-6 ? 20.0 * std::log10 (mag) : kFloorDb;
}

double ChipFilterResponse::mainDb (double hz) const noexcept
{
    return dbOf (mainLinear(), hz);
}

double ChipFilterResponse::otherDb (double hz) const noexcept
{
    return dbOf (otherLinear(), hz);
}
} // namespace bs::ui::model
