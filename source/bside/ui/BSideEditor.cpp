#include "bside/ui/BSideEditor.h"

#include "BSideUiData.h"
#include "bside/ui/FilterChipPage.h"
#include "bside/ui/OscillatorsPage.h"
#include "bside/ui/PlayPartPanels.h"
#include "bside/ui/SharedPageHooks.h"
#include "bside/ui/TableMarkSource.h"
#include "bside/ui/TablePage.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/pages/ArpSeqPage.h"
#include "common/ui/pages/BrowserPage.h"
#include "common/ui/pages/EffectsPage.h"

namespace bs
{
juce::AudioProcessorEditor* BSideProcessor::createEditor()
{
    return new ui::BSideEditor (*this);
}
} // namespace bs

namespace bs::ui
{
namespace
{
using namespace vs::ui::metrics;

/** The page list of the frame (9.9.2). The hints are the "Page hints" of docs/ui/bside-help-texts.md. */
std::vector<vs::ui::EditorFrame::Page> bsidePages()
{
    using vs::ui::PageIcon;
    return {
        { kBSidePageNames[0], "Oscillators", PageIcon::Oscillators, true,
          "Oscillators: the three oscillators of the edited part, each with its wave, pitch and loudness envelope." },
        { kBSidePageNames[1], "Filter + Chip", PageIcon::FilterChip, true,
          "Filter + Chip: the filter, what goes through it, and the chip model of the edited part. Drag the dot on the curve." },
        { kBSidePageNames[2], "Table", PageIcon::Table, true, "Table: how fast this part's table steps, what it plays, and its text." },
        { kBSidePageNames[3], "Play", PageIcon::Play, false,
          "Play: how the two parts share the keyboard, and how each part is played. The keys play notes." },
        { kBSidePageNames[4], "Arp + Seq", PageIcon::ArpSeq, false, "Arp + Seq: the arpeggiator or step sequencer for the keys you hold." },
        { kBSidePageNames[5], "Effects", PageIcon::Effects, false, "Effects: chorus, delay and reverb for the whole instrument." },
        { kBSidePageNames[6], "Browser", PageIcon::Browser, false,
          "Browser: pick a program from the grid, load it or only one of its sounds, and save your own." },
    };
}
} // namespace

vs::ui::FontData BSideFontSource::fontData()
{
    return { bs_ui::InterRegular_ttf, static_cast<std::size_t> (bs_ui::InterRegular_ttfSize), bs_ui::InterSemiBold_ttf,
             static_cast<std::size_t> (bs_ui::InterSemiBold_ttfSize) };
}

BSideEditor::BSideEditor (BSideProcessor& p)
    : juce::AudioProcessorEditor (p),
      owner (p),
      editorState (p.getEditorState()),
      feed (p.getUiFeed()),
      theme (fonts->regular, fonts->semibold),
      help (vs::ui::HelpTexts::parse (std::string_view (bs_ui::bsidehelptexts_md, static_cast<size_t> (bs_ui::bsidehelptexts_mdSize)))),
      mirror (p),
      ctx { mirror, theme, registry, help },
      tableMarks (std::make_unique<TableMarkSource> (p.getPresets(), mirror, p.getUiFeed())),
      services { p.getPresets(), p.getTableDrafts(), p.getUiFeed(), {}, tableMarks.get() },
      bar (p.getPresets()),
      frame (ctx, bsidePages(), bar, vs::ui::ProductName::make (p.getName(), JucePlugin_VersionString)),
      vblank (this, [this] { onVBlank(); })
{
    setLookAndFeel (&theme);
    setOpaque (true);
    addAndMakeVisible (frame);
    services.selectPage = [this] (int page, int part) { selectPage (page, part); };
    buildPages();

    frame.onPageChosen = [this] (int page) { selectPage (page, frame.getPart()); };
    frame.onPartChosen = [this] (int part) { selectPage (frame.getPage(), part); };
    frame.onSizeMenu = [this] { showSizeMenu(); };
    bar.setCompactLayout (true); // the program name gets the room
    bar.onOpenBrowser = [this] { selectPage (static_cast<int> (BSidePage::Browser), frame.getPart()); };

    keyModeIndex = mirror.indexOf ("key.mode");
    if (keyModeIndex >= 0)
        mirror.subscribe (keyModeIndex, this);

    syncFromEditorState();

    // Size (9.2.4): fixed aspect, 75-200 %, corner resizer and the Size menu.
    setResizable (true, true);
    setResizeLimits (kDesignWidth * 75 / 100, kDesignHeight * 75 / 100, kDesignWidth * 2, kDesignHeight * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio (static_cast<double> (kDesignWidth) / static_cast<double> (kDesignHeight));
    juce::Rectangle<int> userArea;
    if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        userArea = display->userBounds.toNearestInt();
    const int percent = initialSizePercent (editorState.sizePercent.load (std::memory_order_relaxed), userArea);
    appliedSize = editorState.sizePercent.load (std::memory_order_relaxed); // 0: chosen here, not stored
    lastSetSize = { kDesignWidth * percent / 100, kDesignHeight * percent / 100 };
    setSize (lastSetSize.getWidth(), lastSetSize.getHeight());
    constructed = true;

    setWantsKeyboardFocus (true);
    startTimerHz (30); // fallback driver when no vblank arrives (9.1.5)
    tick();
}

BSideEditor::~BSideEditor()
{
    // Everything stops before the members go (9.1.2 rule 5): the tick drivers, open gestures (the pages cancel their
    // controls' gestures, the mirror ends anything left), popovers.
    stopTimer();
    frame.closeOutputPopover();
    for (auto& page : oscillators)
        page->cancelInteraction();
    for (auto& page : filterChip)
        page->cancelInteraction();
    for (auto& page : table)
        page->cancelInteraction();
    playPage->cancelInteraction();
    effectsPage->cancelInteraction();
    arpSeq->cancelInteraction();
    frame.cancelInteraction();
    mirror.unsubscribe (this);
    mirror.endAllGestures();
    setLookAndFeel (nullptr);
}

void BSideEditor::buildPages()
{
    const auto name = [] (BSidePage page) { return juce::String (kBSidePageNames[static_cast<size_t> (page)]); };
    for (int part = 0; part < 2; ++part)
    {
        registry.setContext (name (BSidePage::Oscillators), part);
        oscillators[part] = std::make_unique<OscillatorsPage> (ctx, part, services);
        frame.addPageComponent (static_cast<int> (BSidePage::Oscillators), part, *oscillators[part]);

        registry.setContext (name (BSidePage::Filter), part);
        filterChip[part] = std::make_unique<FilterChipPage> (ctx, part, services);
        frame.addPageComponent (static_cast<int> (BSidePage::Filter), part, *filterChip[part]);

        registry.setContext (name (BSidePage::Table), part);
        table[part] = std::make_unique<TablePage> (ctx, part, services);
        frame.addPageComponent (static_cast<int> (BSidePage::Table), part, *table[part]);
    }

    // Global pages: one component each (-1).
    registry.setContext (name (BSidePage::Play), -1);
    playPage = std::make_unique<BSidePlayPage> (ctx, feed, &owner.getUiNotes(), services);
    playPage->onOpenTable = [this] (int part) { selectPage (static_cast<int> (BSidePage::Table), part); };
    frame.addPageComponent (static_cast<int> (BSidePage::Play), -1, *playPage);

    registry.setContext (name (BSidePage::ArpSeq), -1);
    arpSeq = std::make_unique<vs::ui::ArpSeqPage> (ctx, feed, owner.getState(), editorState);
    frame.addPageComponent (static_cast<int> (BSidePage::ArpSeq), -1, *arpSeq);

    registry.setContext (name (BSidePage::Effects), -1);
    effectsPage = std::make_unique<vs::ui::EffectsPage> (ctx, editorState);
    frame.addPageComponent (static_cast<int> (BSidePage::Effects), -1, *effectsPage);

    registry.setContext (name (BSidePage::Browser), -1);
    browser = std::make_unique<vs::ui::BrowserPage> (ctx, owner.getPresets(), [this] { return frame.getPart(); });
    frame.addPageComponent (static_cast<int> (BSidePage::Browser), -1, *browser);
    vs::ui::connectSaveFlow (frame, ctx, bar, *browser, [this] { return frame.getPart(); }); // Save window and confirmations (6b.6)

    installSharedPageHooks (*arpSeq, *browser, services); // B-Side's note and line on two shared pages
    registry.setContext ("frame", -1);
}

void BSideEditor::selectPage (int page, int part)
{
    editorState.page.store (page, std::memory_order_relaxed);
    editorState.part.store (part == 1 ? 1 : 0, std::memory_order_relaxed);
    syncFromEditorState();
}

void BSideEditor::syncFromEditorState()
{
    // The editor writes EditorState on every change and reads it back here (and on every tick), so a session restore on
    // any thread shows up at the next tick.
    const int page = juce::jlimit (0, static_cast<int> (kBSidePageNames.size()) - 1, editorState.page.load (std::memory_order_relaxed));
    const int part = editorState.part.load (std::memory_order_relaxed) == 1 ? 1 : 0;
    // A session restored while the editor is open brings its window size too.
    const int size = editorState.sizePercent.load (std::memory_order_relaxed);
    if (constructed && size != appliedSize && size >= vs::shell::EditorState::kMinSizePercent && size <= vs::shell::EditorState::kMaxSizePercent)
        setSizePercent (size);
    if (page != frame.getPage() || part != frame.getPart() || frame.currentPageComponent() == nullptr || ! frame.currentPageComponent()->isVisible())
    {
        frame.showPage (page, part);
        updateBanner();
    }
}

void BSideEditor::updateBanner()
{
    const bool whole = keyModeIndex >= 0 && vs::ui::model::stepIndex (mirror.value (keyModeIndex), 3) == 0;
    frame.setBanner (frame.getPart() == 1 && whole
                         ? juce::String::fromUTF8 ("Upper is not heard in Whole mode \xe2\x80\x94 switch to Dual or Split on the Play page")
                         : juce::String());
}

void BSideEditor::mirrorChanged (int index, bool)
{
    if (index == keyModeIndex)
        updateBanner();
}

void BSideEditor::tick (double nowMs)
{
    lastTickMs = nowMs;
    mirror.tick (nowMs);
    syncFromEditorState();

    if (nowMs - lastMeterMs >= kMeterMs || nowMs < lastMeterMs) // (a test's clock may start below the real one)
    {
        lastMeterMs = nowMs;
        frame.updateMeters (feed.takePeak (0), feed.takePeak (1), feed.takeLimiterGainMin(), nowMs);
    }
}

void BSideEditor::onVBlank()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    lastVBlankMs = now;
    if (now - lastTickMs >= kMinTickMs)
        tick (now);
}

void BSideEditor::releaseKeysIfHidden()
{
    if (! isShowing())
        playPage->getKeyboardPanel().getStrip().endPlaying();
}

void BSideEditor::timerCallback()
{
    releaseKeysIfHidden();
    // Hosts and window systems may throttle vblank: then a 30 Hz timer drives the tick.
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (isShowing() && now - lastVBlankMs > kVBlankTimeoutMs && now - lastTickMs >= kMinTickMs)
        tick (now);
}

int BSideEditor::initialSizePercent (int saved, juce::Rectangle<int> userArea)
{
    if (saved >= vs::shell::EditorState::kMinSizePercent && saved <= vs::shell::EditorState::kMaxSizePercent)
        return saved;
    if (userArea.isEmpty())
        return 100;
    const auto fits = [&] (int percent) {
        return kDesignWidth * percent / 100 <= userArea.getWidth() * 9 / 10 && kDesignHeight * percent / 100 <= userArea.getHeight() * 9 / 10;
    };
    if (fits (100))
        return 100;
    for (int i = static_cast<int> (std::size (kMenuSizes)) - 1; i >= 0; --i)
        if (kMenuSizes[i] < 100 && fits (kMenuSizes[i]))
            return kMenuSizes[i];
    return kMenuSizes[0];
}

void BSideEditor::setSizePercent (int percent)
{
    percent = juce::jlimit (vs::shell::EditorState::kMinSizePercent, vs::shell::EditorState::kMaxSizePercent, percent);
    editorState.sizePercent.store (percent, std::memory_order_relaxed);
    appliedSize = percent;
    lastSetSize = { kDesignWidth * percent / 100, kDesignHeight * percent / 100 };
    setSize (lastSetSize.getWidth(), lastSetSize.getHeight());
}

void BSideEditor::showSizeMenu()
{
    juce::PopupMenu menu;
    const int current = juce::roundToInt (scale * 100.0f);
    for (int s : kMenuSizes)
        menu.addItem (s, juce::String (s) + " %", true, s == current);
    juce::Component::SafePointer<BSideEditor> self (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&frame.getRail()), [self] (int result) {
        if (self != nullptr && result > 0)
            self->setSizePercent (result);
    });
}

