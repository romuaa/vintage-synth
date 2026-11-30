#pragma once

// The Play page (docs/architecture.md 9.9.3.4): the shared KeyboardPanel with B-Side's caption, and one PlayPartPanels per
// part (11 primary controls each). E1c: every control is real (bound, help, caption, accessibility) on a plain layout.
// E7 adds the "Table steps" display line and its link to PlayPartPanels (StepSpeedText), and edits this file only.

#include "bside/ui/PageSupport.h"
#include "common/engine/UiNotes.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"
#include "common/ui/pages/KeyboardPanel.h"

#include <functional>

namespace bs::ui
{
/** One part's panel of the Play page (Lower or Upper). */
class PlayPartPanels final : public vs::ui::Panel, private vs::ui::ParamMirror::Listener
{
public:
    PlayPartPanels (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~PlayPartPanels() override;

    PageServices& getServices() const noexcept { return services; }

    /** Called when the "Table page >" link is used (E7): the page of this part's table. Set by BSideEditor.cpp. */
    std::function<void()> onOpenTable;

    void cancelInteraction();
    void resized() override;

private:
    void mirrorChanged (int index, bool valueChanged) override;
    void updateStates();

    vs::ui::UiContext& ctx;
    PageServices& services;
    vs::ui::SegmentedSwitch voices, unisonVoices, glideMode;
    vs::ui::Slider detune, glideTime, bend, wheelVibrato, vibratoRate, velVolume, pan, level;
    int assignIndex = -1, portaIndex = -1;
};

/** The Play page: a global page (one component for both parts). */
class BSidePlayPage final : public juce::Component, public vs::ui::InteractiveContent
{
public:
    BSidePlayPage (vs::ui::UiContext& ctx, const vs::UiFeed& feed, vs::UiNotes* notes, PageServices& services);
    ~BSidePlayPage() override;

    vs::ui::KeyboardPanel& getKeyboardPanel() noexcept { return keyboard; }
    PlayPartPanels& getPartPanels (int part) noexcept { return parts[part == 1 ? 1 : 0]; }
    /** The Table page link of a part's panel was used: set by BSideEditor.cpp (shows the Table page for `part`). */
    std::function<void (int part)> onOpenTable;

    void cancelInteraction() override;
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    vs::ui::KeyboardPanel keyboard;
    PlayPartPanels parts[2];
};
} // namespace bs::ui
