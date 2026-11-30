#pragma once

// B-Side's contents of the shared pages (docs/architecture.md 9.9.3.5): the Arp + Seq note "Arpeggios inside a sound (its
// table) are timed on the Table page >" (ArpSeqPage::setNoteLine, help `ui.table_arp_note`) and the Browser's line "Step
// speed (table)" (BrowserPage::setExtraLine, help `ui.browser_steps`). Called once by BSideEditor.cpp after the pages
// are built.

#include "bside/ui/PageSupport.h"
#include "common/ui/pages/ArpSeqPage.h"
#include "common/ui/pages/BrowserPage.h"

namespace bs::ui
{
/** The Browser line's text for a stored program: "Fixed rate, 50.1 per second" for Lower; "Lower: ...\nUpper: ..." when its key mode
    is not Whole (a missing key mode counts as not Whole, as the Browser's own Upper-tone rule does). */
juce::String browserStepSpeedText (const vs::presets::PresetManager& presets, int slot);

void installSharedPageHooks (vs::ui::ArpSeqPage& arpSeq, vs::ui::BrowserPage& browser, PageServices& services);
} // namespace bs::ui
