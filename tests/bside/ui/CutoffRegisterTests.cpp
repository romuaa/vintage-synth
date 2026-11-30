// cutoffRegisterForHz (docs/architecture.md 9.9.5, step E1c: the function only; the text functions are E2) and the
// CutoffParameter binding: the register whose cutoff is a frequency, the LOWEST value reaching it, over a curve that is not
// monotonic (Model A falls back at code multiples of 32 from 480 on and at 383 -> 384).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bside/PluginProcessor.h"
#include "bside/params/CutoffText.h"
#include "bside/params/PartMappings.h"

#include <cmath>
#include <limits>

using vs::bside::chip::Filter;
using vs::bside::chip::Model;
using Catch::Approx;

namespace
{
constexpr Model kModels[] { Model::A, Model::B };
constexpr double kVariations[] { 0.0, 0.5, 1.0 };

double curve (Model m, double v, double variation) { return Filter::cutoffCurveHz (m, v, variation); }
} // namespace

TEST_CASE ("cutoffRegisterForHz: below the curve's value at 0 the answer is 0, above every code it is 2047", "[cutoff][bside-ui]")
{
    for (const auto m : kModels)
        for (const double var : kVariations)
        {
            INFO ("model " << static_cast<int> (m) << " variation " << var);
            CHECK (bs::map::cutoffRegisterForHz (m, var, 0.0) == Approx (0.0));
            CHECK (bs::map::cutoffRegisterForHz (m, var, 1.0e-3) == Approx (0.0));
            CHECK (bs::map::cutoffRegisterForHz (m, var, curve (m, 0.0, var)) == Approx (0.0)); // exactly the value at 0: register 0
            CHECK (bs::map::cutoffRegisterForHz (m, var, -5.0) == Approx (0.0));
            CHECK (bs::map::cutoffRegisterForHz (m, var, std::numeric_limits<double>::quiet_NaN()) == Approx (0.0));
            CHECK (bs::map::cutoffRegisterForHz (m, var, 1.0e9) == Approx (2047.0));
            CHECK (bs::map::cutoffRegisterForHz (m, var, std::numeric_limits<double>::infinity()) == Approx (2047.0));
            double top = 0.0;
            for (int v = 0; v <= 2047; ++v)
                top = std::max (top, curve (m, static_cast<double> (v), var));
            CHECK (bs::map::cutoffRegisterForHz (m, var, top * 1.01) == Approx (2047.0));
        }
}

TEST_CASE ("cutoffRegisterForHz: non-decreasing in hz, and the curve at the answer is within 0.1 % of hz wherever hz is reached", "[cutoff][bside-ui]")
{
    for (const auto m : kModels)
        for (const double var : kVariations)
        {
            double top = 0.0;
            for (int v = 0; v <= 2047; ++v)
                top = std::max (top, curve (m, static_cast<double> (v), var));
            const double bottom = curve (m, 0.0, var);
            double previous = -1.0;
            for (int i = 0; i <= 600; ++i)
            {
                const double hz = bottom * std::pow (top / bottom, i / 600.0); // log-spaced over the reachable range
                const double r = bs::map::cutoffRegisterForHz (m, var, hz);
                INFO ("model " << static_cast<int> (m) << " variation " << var << " hz " << hz << " -> " << r);
                CHECK (r >= previous);
                CHECK (r >= 0.0);
                CHECK (r <= 2047.0);
                previous = r;
                CHECK (curve (m, r, var) == Approx (hz).epsilon (0.001));
                CHECK (curve (m, r, var) >= hz * (1.0 - 1.0e-9)); // the lowest register that reaches it, never short of it
            }
        }
}

TEST_CASE ("cutoffRegisterForHz (cutoffCurveHz (v)) <= v for every integer v: the lowest register wins where the curve falls back", "[cutoff][bside-ui]")
{
    int fallbacks = 0;
    for (const auto m : kModels)
        for (const double var : kVariations)
            for (int v = 0; v <= 2047; ++v)
            {
                const double hz = curve (m, static_cast<double> (v), var);
                const double r = bs::map::cutoffRegisterForHz (m, var, hz);
                INFO ("model " << static_cast<int> (m) << " variation " << var << " v " << v << " hz " << hz << " -> " << r);
                REQUIRE (r <= static_cast<double> (v));
                if (r < static_cast<double> (v) - 1.0)
                    ++fallbacks; // a higher register that a lower one already reached: the curve is not monotonic there
            }
    // Model A's curve does fall back (code multiples of 32 from 480 on); Model B's plateau at its bottom does too.
    CHECK (fallbacks > 0);
}

