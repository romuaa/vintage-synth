// The cutoff text of docs/architecture.md 9.9.5 (step E2): value -> text for both models and variations 0, 50, 100 %, the unit
// boundaries, text -> value -> text for every register, the typed forms and their order, hostile input, an unbound parameter,
// two processors, another thread. The cutoffRegisterForHz tests are CutoffRegisterTests.cpp (E1c).
//
// Decisions made here (they are in the report for the decision log): "." and "," are both the decimal mark ("2,4 kHz" is
// 2.4 kHz); there are no thousands separators ("1,000" is 1.0); a unit is "hz", "khz" or "k" (any case, spaces allowed
// between number and unit; "k" must not be followed by a letter); text naming nan or inf, and a non-finite number, give the
// default; a negative register or frequency is limited to 0.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bside/PluginProcessor.h"
#include "bside/chip/Filter.h"
#include "bside/params/CutoffText.h"
#include "bside/params/PartMappings.h"

#include <atomic>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <limits>
#include <array>
#include <clocale>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

using vs::bside::chip::Filter;
using vs::bside::chip::Model;
using Catch::Approx;

namespace
{
constexpr Model kModels[] { Model::A, Model::B };
constexpr double kVariations[] { 0.0, 0.5, 1.0 };

/** A cutoff parameter on its own atomics, as the processor binds it. */
struct Cutoff
{
    std::atomic<float> model, variationPercent;
    bs::CutoffParameter p;
    Cutoff (Model m, double variation01)
        : model (m == Model::A ? 0.0f : 1.0f), variationPercent (static_cast<float> (variation01 * 100.0)),
          p (juce::ParameterID { "test.filter.cutoff", 1 }, "Cutoff", juce::NormalisableRange<float> (0.0f, 2047.0f), 1024.0f)
    {
        p.bind (&model, &variationPercent);
    }
    /** The value the parameter really holds for a register passed through its normalised form (float maths of the range). */
    double exact (double reg) const { return static_cast<double> (p.convertFrom0to1 (p.convertTo0to1 (static_cast<float> (reg)))); }
    juce::String text (double reg) const { return p.getText (p.convertTo0to1 (static_cast<float> (reg)), 100); }
    float reg (const juce::String& t) const { return p.convertFrom0to1 (p.getValueForText (t)); }
};

float defaultOf (const bs::CutoffParameter& p) { return static_cast<const juce::AudioProcessorParameter&> (p).getDefaultValue(); }

/** The unit chosen after rounding, written out independently of the implementation (integer maths on the rounded values). */
juce::String expectedHzText (double hz)
{
    const double whole = std::round (hz);
    if (whole < 1000.0)
        return juce::String (static_cast<int> (whole)) + " Hz";
    const double k2 = std::round (hz / 10.0) / 100.0;
    if (k2 < 10.0)
        return juce::String (k2, 2) + " kHz";
    return juce::String (std::round (hz / 100.0) / 10.0, 1) + " kHz";
}
} // namespace

