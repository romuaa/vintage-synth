#pragma once

// Filter response model (docs/architecture.md 9.9.4.3). JUCE-free. STUB (E1c): declares the interface; E4 builds one
// chip::Filter per model and evaluates its response in dB.

#include "bside/params/PartParamList.h"

namespace bs::ui::model
{
class ChipFilterResponse
{
public:
    /** The internal rate (UiFeed::internalRate), when the page is built and when it changes. */
    void prepare (double internalRate);
    /** The magnitude in dB at `hz` for the part's current filter settings; `otherModel`: the other chip model at the same
        setting (the dashed curve). Message thread only. The stub answers 0 dB. */
    double magnitudeDb (const PartParams& params, double hz, bool otherModel) const;

private:
    double rate = 96000.0;
};
} // namespace bs::ui::model
