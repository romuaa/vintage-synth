#pragma once

// Filter response model (docs/architecture.md 9.9.4.3). JUCE-free. STUB (E1c): declares the interface; E4 builds one
// chip::Filter per model and evaluates its response in dB. The shape is the contract's: the filters are prepared when the
// page is built and when the rate changes; ONE update per input change computes the linear parts (setVariation, setCutoff,
// setResonance, setMode, then Filter::linearPart() once); the picture then reads its 321 points from them.

#include "bside/params/PartParamList.h"

namespace bs::ui::model
{
class ChipFilterResponse
{
public:
    /** ResponseCurveView's number of points. */
    static constexpr int kPoints = 321;

    /** The internal rate (UiFeed::internalRate), when the page is built and when it changes (never per tick). */
    void prepare (double internalRate);
    /** Once per change of an input: the part's filter settings and `cutoffRegister`, the engine's effCutoff at rest
        (hostInputsAtRest cutoff plus the cutoff offset, clamped and rounded as ProgramEngine::effCutoff). Computes both
        models' linear parts (the main one is the part's own model, the dashed one the other model). Message thread. */
    void update (const PartParams& params, double cutoffRegister);
    /** Magnitude in dB at `hz` from the last update: the part's own model, and the other model (the dashed curve). The stub
        answers 0 dB. */
    double mainDb (double hz) const;
    double otherDb (double hz) const;

private:
    double rate = 96000.0;
};
} // namespace bs::ui::model
