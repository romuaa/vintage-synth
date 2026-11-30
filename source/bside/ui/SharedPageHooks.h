#pragma once

// B-Side's contents of the shared pages (docs/architecture.md 9.9.3.5): the Arp + Seq note "Arpeggios inside a sound (its
// table) are timed on the Table page >" (ArpSeqPage::setNoteLine, help `ui.table_arp_note`) and the Browser's line "Step
// speed (table)" (BrowserPage::setExtraLine, help `ui.browser_steps`). Called once by BSideEditor.cpp after the pages
// are built. STUB (E1c): sets nothing, so both pages are exactly the shared ones; E7 installs the two hooks here.

#include "bside/ui/PageSupport.h"
#include "common/ui/pages/ArpSeqPage.h"
#include "common/ui/pages/BrowserPage.h"

namespace bs::ui
{
void installSharedPageHooks (vs::ui::ArpSeqPage& arpSeq, vs::ui::BrowserPage& browser, PageServices& services);
} // namespace bs::ui