void BSideEditor::resized()
{
    scale = static_cast<float> (getWidth()) / static_cast<float> (kDesignWidth);
    frame.setTransform (juce::AffineTransform::scale (scale));
    frame.setBounds (0, 0, kDesignWidth, kDesignHeight);
    // A size set by the user (corner or host) is UI state; the one this editor chose is not stored.
    if (constructed && getLocalBounds() != lastSetSize.withPosition (0, 0))
    {
        const int percent = juce::jlimit (vs::shell::EditorState::kMinSizePercent, vs::shell::EditorState::kMaxSizePercent, juce::roundToInt (scale * 100.0f));
        editorState.sizePercent.store (percent, std::memory_order_relaxed);
        appliedSize = percent;
        lastSetSize = getLocalBounds();
    }
}

void BSideEditor::paint (juce::Graphics& g)
{
    g.fillAll (vs::ui::colour (vs::ui::Tok::BgWindow));
}

bool BSideEditor::keyPressed (const juce::KeyPress& k)
{
    // Ctrl/Cmd + 1 ... 7 select the pages (9.2.2).
    const int c = k.getKeyCode();
    if (k.getModifiers().isCommandDown() && c >= '1' && c <= '7')
    {
        selectPage (c - '1', frame.getPart());
        return true;
    }
    if (c == juce::KeyPress::escapeKey && frame.isOutputPopoverOpen())
    {
        frame.closeOutputPopover();
        return true;
    }
    return false;
}
} // namespace bs::ui
