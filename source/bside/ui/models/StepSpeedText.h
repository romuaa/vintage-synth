#pragma once

// The step speed sentences and figures (docs/architecture.md 9.9.8, 9.9.3.5). JUCE-free. STUB (E1c): declares the inputs and
// the three texts; E5 writes the figures from engine::tickPeriodCycles, E7 calls the Play and Browser lines.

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

/** The sentence under the Step speed switch (the Table page; 9.9.8's table). The stub returns the mode's caption. */
std::string stepSpeedSentence (const StepSpeed& speed);
/** The Play page's line per part, with the figures and the milliseconds: "Fixed rate, 50.1 per second (20.0 ms)",
    "Free rate, 30.0 per second (33.3 ms)", "Follow tempo, 12 per beat (25.6 per second at 128 bpm)", "No table". */
std::string stepSpeedPlayLine (const StepSpeed& speed);
/** The Browser's line for a stored program (9.9.3.5): no milliseconds, and no figures under Follow tempo (a stored program
    has no defined tempo): "Fixed rate, 50.1 per second", "Free rate, 30.0 per second", "Follow tempo, 12 per beat",
    "No table". */
std::string stepSpeedBrowserLine (const StepSpeed& speed);
} // namespace bs::ui::model
