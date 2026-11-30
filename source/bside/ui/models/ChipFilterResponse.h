#pragma once

// Filter response model (docs/architecture.md 9.9.4.3). JUCE-free. One chip::Filter per model, prepared when the page is
// built and when the rate changes (never per tick); ONE update per change of an input sets variation, cutoff, resonance and
// mode, takes the filter's small-signal linear part at the operating point once (Filter::linearPartAt), and the picture
// then reads its 321 points from the two linear parts (|Filter::response| in dB). It is the chip filter's OWN response (the
// filter the voice runs), small-signal: Model A's distortion is not drawn.
//
// OPERATING POINT (Model A). Model A's outputs carry static functions of the low-pass state (a quintic, the band-pass
// output's cubic leak), and the voice's filter input is never centred on 0: every routed oscillator adds the voice DC and
// its envelope's DC (OutputStage "bus level"). A small signal around that level sees the functions' slope THERE, not at 0
// (measured through the processor: linearised at 0 the curve is off by up to 6 dB in the band and combined modes; at
// the level below it agrees within the tolerance of the sound test, FilterChipTests.cpp). The level is the filter input's
// static value for ONE note held at rest (as every picture of 9.9.4 uses inputs at rest): hostInputsAtRest (params, 60, 1.0)'s
// routing, waves and sustain levels; voiceDc (A) per routed oscillator plus envelopeDc (A) x the envelope converter's value
// at its sustain level for each routed oscillator that sounds (wave not Off: its gate follows the note). Not drawn: the
// audio's own level (a loud or resonant signal bends the curve further), several notes in Shared, the table's lanes.

#include "bside/chip/Filter.h"
#include "bside/params/PartParamList.h"

#include <array>

namespace bs::ui::model
{
class ChipFilterResponse
{
public:
    /** ResponseCurveView's number of points. */
    static constexpr int kPoints = 321;
    /** What a magnitude of zero (mode Off) reads as. */
    static constexpr double kFloorDb = -120.0;

    ChipFilterResponse();

    /** The cutoff the engine uses for a note at rest (ProgramEngine::effCutoff at rest): hostInputsAtRest (params, 60, 1.0)'s
        cutoff plus the cutoff offset (`macro.cutoff_offset`, map::cutoffOffsetRegister), clamped 0 ... 2047, rounded half up
        in Authentic resolution. The table's filter lane is not included (it changes over time). */
    static double effectiveCutoff (const PartParams& params) noexcept;
    /** The cutoff parameter's own frequency (Hz at resonance 0, no offset): where the handle is drawn. */
    static double parameterHz (const PartParams& params) noexcept;
    /** Model A's operating point (see "OPERATING POINT"): the filter input's static level, in the filter's input units,
        for one note held at rest with these parameters. */
    static double operatingPoint (const PartParams& params) noexcept;
    /** The chip::Model of `chip.model`'s choice. */
    static vs::bside::chip::Model modelOf (int choice) noexcept { return choice == 0 ? vs::bside::chip::Model::A : vs::bside::chip::Model::B; }

    /** The internal rate (UiFeed::internalRate), when the page is built and when it changes (never per tick). */
    void prepare (double internalRate);
    /** Once per change of an input: the part's filter settings and the cutoff register in force. Computes both models'
        linear parts (the main one is the part's own model, the dashed one the other model at the same cutoff, resonance
        and mode; Model A at variation 50 % when it is the other one), Model A's at `operatingPoint (params)` in both roles
        (Model B is linear: no operating point). Message thread. */
    void update (const PartParams& params, double cutoffRegister);
    /** update with `effectiveCutoff (params)`. */
    void update (const PartParams& params) { update (params, effectiveCutoff (params)); }

    /** Magnitude in dB at `hz` from the last update: the part's own model, and the other model (the dashed curve). */
    double mainDb (double hz) const noexcept;
    double otherDb (double hz) const noexcept;

    /** How many updates ran (tests: the picture is recomputed only when an input changed) and what the last one used. */
    int updates() const noexcept { return updateCount; }
    double rate() const noexcept { return sampleRate; }
    double cutoffUsed() const noexcept { return cutoffReg; }
    double operatingPointUsed() const noexcept { return opPoint; }
    vs::bside::chip::Model mainModel() const noexcept { return own; }
    const vs::bside::chip::Filter::Linear& mainLinear() const noexcept { return lin[own == vs::bside::chip::Model::A ? 0 : 1]; }
    const vs::bside::chip::Filter::Linear& otherLinear() const noexcept { return lin[own == vs::bside::chip::Model::A ? 1 : 0]; }

private:
    double dbOf (const vs::bside::chip::Filter::Linear& l, double hz) const noexcept;

    std::array<vs::bside::chip::Filter, 2> filters; // [0] Model A, [1] Model B
    std::array<vs::bside::chip::Filter::Linear, 2> lin {};
    vs::bside::chip::Model own = vs::bside::chip::Model::B;
    double sampleRate = 96000.0;
    double cutoffReg = 0.0, opPoint = 0.0;
    int updateCount = 0;
};
} // namespace bs::ui::model