TEST_CASE ("Cutoff text: value to text is the curve's Hz, then the register in parentheses", "[cutoff][bside-ui]")
{
    for (const auto m : kModels)
        for (const double var : kVariations)
        {
            Cutoff c (m, var);
            for (const int v : { 0, 1, 100, 383, 384, 1024, 1100, 1500, 2047 })
            {
                const double hz = Filter::cutoffCurveHz (m, c.exact (v), var);
                INFO ("model " << static_cast<int> (m) << " variation " << var << " register " << v << " hz " << hz);
                CHECK (c.text (v) == expectedHzText (hz) + " (" + juce::String (v) + ")");
            }
        }
    Cutoff b (Model::B, 0.5);
    CHECK (b.text (1100).endsWith (" (1100)"));
    CHECK (b.text (1100.4).endsWith (" (1100)"));
    CHECK (b.text (1100.6).endsWith (" (1101)"));
    // Between two registers the Hz are those of the exact value (the engine plays fractional registers in Smooth resolution);
    // only the number in parentheses is rounded.
    for (const auto m : kModels)
        for (const double reg : { 144.46, 511.75, 1100.4, 1100.6, 1500.25, 2046.9 })
        {
            Cutoff c (m, 0.5);
            INFO ("model " << static_cast<int> (m) << " register " << reg);
            CHECK (c.text (reg) == expectedHzText (Filter::cutoffCurveHz (m, c.exact (reg), 0.5)) + " (" + juce::String (static_cast<int> (std::floor (c.exact (reg) + 0.5))) + ")");
        }
    // A typed frequency shows that frequency again, not the Hz of a neighbouring integer register ("1 kHz" on Model B is register 144.46).
    {
        const float typed = b.reg ("1 kHz");
        CHECK (typed != Approx (std::round (typed)).margin (0.01));
        CHECK (b.text (typed).startsWith ("1.00 kHz"));
    }
    // The parentheses round half UP (the engine's Authentic resolution does), at exact halves.
    {
        Cutoff c (Model::B, 0.5);
        int exactHalves = 0;
        for (int k = 0; k < 2047; ++k)
        {
            const float n = (static_cast<float> (k) + 0.5f) / 2047.0f;
            const double v = static_cast<double> (c.p.convertFrom0to1 (n));
            const int expected = static_cast<int> (std::floor (v + 0.5));
            INFO ("k " << k << " v " << v);
            CHECK (c.p.getText (n, 100).endsWith (" (" + juce::String (expected) + ")"));
            if (std::fabs (v - (static_cast<double> (k) + 0.5)) < 1.0e-12) // exact halves only
            {
                ++exactHalves;
                CHECK (c.p.getText (n, 100).endsWith (" (" + juce::String (k + 1) + ")"));
            }
        }
        CHECK (exactHalves > 100);
    }
}

TEST_CASE ("Cutoff text: the unit is chosen after rounding (boundaries 999.5 Hz and 9.995 kHz)", "[cutoff][bside-ui]")
{
    // Find registers on Model B whose curve straddles the boundaries and check the rounding on the text of the real curve; the
    // pure rounding rule is checked with synthetic values through a parameter whose curve we do not control by using the
    // neighbours of each boundary in the real curve (non-flat on Model B above its bottom).
    Cutoff c (Model::B, 0.5);
    auto firstAtOrAbove = [&] (double hz) {
        for (int v = 0; v <= 2047; ++v)
            if (Filter::cutoffCurveHz (Model::B, v, 0.5) >= hz)
                return v;
        return 2047;
    };
    for (const double boundary : { 999.5, 9995.0 })
        for (int d = -3; d <= 3; ++d)
        {
            const int v = firstAtOrAbove (boundary) + d;
            const double hz = Filter::cutoffCurveHz (Model::B, c.exact (v), 0.5);
            INFO ("boundary " << boundary << " register " << v << " hz " << hz);
            CHECK (c.text (v) == expectedHzText (hz) + " (" + juce::String (v) + ")");
        }
    // The rule itself, independent of the curve: the expectation helper is checked against literal cases.
    CHECK (expectedHzText (999.4) == "999 Hz");
    CHECK (expectedHzText (999.6) == "1.00 kHz");
    CHECK (expectedHzText (9994.0) == "9.99 kHz");
    CHECK (expectedHzText (9996.0) == "10.0 kHz");
    CHECK (expectedHzText (14600.0) == "14.6 kHz");
    // And the implementation at the same literals, through Model B's flat bottom value and its top.
    CHECK (c.text (0).startsWith (juce::String (static_cast<int> (std::round (Filter::cutoffCurveHz (Model::B, 0, 0.5)))) + " Hz"));
    CHECK (c.text (2047).contains (" kHz ("));
}

TEST_CASE ("Cutoff text: text to value to text returns the same register for all 2048 registers", "[cutoff][bside-ui]")
{
    for (const auto m : kModels)
        for (const double var : kVariations)
        {
            Cutoff c (m, var);
            int bad = 0;
            for (int v = 0; v <= 2047; ++v)
            {
                const auto t = c.text (v);
                const float back = c.reg (t);
                // the register reads back (within the float maths of the range), and shows the same text again
                if (std::fabs (back - static_cast<float> (v)) > 1.0e-3f || c.text (std::round (back)) != t)
                {
                    if (bad++ < 5)
                        FAIL_CHECK ("model " << static_cast<int> (m) << " variation " << var << " register " << v << " text '" << t << "' gave " << back);
                }
            }
            CHECK (bad == 0);
        }
}

