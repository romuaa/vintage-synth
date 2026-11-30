#pragma once

// The custom editor of Exitium B-Side (docs/architecture.md 9.9). Message thread only. It is the frame of 9.3.8 (as
// Vintage's) with B-Side's seven pages: Oscillators, Filter + Chip and Table are part pages (both parts' pages exist, the
// edited part's is shown), Play, Arp + Seq, Effects and Browser are global pages. It reads the processor through the
// same three doors as Vintage's editor (9.1.2): the parameters (polled by the ParamMirror, written with host gestures),
// the PresetManager and the processor's EditorState and UiFeed; the table drafts (TableDrafts) are the one extra
// object, message thread only. It registers no parameter or processor listener and never touches an engine object.
//
// Size: a fixed logical canvas of 1360 x 784 px scaled as a whole, 75-200 % at a fixed aspect ratio (9.2.4); the size
// is UI state.

#include "bside/PluginProcessor.h"
#include "bside/ui/PageList.h"
#include "bside/ui/PageSupport.h"
#include "common/presets/PresetBar.h"
#include "common/ui/ControlRegistry.h"
#include "common/ui/HelpTexts.h"
#include "common/ui/ParamMirror.h"
#include "common/ui/Theme.h"
#include "common/ui/controls/BoundComponent.h"
#include "common/ui/frame/EditorFrame.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace vs::ui
{
class ArpSeqPage;
class BrowserPage;
class EffectsPage;
} // namespace vs::ui

namespace bs::ui
{
class OscillatorsPage;
class FilterChipPage;
class TablePage;
class TableMarkSource;
class BSidePlayPage;

/** The embedded Inter faces (resources/fonts/inter, SIL OFL 1.1). */
struct BSideFontSource
{
    static vs::ui::FontData fontData();
};

class BSideEditor final : public juce::AudioProcessorEditor, private juce::Timer, private vs::ui::ParamMirror::Listener
{
public:
    explicit BSideEditor (BSideProcessor& processor);
    ~BSideEditor() override;

    /** One mirror pass and everything that follows from it (tests call this directly). */
    void tick (double nowMs);
    void tick() { tick (juce::Time::getMillisecondCounterHiRes()); }
    /** Called by the 30 Hz timer: a key held on the Play page is released once the editor is no longer showing. */
    void releaseKeysIfHidden();

    // ---- Introspection for tests ----
    const vs::presets::PresetBar& getBar() const noexcept { return bar; }
    vs::presets::PresetBar& getBar() noexcept { return bar; }
    const vs::ui::ControlRegistry& getRegistry() const noexcept { return registry; }
    vs::ui::ParamMirror& getMirror() noexcept { return mirror; }
    vs::ui::EditorFrame& getFrame() noexcept { return frame; }
    OscillatorsPage& getOscillatorsPage (int part) noexcept { return *oscillators[part & 1]; }
    FilterChipPage& getFilterChipPage (int part) noexcept { return *filterChip[part & 1]; }
    TablePage& getTablePage (int part) noexcept { return *table[part & 1]; }
    BSidePlayPage& getPlayPage() noexcept { return *playPage; }
    vs::ui::ArpSeqPage& getArpSeqPage() noexcept { return *arpSeq; }
    vs::ui::EffectsPage& getEffectsPage() noexcept { return *effectsPage; }
    vs::ui::BrowserPage& getBrowserPage() noexcept { return *browser; }
    const vs::ui::HelpTexts& getHelpTexts() const noexcept { return help; }
    const vs::ui::Theme& getTheme() const noexcept { return theme; }
    /** The controls' context (tests build a component with it). */
    vs::ui::UiContext& getContext() noexcept { return ctx; }
    /** Selects a page and the edited part as the rail and the part switch do (UI state). */
    void selectPage (int page, int part);
    float getScale() const noexcept { return scale; }
    /** Sets the size as the Size menu does (percent of 1360 x 784). */
    void setSizePercent (int percent);
    static int initialSizePercent (int saved, juce::Rectangle<int> userArea);

    static constexpr int kMenuSizes[] { 75, 90, 100, 125, 150, 175, 200 };
    static constexpr double kMinTickMs = 15.0, kVBlankTimeoutMs = 100.0, kMeterMs = 33.0;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void onVBlank();
    void timerCallback() override;
    void mirrorChanged (int index, bool valueChanged) override;
    void syncFromEditorState();
    void updateBanner();
    void showSizeMenu();
    void buildPages();

    BSideProcessor& owner;
    vs::shell::EditorState& editorState;
    vs::UiFeed& feed;
    juce::SharedResourcePointer<vs::ui::EmbeddedFonts<BSideFontSource>> fonts;
    vs::ui::Theme theme;
    vs::ui::HelpTexts help;
    vs::ui::ParamMirror mirror;
    vs::ui::ControlRegistry registry;
    vs::ui::UiContext ctx;
    std::unique_ptr<TableMarkSource> tableMarks;
    PageServices services;
    vs::presets::PresetBar bar;
    vs::ui::EditorFrame frame;
    std::unique_ptr<OscillatorsPage> oscillators[2];
    std::unique_ptr<FilterChipPage> filterChip[2];
    std::unique_ptr<TablePage> table[2];
    std::unique_ptr<BSidePlayPage> playPage;
    std::unique_ptr<vs::ui::ArpSeqPage> arpSeq;
    std::unique_ptr<vs::ui::EffectsPage> effectsPage;
    std::unique_ptr<vs::ui::BrowserPage> browser;

    float scale = 1.0f;
    juce::Rectangle<int> lastSetSize;
    bool constructed = false;
    int appliedSize = 0; // the EditorState size this editor has applied or stored
    int keyModeIndex = -1;
    double lastTickMs = -1.0e9, lastVBlankMs = -1.0e9, lastMeterMs = -1.0e9;

    juce::VBlankAttachment vblank; // last: detached first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BSideEditor)
};
} // namespace bs::ui
