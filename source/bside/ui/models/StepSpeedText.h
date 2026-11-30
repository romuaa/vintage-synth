#pragma once

// The step speed sentences and figures (docs/architecture.md 9.9.8, 9.9.3.5). JUCE-free. The figures come from the function the
// part itself uses, engine::tickPeriodCycles, with the TickParams built exactly as Part::tickPeriod builds them; the sentences are
// written for a musician who does not know what a "tick" is (they say "step"). Used by the Table page (the sentence), the Play
// page (E7: the line with figures and milliseconds) and the Browser (E7: no milliseconds, no figures under Follow tempo).

#include <array>
#include <cstdint>
#include <string>

namespace bs::ui::model
{
struct StepSpeed
{
    int rate = 0;         // tick.rate choice: 0 Fixed rate (Frame), 1 Free rate (Free), 2 Follow tempo (Tempo)
    double freeHz = 50.0; // tick.free_hz
    int mult = 1;         // tick.mult 1 ... 8
    int sync = 2;         // tick.sync choice 0 ... 3 (6, 12, 24, 48 per beat)
    int clockChoice = 0;  // chip.clock choice 0 or 1
    double bpm = 120.0;   // the tempo (9.9.4.4); not meaningful for a stored program
    bool hostPlaying = false;
    bool hasTable = true;
};

/** chip.clock's two clocks (the same values as Part::kClockHz, which includes JUCE; a test pins them equal). */
inline constexpr std::array<std::uint32_t, 2> kStepSpeedClockHz { 985248u, 1022727u };

/** The numbers behind the sentences (all from engine::tickPeriodCycles). */
struct StepSpeedFigures
{
    std::uint32_t periodCycles = 0; // P: chip cycles per step
    std::uint32_t clockHz = 0;      // the chip clock of chip.clock
    double stepsPerSecond = 0.0;    // clockHz / P
    double msPerStep = 0.0;         // 1000 P / clockHz
    int perBeat = 0;                // tick.sync's steps per beat (6, 12, 24, 48)
};

/** P and the figures for `speed` (the tempo is used only under Follow tempo). */
StepSpeedFigures stepSpeedFigures (const StepSpeed& speed) noexcept;

/** The sentence under the Step speed switch (the Table page; 9.9.8's table). */
std::string stepSpeedSentence (const StepSpeed& speed);
/** The Play page's line per part, with the figures and the milliseconds: "Fixed rate, 50.1 per second (20.0 ms)",
    "Free rate, 30.0 per second (33.3 ms)", "Follow tempo, 12 per beat (25.6 per second at 128 bpm)", "No table". */
std::string stepSpeedPlayLine (const StepSpeed& speed);
/** The Browser's line for a stored program (9.9.3.5): no milliseconds, and no figures under Follow tempo (a stored program
    has no defined tempo): "Fixed rate, 50.1 per second", "Free rate, 30.0 per second", "Follow tempo, 12 per beat",
    "No table". */
std::string stepSpeedBrowserLine (const StepSpeed& speed);
} // namespace bs::ui::model