TEST_CASE ("Cutoff text: the typed forms and their order", "[cutoff][bside-ui]")
{
    Cutoff c (Model::B, 0.5);
    const auto hzReg = [&] (double hz) { return static_cast<float> (bs::map::cutoffRegisterForHz (Model::B, 0.5, hz)); };
    CHECK (c.reg ("(1100)") == Approx (1100.0f));
    CHECK (c.reg ("2.41 kHz (1100)") == Approx (1100.0f)); // the parentheses win over the frequency
    CHECK (c.reg ("1 Hz (1100)") == Approx (1100.0f));
    CHECK (c.reg ("( 77 )") == Approx (77.0f));
    CHECK (c.reg ("1100") == Approx (1100.0f)); // a bare number is a register
    CHECK (c.reg ("  1100  ") == Approx (1100.0f));
    CHECK (c.reg ("2400") == Approx (2047.0f));  // a register, clamped
    CHECK (c.reg ("2400 Hz") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2.4 kHz") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2.4k") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2.4 K") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2.4KHZ") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("  2.4   kHz  ") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2400hz") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2400 HZ") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2,4 kHz") == Approx (hzReg (2400.0))); // decimal comma
    CHECK (c.reg ("+2.4k") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2.4e3 Hz") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("cutoff 2.4 kHz") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2.4 kilo") == Approx (2.4f));           // "k" followed by a letter is no unit: a bare register
    CHECK (c.reg ("2400 mHz") == Approx (2047.0f));        // not a known unit: a bare register
    CHECK (c.reg ("1,000") == Approx (1.0f));              // no thousands separators
    CHECK (c.reg ("0 Hz") == Approx (0.0f));
    CHECK (c.reg ("20 kHz") == Approx (hzReg (20000.0)));
    CHECK (c.reg ("1000 kHz") == Approx (2047.0f));        // above every code
    // The frequency reads back to a register whose own Hz is at or above it, within 0.1 % where it is reached.
    const float r = c.reg ("2.4 kHz");
    CHECK (Filter::cutoffCurveHz (Model::B, r, 0.5) == Approx (2400.0).epsilon (0.001));
}

TEST_CASE ("Cutoff text: empty, hostile and out-of-range input", "[cutoff][bside-ui]")
{
    Cutoff c (Model::A, 0.5);
    for (const char* t : { "", " ", "abc", "Hz", "kHz", "()", "(abc)", "nan", "NaN", "-nan", "nan(0x1)", "inf", "-inf", "Infinity",
                           "1e999", "1e999 Hz", "(1e999)", "1e999 kHz", "9999999999999999999999999999999999999999999999999999", "1e-999 inf",
                           "- ", "1e", "." , ",", "1e+", "kHz 5 nan" })
    {
        INFO ("text '" << t << "'");
        const float v = c.p.getValueForText (t);
        CHECK (std::isfinite (v));
        CHECK (v >= 0.0f);
        CHECK (v <= 1.0f);
    }
    for (const char* t : { "", "abc", "nan", "-nan", "nan(0x1)", "5 nan", "1000 Hz inf", "inf", "Infinity", "1e999", "1e999 Hz", "(1e999)", "()", "Hz" })
    {
        INFO ("text '" << t << "'");
        CHECK (c.p.getValueForText (t) == Approx (defaultOf (c.p)));
    }
    CHECK (c.reg ("-5") == Approx (0.0f));
    CHECK (c.reg ("-5 Hz") == Approx (0.0f));
    CHECK (c.reg ("(-3)") == Approx (0.0f));
    CHECK (c.reg ("(5000)") == Approx (2047.0f));
    CHECK (c.reg ("1e-999") == Approx (0.0f));    // underflows to a register of 0
    CHECK (c.reg ("0.0001 Hz") == Approx (0.0f));
    // Not text a host sends, but getText must be total as well.
    CHECK (c.p.getText (-1.0f, 100).isNotEmpty());
    CHECK (c.p.getText (2.0f, 100) == c.p.getText (1.0f, 100));
    CHECK (c.p.getText (std::numeric_limits<float>::quiet_NaN(), 100) == c.p.getText (0.0f, 100));
}

