// T-15: the ApplyGate hold around a program apply or a state restore ends when the code inside it
// throws (the exception still propagates), so the audio side never keeps old values for good.
#include <catch2/catch_test_macros.hpp>

#include "PresetTestHelpers.h"
#include "common/params/GlobalParams.h"

#include <stdexcept>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
/** Throws on a value change while armed; with `once`, only the first. Counts the gesture begins and ends. */
struct ThrowingListener final : juce::AudioProcessorParameter::Listener
{
    bool armed = true;
    bool once = false;
    int gestureBegins = 0, gestureEnds = 0;
    void parameterValueChanged (int, float) override
    {
        if (! armed)
            return;
        if (once)
            armed = false;
        throw std::runtime_error ("listener");
    }
    void parameterGestureChanged (int, bool starting) override { ++(starting ? gestureBegins : gestureEnds); }
};

/** Throws only if the runtime value says so (a volatile read the optimiser cannot see through), so no
    compiler can prove the code after a CHECK_THROWS_AS around it unreachable (MSVC C4702). */
volatile bool gThrowNow = true;
void throwWhenAsked()
{
    if (gThrowNow)
        throw std::runtime_error ("x");
}

void processOneBlock (PresetRig& rig)
{
    juce::AudioBuffer<float> buf (2, 64);
    buf.clear();
    juce::MidiBuffer none;
    rig.proc.processBlock (buf, none);
}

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
    // The host saw as many "end edit" as "begin edit" for the parameter whose write threw.
    CHECK (l.gestureBegins >= 1);
    CHECK (l.gestureBegins == l.gestureEnds);

    pm.applyProgram (p, -1, false, false);
    CHECK (rig.matches (i, rawOf (rig, id), pm.getSchema().spec (i).hi));
    CHECK (gate.holdDepth() == 0);
    CHECK (audioCanRead (gate));
}

TEST_CASE ("Hold guard: ScopedHold ends the hold on a throw and does not swallow it", "[presets][gate][guard]")
{
    ApplyGate gate;
    int insideDepth = -1;
    CHECK_THROWS_AS (([&]
                      {
                          const ApplyGate::ScopedHold h (gate);
                          insideDepth = gate.holdDepth();
                          throwWhenAsked();
                      }()),
                     std::runtime_error);
    CHECK (insideDepth == 1);
    CHECK (gate.holdDepth() == 0);
    CHECK (audioCanRead (gate));
}

TEST_CASE ("Hold guard: a throw inside a host state restore ends the hold; the next block reads the new values", "[presets][gate][guard]")
{
    PresetRig rig;
    rig.prepare();
    processOneBlock (rig);
    const int before = rig.proc.getBlockParams().splitPoint;
    const int target = before == 72 ? 50 : 72;

    // Through the state tree (a parameter set reaches the tree only by a timer). The throw comes from the
    // LAST parameter the restore writes, so the split point is written before it.
    auto& tree = rig.proc.getState().state;
    tree.getChildWithProperty ("id", juce::String (ParamID::keySplitPoint)).setProperty ("value", target, nullptr);
    REQUIRE (static_cast<int> (rig.get (ParamID::keySplitPoint)) == target);
    auto lastChild = tree.getChild (tree.getNumChildren() - 1);
    const juce::String lastId = lastChild.getProperty ("id").toString();
    REQUIRE (lastId != juce::String (ParamID::keySplitPoint));
    auto* lastParam = rig.proc.getState().getParameter (lastId);
    REQUIRE (lastParam != nullptr);
    const float lastOld = lastParam->getValue();
    lastChild.setProperty ("value", lastParam->convertFrom0to1 (lastOld < 0.5f ? 1.0f : 0.0f), nullptr);
    juce::MemoryBlock st;
    rig.proc.getStateInformation (st);
    rig.set (ParamID::keySplitPoint, static_cast<float> (before));
    lastParam->setValueNotifyingHost (lastOld);
    processOneBlock (rig);
    REQUIRE (rig.proc.getBlockParams().splitPoint == before);

    INFO ("thrower: " << lastId);
    ThrowingListener l;
    l.once = true;
    lastParam->addListener (&l);
    // setStateInformation -> withParametersHeld -> state replace -> tree listeners -> the listener throws.
    CHECK_THROWS_AS (rig.proc.setStateInformation (st.getData(), static_cast<int> (st.getSize())), std::runtime_error);
    lastParam->removeListener (&l);
    CHECK (static_cast<int> (rig.get (ParamID::keySplitPoint)) == target);
    CHECK (rig.presets().getGate().holdDepth() == 0);

    const auto heldBefore = rig.proc.getHeldBlocks();
    processOneBlock (rig);
    CAPTURE (before, target, rig.proc.getBlockParams().splitPoint, heldBefore, rig.proc.getHeldBlocks());
    CHECK (rig.proc.getHeldBlocks() == heldBefore);         // this block was not held
    CHECK (rig.proc.getBlockParams().splitPoint == target); // and it read the new value

    // The applying counter is back to 0: a user edit marks the program modified again.
    rig.presets().applyProgram (makeInitProgram (rig.presets().getSchema()), -1, false, false);
    REQUIRE_FALSE (rig.presets().isModified());
    rig.set (ParamID::keySplitPoint, 40.0f);
    CHECK (rig.presets().isModified());
}

TEST_CASE ("Hold guard: nested holds (an apply inside withParametersHeld) unwind fully on a throw", "[presets][gate][guard]")
{
    PresetRig rig;
    rig.prepare();
    auto& pm = rig.presets();
    auto& gate = pm.getGate();
    auto p = makeInitProgram (pm.getSchema());
    const int i = pm.getSchema().toneParam (0, 0);
    p.values[static_cast<size_t> (i)] = pm.getSchema().spec (i).hi;
    auto* param = rig.proc.getState().getParameter (pm.getSchema().spec (i).id);
    REQUIRE (param != nullptr);

    ThrowingListener l;
    l.once = true;
    param->addListener (&l);
    int depthInside = -1;
    CHECK_THROWS_AS (pm.withParametersHeld ([&]
                                            {
                                                depthInside = gate.holdDepth();
                                                pm.applyProgram (p, -1, false, false);
                                            }),
                     std::runtime_error);
    param->removeListener (&l);

    CHECK (depthInside == 1);
    CHECK (gate.holdDepth() == 0);
    CHECK_FALSE (gate.isHolding());
    const auto heldBefore = rig.proc.getHeldBlocks();
    processOneBlock (rig);
    CHECK (rig.proc.getHeldBlocks() == heldBefore);
    CHECK (l.gestureBegins >= 1);
    CHECK (l.gestureBegins == l.gestureEnds);
}
