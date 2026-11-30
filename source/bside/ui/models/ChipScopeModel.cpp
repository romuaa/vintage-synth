#include "bside/ui/models/ChipScopeModel.h"

#include "bside/engine/HostMapping.h"

#include <algorithm>

namespace bs::ui::model
{
namespace chip = vs::bside::chip;
namespace engine = vs::bside::engine;

ChipScopeModel::ChipScopeModel() noexcept : sink (chip, false) {}

void ChipScopeModel::update (const PartParams& params, std::uint32_t clockHz, int osc)
{
    ++count;
    const int n = std::clamp (osc, 0, 2);
    const bool authentic = params.chipResolution == 1;
    const chip::Model model = params.chipModel == 0 ? chip::Model::A : chip::Model::B;

    // The chip is prepared again only when the model, the clock or the resolution changes (prepare builds the
    // process-wide tables on its first use); every computation starts from power-on.
    if (! prepared || config.model != model || config.clockHz != clockHz || config.authentic != authentic)
    {
        config = chip::Config {};
        config.model = model;
        config.clockHz = clockHz;
        config.authentic = authentic;
        chip.prepare (config);
        prepared = true;
    }
    chip.reset();
    sink.setAuthentic (authentic);
    sink.forgetInputs();

    engine::EngineConfig ec;
    ec.clockHz = clockHz;
    ec.authentic = authentic;
    engine.prepare (ec);
    engine.setHost (engine::hostInputsAtRest (params, 60, 1.0));
    engine.noteOn (chip.cycle(), vs::bside::program::emptyProgram(), engine::RestartPolicy::clean, false, sink);
    atNoteOn = chip.state();
    width = chip.pulseWidthSmooth (n);

    // Settling: 4 periods of the slowest oscillator with a frequency (4 x 2^56 / increment cycles, rounded up).
    std::uint64_t slowest = 0;
    for (int k = 0; k < 3; ++k)
    {
        const std::uint64_t i = chip.increment (k);
        if (i > 0 && (slowest == 0 || i < slowest))
            slowest = i;
    }
    constexpr std::uint64_t kFourPeriods = std::uint64_t { 1 } << 58; // 4 x 2^24 x 2^32
    settle = slowest > 0 ? (kFourPeriods + slowest - 1) / slowest : 0;
    if (settle > 0)
        chip.advanceCycles (settle - 1);
    std::uint32_t before = chip.accumulator (n);
    if (settle > 0)
        chip.advanceCycles (1);

    // 512 reads, one every 2 x period / 512 = 2^48 / increment cycles.
    inc = chip.increment (n);
    std::uint64_t at = 0;
    for (int k = 0; k < kPoints; ++k)
    {
        const std::uint64_t t = inc > 0 ? (static_cast<std::uint64_t> (k) << 48) / inc : 0;
        const std::uint64_t step = t - at;
        if (step > 0)
        {
            chip.advanceCycles (step - 1);
            before = chip.accumulator (n);
            chip.advanceCycles (1);
        }
        at = t;
        const auto i = static_cast<std::size_t> (k);
        offsets[i] = t;
        accPrev[i] = before;
        acc[i] = chip.accumulator (n);
        raw[i] = chip.output (n);
        points[i] = (static_cast<float> (raw[i]) - 2048.0f) / 2048.0f;
    }
}
} // namespace bs::ui::model