TEST_CASE ("Cutoff text: Model A, where the curve falls back, gives the lowest register reaching a frequency", "[cutoff][bside-ui]")
{
    Cutoff c (Model::A, 0.5);
    // Find a fall-back: a register whose Hz is lower than the one before it.
    int fall = -1;
    for (int v = 1; v <= 2047 && fall < 0; ++v)
        if (Filter::cutoffCurveHz (Model::A, v, 0.5) < Filter::cutoffCurveHz (Model::A, v - 1, 0.5))
            fall = v;
    REQUIRE (fall > 0);
    // The text of the register BEFORE the fall, as a frequency (without the parentheses), reads back to a register at or below it,
    // never to a later register that merely shows a similar Hz.
    const int before = fall - 1;
    const auto full = c.text (before);
    const auto hzOnly = full.upToFirstOccurrenceOf (" (", false, false);
    const float typed = c.reg (hzOnly);
    CHECK (typed <= static_cast<float> (before) + 1.0e-3f);
    // The register after the fall reaches (nearly) the same Hz; the lowest register reaching it is not the later one.
    const auto later = c.text (fall + 1).upToFirstOccurrenceOf (" (", false, false);
    CHECK (c.reg (later) <= static_cast<float> (fall + 1));
    // The register in parentheses is exact where the Hz is ambiguous.
    for (int v = fall - 2; v <= fall + 2; ++v)
        CHECK (c.reg (c.text (v)) == Approx (static_cast<float> (v)));
    // Every register: the Hz-only reading is the LOWEST register reaching the typed frequency (F23): no register below it
    // reaches the frequency (checked against a running maximum of the curve, which does not use cutoffRegisterForHz), and
    // the register itself does (within the bisection's precision).
    double runningMax[2048];
    for (int v = 0; v <= 2047; ++v)
        runningMax[v] = std::max (v > 0 ? runningMax[v - 1] : 0.0, Filter::cutoffCurveHz (Model::A, v, 0.5));
    int wrong = 0;
    for (int v = 0; v <= 2047; ++v)
    {
        const auto hzText = c.text (v).upToFirstOccurrenceOf (" (", false, false);
        const double typedHz = hzText.getDoubleValue() * (hzText.endsWith ("kHz") ? 1000.0 : 1.0);
        const int r = static_cast<int> (std::floor (c.reg (hzText)));
        const bool lowest = r == 0 || runningMax[r - 1] < typedHz;
        const bool reaches = Filter::cutoffCurveHz (Model::A, c.reg (hzText), 0.5) >= typedHz * 0.999 || r >= 2047 || r == 0;
        if (! lowest || ! reaches)
            ++wrong;
    }
    CHECK (wrong == 0);
}

TEST_CASE ("Cutoff text: an unbound parameter is Model B at 50 %", "[cutoff][bside-ui]")
{
    bs::CutoffParameter p (juce::ParameterID { "test.filter.cutoff", 1 }, "Cutoff", juce::NormalisableRange<float> (0.0f, 2047.0f), 1024.0f);
    REQUIRE_FALSE (p.isBound());
    const double hz = Filter::cutoffCurveHz (Model::B, static_cast<double> (p.convertFrom0to1 (p.convertTo0to1 (1100.0f))), 0.5);
    CHECK (p.getText (p.convertTo0to1 (1100.0f), 100) == expectedHzText (hz) + " (1100)");
    CHECK (p.convertFrom0to1 (p.getValueForText ("(1100)")) == Approx (1100.0f));
    CHECK (p.convertFrom0to1 (p.getValueForText ("2.4 kHz")) == Approx (static_cast<float> (bs::map::cutoffRegisterForHz (Model::B, 0.5, 2400.0))));
    CHECK (p.getText (defaultOf (p), 100) == expectedHzText (Filter::cutoffCurveHz (Model::B, static_cast<double> (p.convertFrom0to1 (defaultOf (p))), 0.5)) + " (1024)");
}

