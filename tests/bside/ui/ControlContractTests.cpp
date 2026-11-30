// The controls of 9.9.3 against the contract (docs/architecture.md 9.9.10): every parameter's primary control has the label, the
// control type and the page the contract gives it (T1: two swapped sliders fail); every segmented control shows its captions in
// the parameter's order (T2: a reversed "Direct / Filter" fails); the inactive rules of 9.9.3 follow their driving parameters in
// both parts (T3); every primary is laid out inside the editor when its page is shown (T5).

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "bside/params/PartParamList.h"

#include <map>

using namespace bs::itest;
namespace ui = vs::ui;

namespace
{
struct Expect
{
    const char* suffix; // after "lower." / "upper."
    const char* page;
    const char* label;
    const char* control;
};

#define PAN_LABEL "Pan L \xe2\x86\x94 R"
const Expect kPerPart[] {
    // 9.9.3.1: three oscillator strips, M = the source of N (3 for 1, 1 for 2, 2 for 3)
    { "osc1.wave", "oscillators", "Waveform", "SegmentedSwitch" }, { "osc2.wave", "oscillators", "Waveform", "SegmentedSwitch" }, { "osc3.wave", "oscillators", "Waveform", "SegmentedSwitch" },
    { "osc1.coarse", "oscillators", "Coarse tune (semitones)", "Slider" }, { "osc2.coarse", "oscillators", "Coarse tune (semitones)", "Slider" },
    { "osc3.coarse", "oscillators", "Coarse tune (semitones)", "Slider" },
    { "osc1.fine", "oscillators", "Fine tune", "Slider" }, { "osc2.fine", "oscillators", "Fine tune", "Slider" }, { "osc3.fine", "oscillators", "Fine tune", "Slider" },
    { "osc1.pw", "oscillators", "Pulse width", "Slider" }, { "osc2.pw", "oscillators", "Pulse width", "Slider" }, { "osc3.pw", "oscillators", "Pulse width", "Slider" },
    { "osc1.sync", "oscillators", "Sync to Osc 3", "Toggle" }, { "osc2.sync", "oscillators", "Sync to Osc 1", "Toggle" }, { "osc3.sync", "oscillators", "Sync to Osc 2", "Toggle" },
    { "osc1.ring", "oscillators", "Ring by Osc 3", "Toggle" }, { "osc2.ring", "oscillators", "Ring by Osc 1", "Toggle" }, { "osc3.ring", "oscillators", "Ring by Osc 2", "Toggle" },
    { "osc1.attack", "oscillators", "Attack", "Slider" }, { "osc2.attack", "oscillators", "Attack", "Slider" }, { "osc3.attack", "oscillators", "Attack", "Slider" },
    { "osc1.decay", "oscillators", "Decay", "Slider" }, { "osc2.decay", "oscillators", "Decay", "Slider" }, { "osc3.decay", "oscillators", "Decay", "Slider" },
    { "osc1.sustain", "oscillators", "Sustain", "Slider" }, { "osc2.sustain", "oscillators", "Sustain", "Slider" }, { "osc3.sustain", "oscillators", "Sustain", "Slider" },
    { "osc1.release", "oscillators", "Release", "Slider" }, { "osc2.release", "oscillators", "Release", "Slider" }, { "osc3.release", "oscillators", "Release", "Slider" },
    // 9.9.3.2
    { "filter.mode", "filter", "Passes", "SegmentedSwitch|FilterModeToggles" }, { "filter.cutoff", "filter", "Cutoff", "Slider" }, { "filter.resonance", "filter", "Resonance", "Slider" },
    { "filter.key_follow", "filter", "Key follow", "Slider" }, { "vel.cutoff", "filter", "Playing softer closes the filter by", "Slider" },
    { "filter.topology", "filter", "Filter for", "SegmentedSwitch" },
    { "osc1.filter", "filter", "", "SegmentedSwitch" }, { "osc2.filter", "filter", "", "SegmentedSwitch" }, { "osc3.filter", "filter", "", "SegmentedSwitch" },
    { "osc3.mute", "filter", "Osc 3 when direct", "SegmentedSwitch" },
    { "chip.model", "filter", "Model", "SegmentedSwitch" }, { "chip.variation", "filter", "Chip variation (Model A only)", "Slider" },
    { "chip.volume", "filter", "Chip volume", "Slider" }, { "chip.volume_dc", "filter", "Volume click", "SegmentedSwitch" },
    { "chip.resolution", "filter", "Resolution", "SegmentedSwitch" },
    // 9.9.3.3
    { "tick.rate", "table", "Step speed", "SegmentedSwitch" }, { "tick.sync", "table", "Steps per beat", "SegmentedSwitch" },
    { "tick.free_hz", "table", "Free rate (steps per second)", "Slider" }, { "tick.mult", "table", "Speed multiplier (all three modes)", "SegmentedSwitch" },
    { "macro.pw_offset", "table", "Pulse width offset", "Slider" }, { "macro.cutoff_offset", "table", "Cutoff offset", "Slider" },
    { "macro.sweep_depth", "table", "Sweep depth", "Slider" }, { "restart.policy", "table", "How each note starts", "SegmentedSwitch" },
    // 9.9.3.4 (the parts' panels)
    { "assign.mode", "play", "Voices", "SegmentedSwitch" }, { "assign.unison_voices", "play", "Unison voices", "SegmentedSwitch" },
    { "unison.detune", "play", "Unison detune", "Slider" }, { "porta.time", "play", "Glide time", "Slider" }, { "porta.mode", "play", "Glide", "SegmentedSwitch" },
    { "bend.range", "play", "Pitch bend range", "Slider" }, { "mod.wheel_vibrato", "play", "Mod wheel vibrato", "Slider" },
    { "vibrato.rate", "play", "Vibrato speed", "Slider" }, { "vel.volume", "play", "Playing softer makes it quieter by", "Slider" },
    { "mix.pan", "play", PAN_LABEL, "Slider" }, { "mix.level", "play", "Level", "Slider" },
};

struct Captions
{
    const char* suffix;                   // per part, or a global id when it has no part prefix (chip.clock)
    std::vector<const char*> aliases;     // the captions shown, in order; empty: the parameter's own labels
    std::vector<const char*> choices;     // the parameter's labels, in order (the contract's aliases map one to one)
};

const Captions kCaptions[] {
    { "tick.rate", { "Fixed rate", "Free rate", "Follow tempo" }, { "Frame", "Free", "Tempo" } },
    { "osc1.filter", { "Direct", "Filter" }, { "Off", "On" } },
    { "osc2.filter", { "Direct", "Filter" }, { "Off", "On" } },
    { "osc3.filter", { "Direct", "Filter" }, { "Off", "On" } },
    { "osc3.mute", { "Heard", "Silent" }, { "Off", "On" } },
    { "filter.topology", { "Per note", "Shared" }, { "Per Note", "Shared" } },
    { "porta.mode", { "Always", "Legato only" }, { "Always", "Legato" } },
    { "tick.sync", { "6", "12", "24", "48" }, { "6 per beat", "12 per beat", "24 per beat", "48 per beat" } },
    { "chip.clock", { "50 per second", "60 per second" }, { "50 Hz system", "60 Hz system" } },
    { "filter.mode", {}, { "Off", "Low", "Band", "High", "Low+Band", "Band+High", "Low+High", "All" } },
    { "osc1.wave", {}, { "Off", "Triangle", "Saw", "Pulse", "Noise", "Tri+Saw", "Tri+Pulse", "Saw+Pulse", "Tri+Saw+Pulse" } },
    { "chip.model", {}, { "Model A", "Model B" } },
    { "chip.volume_dc", {}, { "Off", "On" } },
    { "chip.resolution", {}, { "Smooth", "Authentic" } },
    { "restart.policy", {}, { "Clean", "Precondition", "Authentic" } },
    { "assign.mode", {}, { "Poly", "Unison", "Solo" } },
    { "assign.unison_voices", {}, { "2", "4", "8", "16" } },
};

const ui::ControlEntry* entryFor (const ui::ControlRegistry& reg, const juce::String& id) { return primaryOf (reg, id); }
} // namespace