TEST_CASE ("cutoffRegisterForHz: the handle never jumps to a distant register where Model A falls back", "[cutoff][bside-ui]")
{
    // Walk the frequency up in small steps above the curve's low plateau (where many registers share nearly one frequency, the
    // lowest of them is the answer): the answer never decreases and never jumps by more than the curve's own steps.
    for (const double var : kVariations)
    {
        double previous = bs::map::cutoffRegisterForHz (Model::A, var, 400.0);
        for (double hz = 400.0; hz < 18000.0; hz *= 1.002)
        {
            const double r = bs::map::cutoffRegisterForHz (Model::A, var, hz);
            INFO ("variation " << var << " hz " << hz << " -> " << r << " after " << previous);
            REQUIRE (r >= previous);
            REQUIRE (r - previous < 64.0); // 0.2 % of frequency is far less than 64 codes on the curve above 400 Hz
            previous = r;
        }
    }
}

TEST_CASE ("CutoffParameter: both cutoff parameters are CutoffParameters bound to their own part's model and variation, per instance", "[cutoff][bside-ui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor a, b;
    for (auto* proc : { &a, &b })
        for (const char* part : { "lower.", "upper." })
        {
            auto* p = dynamic_cast<bs::CutoffParameter*> (proc->getState().getParameter (juce::String (part) + "filter.cutoff"));
            REQUIRE (p != nullptr);
            CHECK (p->isBound());
            CHECK (p->paramID == juce::String (part) + "filter.cutoff");
        }
    // The other float parameters are not.
    CHECK (dynamic_cast<bs::CutoffParameter*> (a.getState().getParameter ("lower.filter.key_follow")) == nullptr);

    auto set = [] (bs::BSideProcessor& p, const char* id, float plain) {
        auto* r = dynamic_cast<juce::RangedAudioParameter*> (p.getState().getParameter (id));
        r->setValueNotifyingHost (r->convertTo0to1 (plain));
    };
    set (a, "lower.chip.model", 0.0f);
    set (a, "lower.chip.variation", 25.0f);
    set (b, "lower.chip.model", 1.0f);
    set (b, "lower.chip.variation", 75.0f);
    auto* ca = dynamic_cast<bs::CutoffParameter*> (a.getState().getParameter ("lower.filter.cutoff"));
    auto* cb = dynamic_cast<bs::CutoffParameter*> (b.getState().getParameter ("lower.filter.cutoff"));
    CHECK (ca->currentModelAndVariation().model == 0);
    CHECK (ca->currentModelAndVariation().variationPercent == Approx (25.0));
    CHECK (cb->currentModelAndVariation().model == 1);
    CHECK (cb->currentModelAndVariation().variationPercent == Approx (75.0));
    // The upper part's cutoff reads the upper part's values, not the lower's.
    auto* cu = dynamic_cast<bs::CutoffParameter*> (a.getState().getParameter ("upper.filter.cutoff"));
    CHECK (cu->currentModelAndVariation().model == 1);
    CHECK (cu->currentModelAndVariation().variationPercent == Approx (50.0));
}

TEST_CASE ("CutoffParameter: unbound, it answers Model B and 50 %; its text is still the register value (E2 makes it Hz)", "[cutoff][bside-ui]")
{
    const juce::NormalisableRange<float> range { 0.0f, 2047.0f };
    bs::CutoffParameter unbound (juce::ParameterID { "test.cutoff", 1 }, "Cutoff", range, 1024.0f);
    CHECK_FALSE (unbound.isBound());
    CHECK (unbound.currentModelAndVariation().model == 1);
    CHECK (unbound.currentModelAndVariation().variationPercent == Approx (50.0));
}