TEST_CASE ("Cutoff text: two processors with different models show different texts (no static state)", "[cutoff][bside-ui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor a, b;
    auto set = [] (bs::BSideProcessor& proc, const juce::String& id, float plain) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getState().getParameter (id));
        REQUIRE (p != nullptr);
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
    };
    set (a, "lower.chip.model", 0.0f);
    set (b, "lower.chip.model", 1.0f);
    set (a, "lower.chip.variation", 20.0f);
    set (b, "lower.chip.variation", 90.0f);
    auto* ca = dynamic_cast<bs::CutoffParameter*> (a.getState().getParameter ("lower.filter.cutoff"));
    auto* cb = dynamic_cast<bs::CutoffParameter*> (b.getState().getParameter ("lower.filter.cutoff"));
    REQUIRE (ca != nullptr);
    REQUIRE (cb != nullptr);
    REQUIRE (ca->isBound());
    const float n = ca->convertTo0to1 (1500.0f);
    const double v1500 = static_cast<double> (ca->convertFrom0to1 (n));
    CHECK (ca->getText (n, 100) == expectedHzText (Filter::cutoffCurveHz (Model::A, v1500, 0.2)) + " (1500)");
    CHECK (cb->getText (n, 100) == expectedHzText (Filter::cutoffCurveHz (Model::B, v1500, 0.9)) + " (1500)");
    CHECK (ca->getText (n, 100) != cb->getText (n, 100));
    // the upper part follows its own model and variation
    set (a, "upper.chip.model", 1.0f);
    auto* ua = dynamic_cast<bs::CutoffParameter*> (a.getState().getParameter ("upper.filter.cutoff"));
    REQUIRE (ua != nullptr);
    CHECK (ua->getText (n, 100) == expectedHzText (Filter::cutoffCurveHz (Model::B, v1500, 0.5)) + " (1500)");
    CHECK (ca->getText (n, 100) != ua->getText (n, 100));
    // typed text follows the model too
    CHECK (ca->convertFrom0to1 (ca->getValueForText ("2 kHz")) != Approx (cb->convertFrom0to1 (cb->getValueForText ("2 kHz"))));
    CHECK (ca->convertFrom0to1 (ca->getValueForText ("(1500)")) == Approx (1500.0f));
}