TEST_CASE ("Controls: every per-part parameter's primary has the contract's label, control type and page", "[ui][editor][contract][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    const auto& reg = rig.editor->getRegistry();
    CHECK (std::size (kPerPart) == 64);
    for (int part = 0; part < 2; ++part)
        for (const auto& x : kPerPart)
        {
            const auto id = bs::ui::prefixOf (part) + x.suffix;
            INFO (id);
            const auto* e = entryFor (reg, id);
            REQUIRE (e != nullptr);
            CHECK (e->page == x.page);
            CHECK (e->part == (juce::String (x.page) == "play" ? -1 : part)); // the Play page is global: its registry part is -1
            // one name, or the names the contract allows separated by '|' (filter.mode: the shell's switch, then step E4's
            // three toggles, 9.9.4.6)
            CHECK (juce::StringArray::fromTokens (x.control, "|", {}).contains (e->control));
            const auto* control = dynamic_cast<const ui::BoundComponent*> (e->view);
            REQUIRE (control != nullptr);
            CHECK (control->getLabel() == juce::String::fromUTF8 (x.label));
            CHECK (control->getPart() == part);
        }
    // The instrument-wide switch carries no part: neither in its name nor its tint.
    const auto* clock = entryFor (reg, "chip.clock");
    REQUIRE (clock != nullptr);
    const auto* clockControl = dynamic_cast<const ui::BoundComponent*> (clock->view);
    CHECK (clockControl->getPart() == -1);
    CHECK (clockControl->getTitle() == "Fixed rate (chip clock, both parts)");
    for (const auto& e : reg.entries())
        if (e.paramId == "chip.clock")
            CHECK (dynamic_cast<const ui::BoundComponent*> (e.view)->getTitle() == "Fixed rate (chip clock, both parts)"); // the Upper page's too
}

