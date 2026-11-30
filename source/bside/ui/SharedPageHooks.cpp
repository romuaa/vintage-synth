#include "bside/ui/SharedPageHooks.h"

#include "bside/ui/PageList.h"
#include "bside/ui/models/StepSpeedText.h"

#include <cmath>

namespace bs::ui
{
namespace
{
/** The step speed of the program stored in `slot`, tone `tone`, from the slot's stored values (9.9.3.5). Display only: a stored
    program has no defined tempo, so Follow tempo shows no figures (stepSpeedBrowserLine). */
juce::String storedStepSpeed (const vs::presets::PresetManager& presets, int slot, int tone)
{
    const auto& schema = presets.getSchema();
    const juce::String prefix = prefixOf (tone);
    const auto stored = [&] (const char* id, float fallback) {
        const int index = schema.indexOf (prefix + id);
        const float v = index >= 0 ? presets.slotValue (slot, index) : fallback;
        return std::isfinite (v) ? v : fallback;
    };
    model::StepSpeed speed;
    speed.hasTable = presets.slotHasTable (slot, tone);
    speed.rate = static_cast<int> (std::lround (stored ("tick.rate", 0.0f)));
    speed.freeHz = static_cast<double> (stored ("tick.free_hz", 50.0f));
    speed.mult = static_cast<int> (std::lround (stored ("tick.mult", 1.0f)));
    speed.sync = static_cast<int> (std::lround (stored ("tick.sync", 2.0f)));
    const int clockIndex = schema.indexOf ("chip.clock");
    const float clockValue = clockIndex >= 0 ? presets.slotValue (slot, clockIndex) : 0.0f;
    speed.clockChoice = std::isfinite (clockValue) && clockValue >= 0.5f ? 1 : 0;
    return juce::String::fromUTF8 (model::stepSpeedBrowserLine (speed).c_str());
}
} // namespace

juce::String browserStepSpeedText (const vs::presets::PresetManager& presets, int slot)
{
    // Upper is shown unless its key mode is Whole; a missing value counts as shown, as the Browser's own "heard" rule does
    const float keyMode = presets.slotValue (slot, presets.getSchema().indexOf ("key.mode"));
    const bool upperShown = std::isnan (keyMode) || keyMode >= 0.5f;
    if (! upperShown)
        return storedStepSpeed (presets, slot, 0);
    return "Lower: " + storedStepSpeed (presets, slot, 0) + "\nUpper: " + storedStepSpeed (presets, slot, 1);
}

void installSharedPageHooks (vs::ui::ArpSeqPage& arpSeq, vs::ui::BrowserPage& browser, PageServices& services)
{
    // 9.9.3.5: the arpeggiator plays through the keys; the arpeggios inside a sound are timed on the Table page
    arpSeq.setNoteLine ("Arpeggios inside a sound (its table) are timed on the Table page >", static_cast<int> (BSidePage::Table), "ui.table_arp_note");

    // the Browser's line for the selected stored program: Lower, and Upper too when its key mode is not Whole
    auto& presets = services.presets;
    browser.setExtraLine ("Step speed (table)", [&presets] (int slot) { return browserStepSpeedText (presets, slot); }, "ui.browser_steps");
}
} // namespace bs::ui
