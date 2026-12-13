#pragma once

// B-Side's editor rig (docs/architecture.md 9.9.10): a processor with the editor made by createEditor(), not on screen,
// driven by calling tick() directly; the helpers every B-Side UI test shares. The pattern of tests/ui/EditorRig.h, with
// nothing of Vintage in it (the two test cores are never linked into one executable).

#include <catch2/catch_test_macros.hpp>

#include "../../seq_unit/AllocationCounter.h" // VS_SEQ_TEST_ASAN, VS_SEQ_COUNT_ALLOCATIONS
#include "../../support/SharedDisplay.h"
#include "../../support/ui/ComponentWalk.h"
#include "bside/PluginProcessor.h"
#include "bside/ui/BSideEditor.h"

#include <cstring>
#include <map>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

/** Constructing JUCE components makes macOS's font and graphics libraries parse system files, where AddressSanitizer
    reports inside Apple's CoreGraphics (not our code): the editor tests are skipped only under macOS ASan (9.6). */
#if defined(VS_SEQ_TEST_ASAN) && defined(__APPLE__)
 #define VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN() SKIP ("not run under macOS AddressSanitizer: system graphics library reports")
#else
 #define VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN() ((void) 0)
#endif

namespace bs::itest
{
struct EditorRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    std::unique_ptr<bs::ui::BSideEditor> editor;
    double clockMs = 1000.0;

    EditorRig()
    {
        vs::tsupport::installSharedDisplayXErrorHandler(); // the host's X error handler (T-27)
        proc.setNonRealtime (false);
        proc.setPlayConfigDetails (0, 2, 48000.0, 512);
        proc.prepareToPlay (48000.0, 512);
        open();
    }

    void open()
    {
        editor.reset (dynamic_cast<bs::ui::BSideEditor*> (proc.createEditor()));
        REQUIRE (editor != nullptr);
    }

    /** One editor tick, 20 ms after the last (a vblank-driven tick). */
    void tick (double stepMs = 20.0)
    {
        clockMs += stepMs;
        editor->tick (clockMs);
    }

    juce::RangedAudioParameter& param (const juce::String& id)
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getState().getParameter (id));
        REQUIRE (p != nullptr);
        return *p;
    }

    /** Sets a parameter to a plain value as a host would (setValueNotifyingHost). */
    void set (const juce::String& id, float plain)
    {
        auto& p = param (id);
        p.setValueNotifyingHost (p.convertTo0to1 (plain));
    }

    /** A block of silence through the processor: the engine reads the parameters (seqlock block read). */
    void render (int samples = 64)
    {
        juce::AudioBuffer<float> buffer (2, samples);
        buffer.clear();
        juce::MidiBuffer midi;
        proc.processBlock (buffer, midi);
    }
};

/** Counts the host gestures the processor reports (what a host records automation between). */
struct GestureCounter final : juce::AudioProcessorListener
{
    explicit GestureCounter (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~GestureCounter() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override
    {
        ++begins;
        ++open[index];
    }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int index) override
    {
        ++ends;
        --open[index];
    }
    int openCount() const
    {
        int n = 0;
        for (const auto& [i, c] : open)
            n += c;
        return n;
    }

    juce::AudioProcessor& proc;
    std::map<int, int> open;
    int begins = 0, ends = 0;
};

/** True when `c` and every ancestor are visible and `c` has a non-empty area inside the editor. */
inline bool visibleInEditor (const bs::ui::BSideEditor& editor, juce::Component& c)
{
    for (auto* p = &c; p != nullptr; p = p->getParentComponent())
        if (! p->isVisible())
            return false;
    const auto area = editor.getLocalArea (&c, c.getLocalBounds());
    return ! area.isEmpty() && editor.getLocalBounds().contains (area);
}

/** Every page and part the editor shows, in rail order: { page index, edited part }. */
inline std::vector<std::pair<int, int>> allPages()
{
    return { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 2, 0 }, { 2, 1 }, { 3, 0 }, { 4, 0 }, { 5, 0 }, { 6, 0 } };
}

/** Selects a page the way the rail does and lets the editor catch up. */
inline void showPage (EditorRig& rig, int page, int part)
{
    rig.editor->selectPage (page, part);
    rig.tick();
    rig.tick();
}

inline bool sameBits (float a, float b) { return std::memcmp (&a, &b, sizeof (float)) == 0; }

/** Sets a parameter's normalised value from another thread, as host automation does (JUCE's VST3 wrapper calls
    setValueNotifyingHost, often on the audio thread). */
inline void hostWrite (juce::RangedAudioParameter& p, float normalised)
{
    std::thread ([&p, normalised] { p.setValueNotifyingHost (normalised); }).join();
}

inline const vs::ui::ControlEntry* primaryOf (const vs::ui::ControlRegistry& reg, const juce::String& id)
{
    for (const auto& e : reg.entries())
        if (e.paramId == id && e.placement == vs::ui::Placement::Primary)
            return &e;
    return nullptr;
}

/** The component tree as text: id (or title or name), then bounds, indented by depth (the layout goldens). */
inline void dumpTree (const juce::Component& c, int depth, juce::String& out)
{
    if (! c.isVisible())
        return;
    auto name = c.getComponentID();
    if (name.isEmpty())
        name = c.getTitle();
    if (name.isEmpty())
        name = c.getName();
    if (name.isEmpty())
        name = "-";
    out << juce::String::repeatedString ("  ", depth) << name << " " << c.getBounds().toString() << "\n";
    for (auto* child : c.getChildren())
        dumpTree (*child, depth + 1, out);
}
} // namespace bs::itest