TEST_CASE ("Controls: the captions of every segmented control are in the parameter's order", "[ui][editor][contract][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    const auto& reg = rig.editor->getRegistry();
    for (const auto& c : kCaptions)
    {
        const bool global = juce::String (c.suffix) == "chip.clock";
        for (int part = 0; part < (global ? 1 : 2); ++part)
        {
            const auto id = global ? juce::String (c.suffix) : bs::ui::prefixOf (part) + c.suffix;
            INFO (id);
            const auto* e = entryFor (reg, id);
            REQUIRE (e != nullptr);
            const auto* sw = dynamic_cast<const ui::SegmentedSwitch*> (e->view);
            // filter.mode alone may have another primary (step E4's three toggles, tested in FilterChipTests.cpp): then
            // only the parameter's own labels are checked here
            const bool togglesAllowed = juce::String (c.suffix) == "filter.mode" && e->control == "FilterModeToggles";
            if (! togglesAllowed)
                REQUIRE (sw != nullptr);
            // The parameter's own labels, in order.
            auto& param = rig.editor->getMirror().parameter (rig.editor->getMirror().indexOf (id));
            REQUIRE (static_cast<size_t> (param.getNumSteps()) == c.choices.size());
            for (size_t i = 0; i < c.choices.size(); ++i)
                CHECK (param.getText (param.convertTo0to1 (static_cast<float> (i)), 0) == c.choices[i]);
            // The captions shown: the aliases of the contract when it gives them (one to one with the choices, in order), else the
            // parameter's own labels in order.
            if (sw == nullptr)
                continue;
            const auto& shown = c.aliases.empty() ? c.choices : c.aliases;
            CHECK (e->captions == static_cast<int> (c.choices.size()));
            REQUIRE (static_cast<size_t> (sw->getCaptions().size()) == shown.size());
            for (size_t i = 0; i < shown.size(); ++i)
                CHECK (sw->getCaptions()[static_cast<int> (i)] == shown[i]);
        }
    }
}

namespace
{
ui::BoundComponent& control (EditorRig& rig, const juce::String& id)
{
    const auto* e = primaryOf (rig.editor->getRegistry(), id);
    REQUIRE (e != nullptr);
    auto* b = dynamic_cast<ui::BoundComponent*> (const_cast<ui::BoundControl*> (e->view));
    REQUIRE (b != nullptr);
    return *b;
}

bool hasPulse (int wave) { return wave == 3 || wave == 6 || wave == 7 || wave == 8; }
bool hasTriangle (int wave) { return wave == 1 || wave == 5 || wave == 6 || wave == 8; }
} // namespace

