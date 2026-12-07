// T-15: the ApplyGate hold around a program apply or a state restore ends when the code inside it
// throws (the exception still propagates), so the audio side never keeps old values for good.
#include <catch2/catch_test_macros.hpp>

#include "PresetTestHelpers.h"

#include <stdexcept>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
struct ThrowingListener final : juce::AudioProcessorParameter::Listener
{
    bool armed = true;
    void parameterValueChanged (int, float) override
    {
        if (armed)
            throw std::runtime_error ("listener");
    }
    void parameterGestureChanged (int, bool) override {}
};

/** What the audio thread would do first: a read of the sequence that is usable (even, unchanged). */
bool audioCanRead (ApplyGate& gate)
{
    const auto token = gate.beginRead();
    return gate.endRead (token);
}

float rawOf (PresetRig& rig, const juce::String& id) { return rig.proc.getState().getRawParameterValue (id)->load(); }
} // namespace

TEST_CASE ("Hold guard: a throwing restore in withParametersHeld still ends the hold", "[presets][gate][guard]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    auto& gate = pm.getGate();

    CHECK_THROWS_AS (pm.withParametersHeld ([] { throw std::runtime_error ("restore"); }), std::runtime_error);
    CHECK (gate.holdDepth() == 0);
    CHECK_FALSE (gate.isHolding());
    CHECK (audioCanRead (gate));

    // A following apply reaches what the audio side reads, and user edits are seen as edits again.
    auto p = makeInitProgram (pm.getSchema());
    const int i = pm.getSchema().toneParam (0, 0);
    const auto id = pm.getSchema().spec (i).id;
    const float other = pm.getSchema().spec (i).hi;
    REQUIRE_FALSE (rig.matches (i, rawOf (rig, id), other));
    p.values[static_cast<size_t> (i)] = other;
    pm.applyProgram (p, -1, false, false);
    CHECK (rig.matches (i, rawOf (rig, id), other));
    CHECK (gate.holdDepth() == 0);
    CHECK (audioCanRead (gate));

    REQUIRE_FALSE (pm.isModified());
    rig.set (id, pm.getSchema().spec (i).lo);
    CHECK (pm.isModified());
}

TEST_CASE ("Hold guard: a throw while a program is written still ends the hold", "[presets][gate][guard]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    auto& gate = pm.getGate();
    const int i = pm.getSchema().toneParam (0, 0);
    const auto id = pm.getSchema().spec (i).id;
    auto* param = rig.proc.getState().getParameter (id);
    REQUIRE (param != nullptr);

    auto p = makeInitProgram (pm.getSchema());
    p.values[static_cast<size_t> (i)] = pm.getSchema().spec (i).hi;
    REQUIRE_FALSE (rig.matches (i, rawOf (rig, id), pm.getSchema().spec (i).hi));

    ThrowingListener l;
    param->addListener (&l);
    CHECK_THROWS_AS (pm.applyProgram (p, -1, false, false), std::runtime_error);
    l.armed = false;
    param->removeListener (&l);

    CHECK (gate.holdDepth() == 0);
    CHECK_FALSE (gate.isHolding());
    CHECK (audioCanRead (gate));

    pm.applyProgram (p, -1, false, false);
    CHECK (rig.matches (i, rawOf (rig, id), pm.getSchema().spec (i).hi));
    CHECK (gate.holdDepth() == 0);
    CHECK (audioCanRead (gate));
}

TEST_CASE ("Hold guard: ScopedHold ends the hold on a throw and does not swallow it", "[presets][gate][guard]")
{
    ApplyGate gate;
    CHECK_THROWS_AS (([&]
                      {
                          const ApplyGate::ScopedHold h (gate);
                          if (! gate.isHolding())
                              throw std::logic_error ("not held");
                          throw std::runtime_error ("x");
                      }()),
                     std::runtime_error);
    CHECK (gate.holdDepth() == 0);
    CHECK (audioCanRead (gate));
}
