// Automation follow (docs/architecture.md 9.6, 9.9.10): every one of B-Side's 204 parameters at min, default, a random
// value and max, set from another thread as host automation does, shows within one tick on every binding and in the
// parameter's own text (the cutoff included, after a change of model or variation); and after program changes, Init, tone
// loads and a session restore. The marks and pictures of later steps (E3 to E5, E8) extend checkEverythingFollows.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "bside/params/CutoffText.h"

#include <catch2/catch_approx.hpp>
#include <random>

using namespace bs::itest;
using Catch::Approx;
namespace ui = vs::ui;

namespace
{
/** Every binding of every parameter draws the mirror's value (its prepared drawing data, not a fresh read), the mirror
    holds the parameter's value, and the primaries show the parameter's own text. */
void checkEverythingFollows (EditorRig& rig, const juce::String& when)
{
    rig.render (64); // the engine reads the parameters (seqlock block read)
    auto& ed = *rig.editor;
    auto& mirror = ed.getMirror();
    for (int i = 0; i < mirror.size(); ++i)
    {
        auto& p = mirror.parameter (i);
        INFO (when << ": " << p.paramID);
        REQUIRE (sameBits (mirror.value (i), p.getValue()));
    }
    for (const auto& e : ed.getRegistry().entries())
    {
        juce::String why;
        INFO (when << ": " << e.paramId << " on " << e.page << " (" << why << ")");
        REQUIRE (e.view->showsMirroredValue (why));
        if (auto* b = dynamic_cast<const ui::BoundComponent*> (e.view))
        {
            auto& p = mirror.parameter (mirror.indexOf (e.paramId));
            const auto label = p.getLabel();
            REQUIRE (b->shownText() == p.getCurrentValueAsText() + (label.isEmpty() ? juce::String() : " " + label));
        }
    }
}
} // namespace

TEST_CASE ("Automation follow: every B-Side parameter at min, default and a random value, set from another thread, shows within one tick", "[ui][editor][follow][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& mirror = rig.editor->getMirror();
    REQUIRE (mirror.size() == 204);
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> uni (0.0f, 1.0f);
    for (int i = 0; i < mirror.size(); ++i)
    {
        auto& p = mirror.parameter (i);
        // Four values in a row, 20 ms apart (inside the marker window): each must be drawn.
        for (float v : { 0.0f, p.getDefaultValue(), uni (rng), 1.0f })
        {
            hostWrite (p, v);
            rig.tick();
            checkEverythingFollows (rig, p.paramID + " = " + juce::String (v));
        }
    }
}

TEST_CASE ("Automation follow: the cutoff text follows a change of model or variation", "[ui][editor][follow][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    // The text of the cutoff is the parameter's own; this step it is still the register value (E2 makes it Hz). The binding
    // is what E1c leaves in place: each cutoff parameter reads its own part's model and variation.
    for (const char* part : { "lower.", "upper." })
    {
        auto* cutoff = dynamic_cast<bs::CutoffParameter*> (rig.proc.getState().getParameter (juce::String (part) + "filter.cutoff"));
        REQUIRE (cutoff != nullptr);
        CHECK (cutoff->isBound());
    }
    auto* lower = dynamic_cast<bs::CutoffParameter*> (rig.proc.getState().getParameter ("lower.filter.cutoff"));
    auto* upper = dynamic_cast<bs::CutoffParameter*> (rig.proc.getState().getParameter ("upper.filter.cutoff"));
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("lower.chip.variation", 20.0f);
    rig.set ("upper.chip.model", 1.0f);
    rig.set ("upper.chip.variation", 90.0f);
    rig.tick();
    CHECK (lower->currentModelAndVariation().model == 0);
    CHECK (lower->currentModelAndVariation().variationPercent == Approx (20.0));
    CHECK (upper->currentModelAndVariation().model == 1);
    CHECK (upper->currentModelAndVariation().variationPercent == Approx (90.0));
    checkEverythingFollows (rig, "model and variation changed");
    rig.set ("lower.chip.model", 1.0f);
    rig.tick();
    CHECK (lower->currentModelAndVariation().model == 1);
    checkEverythingFollows (rig, "lower model back to B");
}

TEST_CASE ("Automation follow: after program changes, Init, tone loads and a session restore", "[ui][editor][follow][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    for (int program : { 9, 2, 40, 63 })
    {
        pm.selectProgram (program);
        rig.tick();
        checkEverythingFollows (rig, "program " + juce::String (program));
    }
    pm.initialise();
    rig.tick();
    checkEverythingFollows (rig, "Init");

    pm.selectProgram (12);
    const auto tone = pm.captureTone (0);
    pm.selectProgram (5);
    pm.applyTone (tone, 1);
    rig.tick();
    checkEverythingFollows (rig, "tone into Upper");

    juce::MemoryBlock state;
    pm.selectProgram (20);
    rig.proc.getStateInformation (state);
    pm.selectProgram (0);
    rig.tick();
    std::thread ([&] { rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize())); }).join();
    rig.tick();
    checkEverythingFollows (rig, "session restore");
}

TEST_CASE ("Automation follow: the cutoff control refreshes its text when the part's chip model or variation changes (addTextDependency, 9.9.3.2)", "[ui][editor][follow][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    // E1c's cutoff text is still the register, which does not depend on the model. Give each cutoff a test-only text that does
    // (as E2's Hz text will), so that a control that does not follow the model and the variation shows a stale text.
    for (const char* part : { "lower.", "upper." })
    {
        auto* cutoff = dynamic_cast<bs::CutoffParameter*> (rig.proc.getState().getParameter (juce::String (part) + "filter.cutoff"));
        REQUIRE (cutoff != nullptr);
        cutoff->setTextOverrideForTests ([cutoff] (float) {
            const auto mv = cutoff->currentModelAndVariation();
            return "m" + juce::String (mv.model) + " v" + juce::String (juce::roundToInt (mv.variationPercent));
        });
    }
    rig.tick();
    for (const char* part : { "lower.", "upper." })
    {
        const auto id = juce::String (part) + "filter.cutoff";
        auto* entry = primaryOf (rig.editor->getRegistry(), id);
        REQUIRE (entry != nullptr);
        const auto* control = dynamic_cast<const ui::BoundComponent*> (entry->view);
        REQUIRE (control != nullptr);
        // The editor was made before the override: a change of the model must refresh the text.
        rig.set (juce::String (part) + "chip.model", 0.0f);
        rig.tick();
        INFO (id);
        CHECK (control->drawnText().startsWith ("m0 v50"));
        rig.set (juce::String (part) + "chip.variation", 20.0f);
        rig.tick();
        CHECK (control->drawnText().startsWith ("m0 v20"));
        rig.set (juce::String (part) + "chip.model", 1.0f);
        rig.tick();
        CHECK (control->drawnText().startsWith ("m1 v20"));
        // The other part's model does not touch this part's text.
        const auto other = juce::String (part) == "lower." ? "upper." : "lower.";
        rig.set (juce::String (other) + "chip.variation", 77.0f);
        rig.tick();
        CHECK (control->drawnText().startsWith ("m1 v20"));
        rig.set (juce::String (other) + "chip.variation", 50.0f); // back to the default for the next part's expectations
        rig.tick();
    }
}