TEST_CASE ("Cutoff text: reading the text from another thread while the model changes gives the text of one of the models", "[cutoff][bside-ui]")
{
    // The writer runs for as long as the reader does (it stops only after the reader is done), so reads can meet writes. Each
    // text must equal the text of one of the four (model, variation) combinations the writer cycles through (the reader loads
    // the two atomics separately). A data race itself is only caught by the sanitizer builds (the tsan-like ASan/UBSan steps
    // of preflight); this test catches a text built from torn or stale static state.
    // Scheduling: the test never assumes the writer got its turn. The reader first waits until the writer has written, then
    // reads at least kIterations times and goes on until the writer has made more than kMinWrites writes and a register was
    // read with two different texts (twoTextsForOneRegister: in practice only a model change gives one register two texts),
    // or the time limit is hit (a failure with a message, not a hang).
    using Clock = std::chrono::steady_clock;
    constexpr double kVariations2[] { 0.0, 1.0 };
    constexpr int kRegisters = 64, kIterations = 40000;
    constexpr std::int64_t kMinWrites = 100;
    constexpr auto kLimit = std::chrono::seconds (10);
    std::array<std::array<std::array<juce::String, kRegisters>, 2>, 2> expected; // [model][variation index][register slot]
    for (int m = 0; m < 2; ++m)
        for (int vi = 0; vi < 2; ++vi)
        {
            Cutoff c (m == 0 ? Model::A : Model::B, kVariations2[vi]);
            for (int r = 0; r < kRegisters; ++r)
                expected[static_cast<size_t> (m)][static_cast<size_t> (vi)][static_cast<size_t> (r)] = c.text (r * 32);
        }
    Cutoff c (Model::A, 0.0);
    std::atomic<bool> readerDone { false };
    std::atomic<int> bad { 0 };
    std::atomic<std::int64_t> writes { 0 }; // 64-bit: the writer makes hundreds of millions of writes a second
    std::thread writer ([&] {
        std::int64_t i = 0;
        while (! readerDone.load())
        {
            c.model.store (static_cast<float> (i & 1));
            c.variationPercent.store ((i & 2) != 0 ? 100.0f : 0.0f);
            ++i;
            writes.store (i);
            if (i < 1000)
                std::this_thread::yield(); // lets a single-core or loaded machine switch back to the reader early on
        }
    });
    // Stops and joins the writer on every way out of the test, also when the code under test throws (a joinable
    // std::thread that is destroyed ends the process).
    struct WriterGuard
    {
        std::atomic<bool>& stop;
        std::thread& thread;
        ~WriterGuard()
        {
            stop = true;
            if (thread.joinable())
                thread.join();
        }
    } writerGuard { readerDone, writer };
    const auto deadline = Clock::now() + kLimit;
    bool timedOut = false;
    while (writes.load() == 0 && ! timedOut)
    {
        std::this_thread::yield();
        timedOut = Clock::now() > deadline;
    }
    int reads = 0;
    bool twoTextsForOneRegister = false; // two different texts for one register; in practice this needs a model change
    std::array<juce::String, kRegisters> firstText;
    while (! timedOut && (reads < kIterations || writes.load() <= kMinWrites || ! twoTextsForOneRegister))
    {
        const int r = reads % kRegisters;
        const auto t = c.text (r * 32);
        bool ok = false;
        for (int m = 0; m < 2; ++m)
            for (int vi = 0; vi < 2; ++vi)
                ok = ok || t == expected[static_cast<size_t> (m)][static_cast<size_t> (vi)][static_cast<size_t> (r)];
        if (! ok)
            ++bad;
        const float v = c.p.getValueForText (t);
        if (! std::isfinite (v) || v < 0.0f || v > 1.0f)
            ++bad;
        auto& first = firstText[static_cast<size_t> (r)];
        if (first.isEmpty())
            first = t;
        else if (t != first)
            twoTextsForOneRegister = true;
        ++reads;
        if ((reads & 255) == 0)
        {
            std::this_thread::yield(); // give the writer a turn on a busy machine
            timedOut = Clock::now() > deadline;
        }
    }
    readerDone = true;
    writer.join(); // the guard does the same if an exception gets here first, and does nothing once the thread is joined
    INFO ("reads " << reads << ", writes " << writes.load() << ", writer wait/limit " << kLimit.count() << " s");
    if (timedOut)
        FAIL ("the writer thread did not make enough writes with enough reads within the time limit (a scheduling problem or a stuck test)");
    CHECK (bad.load() == 0);
    // The next three checks only restate the loop's exit condition (without a time-out the loop ends only when they hold).
    // The checks that catch a defect are the time-limit FAIL above and bad == 0.
    CHECK (reads >= kIterations);
    CHECK (writes.load() > kMinWrites);   // the writer really ran during the reads
    CHECK (twoTextsForOneRegister);       // two different texts for one register were read; in practice this needs a model change
}

TEST_CASE ("Cutoff text: more units, parentheses with a unit, space-grouped thousands, other space characters", "[cutoff][bside-ui]")
{
    Cutoff c (Model::B, 0.5);
    const auto hzReg = [&] (double hz) { return static_cast<float> (bs::map::cutoffRegisterForHz (Model::B, 0.5, hz)); };
    // the words
    CHECK (c.reg ("2400 hertz") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2400 Hertz") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2.4 kilohertz") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("2.4 KILOHERTZ") == Approx (hzReg (2400.0)));
    // a unit inside the parentheses makes a frequency; a bare number in them stays a register
    CHECK (c.reg ("(2.4 kHz)") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("(2400 Hz)") == Approx (hzReg (2400.0)));
    CHECK (c.reg ("(2400)") == Approx (2047.0f));
    CHECK (c.reg ("(1100)") == Approx (1100.0f));
    // space-grouped thousands before a unit: one space (or one of the space characters), exactly three digits
    CHECK (c.reg ("12 000 Hz") == Approx (hzReg (12000.0)));
    CHECK (c.reg ("12 000 kHz") == Approx (2047.0f));          // 12 000 kHz is above every code
    CHECK (c.reg ("1 000 Hz") == Approx (hzReg (1000.0)));
    CHECK (c.reg ("1 234 567 Hz") == Approx (2047.0f));
    CHECK (c.reg (juce::String::fromUTF8 ("12\xe2\x80\xaf" "000 Hz")) == Approx (hzReg (12000.0))); // narrow no-break space
    CHECK (c.reg (juce::String::fromUTF8 ("12\xc2\xa0" "000 Hz")) == Approx (hzReg (12000.0)));       // no-break space
    CHECK (c.reg ("12 00 Hz") == Approx (12.0f));      // not exactly three digits: no unit follows 12, a bare register
    CHECK (c.reg ("12 0000 Hz") == Approx (12.0f));
    CHECK (c.reg ("12  000 Hz") == Approx (12.0f));    // two spaces
    CHECK (c.reg ("12 000") == Approx (12.0f));               // nothing like that for a bare number
    CHECK (c.reg ("12,000 Hz") == Approx (hzReg (12.0)));     // no comma thousands separator: 12.000 Hz
    CHECK (c.reg ("2,400 Hz") == Approx (hzReg (2.4)));
    // documented oddities: "12k5" is 12 kHz (the unit ends the number), "5 MHz" is the bare register 5 (unknown unit)
    CHECK (c.reg ("12k5") == Approx (hzReg (12000.0)));
    CHECK (c.reg ("5 MHz") == Approx (5.0f));
    // space characters between number and unit
    CHECK (c.reg (juce::String::fromUTF8 ("1\xc2\xa0" "kHz")) == Approx (hzReg (1000.0)));
    CHECK (c.reg (juce::String::fromUTF8 ("1\xe2\x80\xaf" "kHz")) == Approx (hzReg (1000.0)));
    CHECK (c.reg (juce::String::fromUTF8 ("1\xe2\x80\x89" "kHz")) == Approx (hzReg (1000.0)));
    CHECK (c.reg ("1\tkHz") == Approx (hzReg (1000.0)));
    // a non-ASCII letter is no ASCII letter: "1 k" followed by e-acute is still a kHz value
    CHECK (c.reg (juce::String::fromUTF8 ("1 k\xc3\xa9")) == Approx (hzReg (1000.0)));
}

