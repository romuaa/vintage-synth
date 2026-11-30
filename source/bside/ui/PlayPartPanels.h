#pragma once

// The Play page (docs/architecture.md 9.9.3.4): the shared KeyboardPanel with B-Side's caption, and one PlayPartPanels per
// part (11 primary controls each). E1c: every control is real (bound, help, caption, accessibility) on a plain layout.
// E7: each part panel also holds the "Table steps" display line and its link to the Table page (StepSpeedText).

#include "bside/ui/PageSupport.h"
#include "common/engine/UiNotes.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"
#include "common/ui/pages/KeyboardPanel.h"
#include "bside/ui/models/StepSpeedText.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace bs::ui
{
/** One part's panel of the Play page (Lower or Upper). */
class TableLink;

class PlayPartPanels final : public vs::ui::Panel, private vs::ui::ParamMirror::Listener, private vs::ui::ParamMirror::IdleClient
{
public:
    PlayPartPanels (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~PlayPartPanels() override;

    PageServices& getServices() const noexcept { return services; }

    /** Called when the "Table page >" link is used (E7): the page of this part's table. Set by BSideEditor.cpp. */
    std::function<void()> onOpenTable;

    void cancelInteraction();
    void resized() override;

    // ---- the "Table steps" line (9.9.8), read by the tests ----
    /** The figures of the line, "Fixed rate, 50.1 per second (20.0 ms)" ("No table" without a table). */
    const juce::String& stepsText() const noexcept { return stepsLineText; }
    /** The inputs the line was built from (the same StepSpeed the Table page builds for the same state). */
    const model::StepSpeed& stepSpeed() const noexcept { return speed; }
    /** The line and the link are one component, a hyperlink over the whole bar ("Table steps: ..." and "Table page >"). */
    juce::Component& getStepsLine() noexcept;
    juce::Component& getTableLink() noexcept;
    /** The width the line's caption and figures need in their fonts and the room left of the "Table page >" label. */
    void measureStepsLine (float& needed, float& available) const;
    /** Panels that hold a mirror idle registration right now (test hook: it returns to its old value when a panel is destroyed). */
    static int registeredIdleClients() noexcept;
    /** How often the line was rebuilt (an unrelated parameter write must not change it). */
    int lineRebuilds() const noexcept { return rebuilds; }
    /** Rebuilds the line now if an input changed (what the next mirror tick does). */
    void refreshLine();

private:
    void mirrorChanged (int index, bool valueChanged) override;
    void mirrorIdle (double nowMs) override;
    void updateStates();
    float tempoInUse (bool& hostPlays) const noexcept;

    vs::ui::UiContext& ctx;
    PageServices& services;
    int partIndex;
    vs::ui::SegmentedSwitch voices, unisonVoices, glideMode;
    vs::ui::Slider detune, glideTime, bend, wheelVibrato, vibratoRate, velVolume, pan, level;
    int assignIndex = -1, portaIndex = -1;

    PartParamReader reader;
    int clockIndex = -1, arpTempoIndex = -1;
    std::unique_ptr<TableLink> link;
    model::StepSpeed speed;
    juce::String stepsLineText;
    // what the line was built from
    std::uint32_t seenGeneration = 0;
    float seenFreeHz = 0.0f, seenBpm = 0.0f;
    bool lineBuilt = false;
    int rebuilds = 0;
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
