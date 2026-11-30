#pragma once

// The step speed sentences and figures (docs/architecture.md 9.9.8). JUCE-free. STUB (E1c): declares the inputs and the
// two texts E7 calls (the Play line and the Browser line); E5 writes the figures from engine::tickPeriodCycles.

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
    double bpm = 120.0;
    bool hostPlaying = false;
    bool hasTable = true;
};

/** The sentence under the Step speed switch (the Table page). The stub returns the mode's caption. */
std::string stepSpeedSentence (const StepSpeed& speed);
/** The one-line summary for the Play page ("Fixed rate, 50.1 per second (20.0 ms)", "No table") and the Browser. */
std::string stepSpeedLine (const StepSpeed& speed);
} // namespace bs::ui::model