TEST_CASE ("Cutoff text: the same text gives the same value under the C locale and a UTF-8 locale", "[cutoff][bside-ui][serial]")
{
    Cutoff c (Model::B, 0.5);
    const juce::String texts[] { "1 kHz", juce::String::fromUTF8 ("1\xc2\xa0" "kHz"), juce::String::fromUTF8 ("1\xe2\x80\xaf" "kHz"),
                                 juce::String::fromUTF8 ("1\xe2\x80\x89" "kHz"), juce::String::fromUTF8 ("12\xc2\xa0" "000 Hz"),
                                 "2,4 kHz", "2.4k", "KHZ", "(1100)", "2.4 KILOHERTZ", juce::String::fromUTF8 ("1 k\xc3\xa9"),
                                 juce::String::fromUTF8 ("\xc3\x89 12 hz") };
    const std::string saved = std::setlocale (LC_CTYPE, nullptr);
    std::vector<float> inC;
    std::setlocale (LC_CTYPE, "C");
    for (const auto& t : texts)
        inC.push_back (c.reg (t));
    CHECK (inC[1] == Approx (c.reg ("1 kHz")));
    CHECK (inC[2] == Approx (c.reg ("1 kHz")));
    CHECK (inC[3] == Approx (c.reg ("1 kHz")));
    for (const char* name : { "en_US.UTF-8", "C.UTF-8", "de_DE.UTF-8" })
        if (std::setlocale (LC_CTYPE, name) != nullptr)
        {
            INFO ("locale " << name);
            for (size_t i = 0; i < std::size (texts); ++i)
                CHECK (c.reg (texts[i]) == Approx (inC[i]));
        }
    std::setlocale (LC_CTYPE, saved.c_str());
}

TEST_CASE ("Cutoff text: input longer than 256 characters gives the default, quickly", "[cutoff][bside-ui]")
{
    Cutoff c (Model::B, 0.5);
    const auto def = defaultOf (c.p);
    CHECK (c.p.getValueForText (juce::String::repeatedString ("1", 256)) != Approx (def)); // 256 digits: still scanned (a huge number)
    CHECK (c.p.getValueForText (juce::String::repeatedString ("1", 257)) == Approx (def));
    CHECK (c.p.getValueForText ("1100 Hz " + juce::String::repeatedString (" ", 300)) == Approx (def));
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 20; ++i)
        CHECK (c.p.getValueForText (juce::String::repeatedString ("9", 200000) + " kHz") == Approx (def));
    CHECK (juce::Time::getMillisecondCounterHiRes() - t0 < 500.0);
}
