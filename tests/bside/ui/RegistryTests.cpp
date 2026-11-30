// The control registry of B-Side's editor (docs/architecture.md 9.9.10, "Registry completeness"): B-Side's 204
// parameters each have exactly one primary control, a part page binds only its own part's parameters, the primaries
// per page are the contract's counts (9.9.3.6), a secondary binding sits on its primary's page (or the frame), and
// every segmented control shows as many captions as the parameter has choices (the aliases included).

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"

#include <map>
#include <set>

using namespace bs::itest;
namespace ui = vs::ui;

TEST_CASE ("Registry: every B-Side parameter has exactly one primary control; per-page counts are the contract's", "[ui][editor][registry][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        rig.editor->selectPage (0, part);
        rig.tick();
        const auto& reg = rig.editor->getRegistry();
        INFO ("edited part " << part);

        std::map<juce::String, int> primaries, perPage;
        for (const auto& e : reg.entries())
            if (e.placement == ui::Placement::Primary)
            {
                ++primaries[e.paramId];
                ++perPage[e.page + (e.part == 1 ? "/upper" : (e.part == 0 ? "/lower" : ""))];
                // A part page binds only its own part's parameters (chip.clock is the instrument's: on both Table pages).
                if (e.part == 0 && e.paramId != "chip.clock")
                    CHECK (e.paramId.startsWith ("lower."));
                if (e.part == 1 && e.paramId != "chip.clock")
                    CHECK (e.paramId.startsWith ("upper."));
            }
        int params = 0;
        for (auto* p : rig.proc.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                ++params;
                INFO (r->paramID);
                CHECK (primaries[r->paramID] == 1);
            }
        CHECK (params == 204);
        CHECK (primaries.size() == 204);

        // 9.9.3.6: 30 per part on Oscillators, 15 on Filter + Chip, 8 on Table (+ chip.clock once), 3 + 11 x 2 on Play, 58, 11, 1 + 2 in the frame.
        CHECK (perPage["oscillators/lower"] == 30);
        CHECK (perPage["oscillators/upper"] == 30);
        CHECK (perPage["filter/lower"] == 15);
        CHECK (perPage["filter/upper"] == 15);
        CHECK (perPage["table/lower"] == 9);
        CHECK (perPage["table/upper"] == 8);
        CHECK (perPage["play"] == 25);
        CHECK (perPage["arpseq"] == 58);
        CHECK (perPage["effects"] == 11);
        CHECK (perPage["frame"] == 3);
        CHECK (perPage["browser"] == 0);

        // Every per-part suffix has its primary on exactly one of the four pages (30 + 15 + 8 + 11 = 64).
        std::map<juce::String, std::set<juce::String>> pagesOfSuffix;
        for (const auto& e : reg.entries())
            if (e.placement == ui::Placement::Primary && e.paramId.startsWith ("lower."))
                pagesOfSuffix[e.paramId.fromFirstOccurrenceOf (".", false, false)].insert (e.page);
        CHECK (pagesOfSuffix.size() == 64);
        for (const auto& [suffix, pages] : pagesOfSuffix)
        {
            INFO (suffix);
            CHECK (pages.size() == 1);
        }

        for (const auto& e : reg.entries())
        {
            if (e.placement == ui::Placement::Secondary)
            {
                const auto* p = primaryOf (reg, e.paramId);
                REQUIRE (p != nullptr);
                INFO (e.paramId);
                // Same page (by name: chip.clock has a switch on each part's Table page) or the frame.
                CHECK ((p->page == "frame" || p->page == e.page));
            }
            if (e.control == "SegmentedSwitch")
            {
                INFO (e.paramId);
                const int steps = rig.editor->getMirror().parameter (rig.editor->getMirror().indexOf (e.paramId)).getNumSteps();
                CHECK (e.captions == (e.choices > 0 ? e.choices : steps));
            }
        }
    }
}

TEST_CASE ("Registry: the aliased captions are as many as the choices (Fixed rate, Free rate, Follow tempo; Direct, Filter; Heard, Silent; chip clock)", "[ui][editor][registry][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    const auto& reg = rig.editor->getRegistry();
    const std::map<juce::String, int> aliasCounts {
        { "lower.tick.rate", 3 },   { "upper.tick.rate", 3 },   { "lower.osc1.filter", 2 }, { "lower.osc2.filter", 2 }, { "lower.osc3.filter", 2 },
        { "upper.osc3.filter", 2 }, { "lower.osc3.mute", 2 },   { "upper.osc3.mute", 2 },   { "chip.clock", 2 },         { "lower.tick.sync", 4 },
        { "lower.tick.mult", 8 },   { "lower.filter.topology", 2 }, { "lower.porta.mode", 2 }, { "lower.osc1.wave", 9 },  { "lower.filter.mode", 8 },
        { "lower.chip.model", 2 },  { "lower.restart.policy", 3 }
    };
    for (const auto& [id, count] : aliasCounts)
    {
        INFO (id);
        int found = 0;
        for (const auto& e : reg.entries())
            if (e.paramId == id && e.control == "SegmentedSwitch")
            {
                ++found;
                CHECK (e.captions == count);
            }
        CHECK (found >= 1);
    }
    // chip.clock has a switch on each part's Table page: the Lower page's is the primary, the Upper page's a secondary.
    int clocks = 0;
    for (const auto& e : reg.entries())
        clocks += e.paramId == "chip.clock" ? 1 : 0;
    CHECK (clocks == 2);
}