TEST_CASE ("Controls: the inactive rules follow their driving parameters, in both parts", "[ui][editor][inactive][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        const auto p = bs::ui::prefixOf (part);
        INFO ("part " << part);
        for (int n = 1; n <= 3; ++n)
            for (int wave = 0; wave < 9; ++wave)
            {
                hostWrite (rig.param (p + "osc" + juce::String (n) + ".wave"), rig.param (p + "osc" + juce::String (n) + ".wave").convertTo0to1 (static_cast<float> (wave)));
                rig.tick();
                INFO ("osc " << n << " wave " << wave);
                CHECK (control (rig, p + "osc" + juce::String (n) + ".pw").isInactive() == ! hasPulse (wave));
                CHECK (control (rig, p + "osc" + juce::String (n) + ".ring").isInactive() == ! hasTriangle (wave));
            }
        for (int model = 0; model < 2; ++model)
        {
            rig.set (p + "chip.model", static_cast<float> (model));
            rig.tick();
            CHECK (control (rig, p + "chip.variation").isInactive() == (model == 1));
        }
        for (int on = 0; on < 2; ++on)
        {
            rig.set (p + "osc3.filter", static_cast<float> (on));
            rig.tick();
            CHECK (control (rig, p + "osc3.mute").isInactive() == (on == 1));
        }
        // 9.9.3.3 and 9.9.8: without a table every tick.* is inactive, in every mode; with one, the mode rule
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
        for (int mode = 0; mode < 3; ++mode)
        {
            rig.set (p + "tick.rate", static_cast<float> (mode));
            rig.tick();
            CHECK (control (rig, p + "tick.rate").isInactive());
            CHECK (control (rig, p + "tick.sync").isInactive());
            CHECK (control (rig, p + "tick.free_hz").isInactive());
            CHECK (control (rig, p + "tick.mult").isInactive());
        }
        REQUIRE (rig.proc.getPresets().setTable (part, { "bside-table 1", "[pulse1]", "    set 100" }).isEmpty());
        for (int mode = 0; mode < 3; ++mode)
        {
            rig.set (p + "tick.rate", static_cast<float> (mode));
            rig.tick();
            CHECK (! control (rig, p + "tick.rate").isInactive());
            CHECK (control (rig, p + "tick.sync").isInactive() == (mode != 2));
            CHECK (control (rig, p + "tick.free_hz").isInactive() == (mode != 1));
            CHECK (! control (rig, p + "tick.mult").isInactive());
        }
        CHECK (! control (rig, "chip.clock").isInactive());
        for (int assign = 0; assign < 3; ++assign)
        {
            rig.set (p + "assign.mode", static_cast<float> (assign));
            rig.tick();
            CHECK (control (rig, p + "assign.unison_voices").isInactive() == (assign != 1));
            CHECK (control (rig, p + "unison.detune").isInactive() == (assign != 1));
        }
        for (const auto& [glide, inactive] : { std::pair<float, bool> { 0.0f, true }, { 0.3f, false }, { 1.0f, false }, { 0.0f, true } })
        {
            rig.set (p + "porta.time", glide);
            rig.tick();
            CHECK (control (rig, p + "porta.mode").isInactive() == inactive);
        }
    }
}

TEST_CASE ("Controls: every primary is laid out inside the editor when its page is shown", "[ui][editor][layout][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    const std::map<juce::String, int> pageIndex { { "oscillators", 0 }, { "filter", 1 }, { "table", 2 }, { "play", 3 }, { "arpseq", 4 }, { "effects", 5 }, { "browser", 6 } };
    int checked = 0;
    for (int percent : { 75, 100, 200 })
    {
        rig.editor->setSizePercent (percent);
        for (const auto& [page, part] : allPages())
        {
            showPage (rig, page, part);
            for (const auto& e : rig.editor->getRegistry().entries())
            {
                // B-Side's own four pages; the shared pages show some controls only in some views (the sequencer's steps), as in Vintage.
                if (e.page == "frame" || pageIndex.at (e.page) > 3 || pageIndex.at (e.page) != page || (e.part >= 0 && e.part != part))
                    continue;
                auto* c = dynamic_cast<juce::Component*> (const_cast<ui::BoundControl*> (e.view));
                // a graph handle's bindings are secondary and are not components (the handle is drawn by its graph)
                if (c == nullptr && e.placement != ui::Placement::Primary)
                    continue;
                REQUIRE (c != nullptr);
                INFO (e.paramId << " on " << e.page << " part " << part << " at " << percent << " %");
                CHECK (visibleInEditor (*rig.editor, *c));
                ++checked;
            }
        }
    }
    CHECK (checked > 3 * 120);
    // The frame's own controls (master, limiter) are showing on every page too.
    for (const auto& e : rig.editor->getRegistry().entries())
        if (e.page == "frame" && e.paramId == "master.volume")
            CHECK (visibleInEditor (*rig.editor, *dynamic_cast<juce::Component*> (const_cast<ui::BoundControl*> (e.view))));
}
