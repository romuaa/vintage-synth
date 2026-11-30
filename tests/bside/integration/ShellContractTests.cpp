// What the shared skeleton demands of an instrument (docs/architecture.md 8.2.5, "To do in S1b"),
// tested with a second instrument in a B-Side test build: the name comes from the instrument, a
// missing shared parameter or a missing initPresets call fails clearly at construction in every
// build type. (The static_asserts that the per-block hooks are noexcept are compile-time: a hook
// without noexcept does not build.)
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "../ui/BSideEditorRig.h" // VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN
#include "bside/PluginProcessor.h"
#include "bside/presets/BSidePresets.h"
#include "common/params/GlobalParams.h"
#include "common/shell/InstrumentEditor.h"

#include <string>

namespace
{
struct JuceEnv
{
    juce::ScopedJuceInitialiser_GUI init;
};

/** A minimal second instrument on the skeleton, with switches for the two mistakes. It reuses
    B-Side's part, parameters and presets; only its identity differs. */
class MiniProcessor final : public vs::shell::BiTimbralProcessor<MiniProcessor, bs::Part, bs::BSideParams>
{
    using Base = vs::shell::BiTimbralProcessor<MiniProcessor, bs::Part, bs::BSideParams>;
    friend Base;

public:
    static constexpr const char* kName = "Mini Test Instrument";
    static constexpr const char* kStateTag = "MiniTestState";
    static constexpr int kStateVersion = 1;
    static void migrateState (juce::ValueTree&) {}

    /** `layout` is the parameter list; `callInitPresets` false is the forgotten call. */
    MiniProcessor (juce::AudioProcessorValueTreeState::ParameterLayout layout, bool callInitPresets) : Base (std::move (layout))
    {
        if (callInitPresets)
        {
            auto schema = bs::makeBSideSchema (*this);
            auto factory = bs::makeBSideFactoryBank (schema);
            initPresets (std::move (schema), std::move (factory), "Mini Test");
        }
    }

private:
    void readInstrumentParams (bs::BSideParams&) const noexcept {}
    void applyInstrumentParams (const bs::BSideParams&) noexcept {}
    float partPan (const bs::BSideParams&, int) const noexcept { return 0.0f; }
    void prepareParts (double hostRate, int maxBlock, int osFactor, int)
    {
        for (auto& p : parts)
            p.prepare (hostRate, maxBlock, osFactor, bs::PartParams {}, 0);
    }
    double synthTailSeconds() const noexcept { return 0.0; }
    bs::Part& part (int p) noexcept { return parts[static_cast<size_t> (p == 0 ? 0 : 1)]; }
    const bs::Part& part (int p) const noexcept { return parts[static_cast<size_t> (p == 0 ? 0 : 1)]; }

    std::array<bs::Part, 2> parts;
};

/** B-Side's layout without one group of the shared parameters (the appenders of common/params). */
enum class Group { MasterVolume, KeyMix, Effects, ArpSeq, Limiter };

juce::AudioProcessorValueTreeState::ParameterLayout layoutWithout (Group skipped)
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    if (skipped != Group::MasterVolume)
        vs::addMasterVolume (layout);
    if (skipped != Group::KeyMix)
        vs::addKeyMixParameters (layout);
    if (skipped != Group::Effects)
        vs::addFxParameters (layout);
    if (skipped != Group::ArpSeq)
        vs::addArpSeqParameters (layout);
    if (skipped != Group::Limiter)
        vs::addLimiterParameters (layout);
    return layout;
}
} // namespace

TEST_CASE ("Skeleton: the plugin name comes from the instrument, not from the build", "[shell][identity]")
{
    JuceEnv env;
    MiniProcessor mini (bs::createParameterLayout(), true);
    CHECK (mini.getName() == "Mini Test Instrument");
    CHECK (mini.getName() != JucePlugin_Name); // this test build is the B-Side plugin's

    bs::BSideProcessor bside;
    CHECK (bside.getName() == "Exitium B-Side");
    CHECK (bside.getName() == JucePlugin_Name);
    CHECK (juce::String (bs::BSideProcessor::kName) == JucePlugin_Name);
}

TEST_CASE ("Product name: B-Side's own editor (not the placeholder) shows getName() split into company and product, and the project version in the frame (9.3.8)", "[shell][identity][editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    JuceEnv env;
    bs::BSideProcessor bside;
    std::unique_ptr<juce::AudioProcessorEditor> made (bside.createEditor());
    auto* editor = dynamic_cast<bs::ui::BSideEditor*> (made.get());
    REQUIRE (editor != nullptr);
    CHECK (dynamic_cast<vs::shell::InstrumentEditor*> (made.get()) == nullptr);

    // 9.3.8: the block at the foot of the rail: "EXITIUM", "B-Side", the build's version, all from getName().
    auto& block = editor->getFrame().getProductBlock();
    CHECK (block.getProductName().fullName() == bside.getName());
    CHECK (block.getProductName().company == "Exitium");
    CHECK (block.getProductName().product == "B-Side");
    CHECK (block.getProductName().version == JucePlugin_VersionString);
    CHECK (block.getLines()[0] == "EXITIUM");
    CHECK (block.getLines()[1] == "B-Side");
    CHECK (block.getLines()[2] == JucePlugin_VersionString);
    CHECK (block.getTitle() == bside.getName() + ", version " + JucePlugin_VersionString);
    const auto handler = block.createAccessibilityHandler();
    REQUIRE (handler != nullptr);
    CHECK (handler->getRole() == juce::AccessibilityRole::staticText);

    // Not a control: no mouse, no focus.
    bool onThis = true, onChildren = true;
    block.getInterceptsMouseClicks (onThis, onChildren);
    CHECK (! onThis);
    CHECK (! block.getWantsKeyboardFocus());

    // The block lies inside the rail, above the help line, inside the window.
    const auto b = editor->getLocalArea (&block, block.getLocalBounds());
    CHECK (editor->getLocalBounds().contains (b));
    CHECK (editor->getLocalArea (&editor->getFrame().getRail(), editor->getFrame().getRail().getLocalBounds()).contains (b));

    // The name is the processor's own, never a literal of the shared frame: the skeleton's default editor of a second
    // instrument still shows its own name.
    MiniProcessor mini (bs::createParameterLayout(), true);
    std::unique_ptr<juce::AudioProcessorEditor> other (mini.createEditor());
    auto* otherEditor = dynamic_cast<vs::shell::InstrumentEditor*> (other.get());
    REQUIRE (otherEditor != nullptr);
    CHECK (otherEditor->getProductName().fullName() == "Mini Test Instrument");
    CHECK (otherEditor->getProductName().version == JucePlugin_VersionString); // the skeleton's default editor passes the version too
    CHECK (otherEditor->getNameLine().getText() == juce::String ("Mini Test Instrument  ") + JucePlugin_VersionString);
}

TEST_CASE ("Skeleton: a complete instrument constructs and verifies", "[shell][contract]")
{
    JuceEnv env;
    MiniProcessor mini (bs::createParameterLayout(), true);
    CHECK_NOTHROW (mini.verifyConstructed());
    CHECK (mini.getNumPrograms() == 64);
}

TEST_CASE ("Skeleton: a missing shared parameter fails at construction, naming it", "[shell][contract]")
{
    JuceEnv env;
    struct Case
    {
        Group skipped;
        const char* firstMissingId; // the first ID of that group the skeleton tries to bind
    };
    for (const auto& c : { Case { Group::MasterVolume, vs::ParamID::masterVolume }, Case { Group::KeyMix, vs::ParamID::keyMode },
                           Case { Group::Effects, "fx.chorus.mode" }, Case { Group::ArpSeq, "arp.mode" },
                           Case { Group::Limiter, vs::ParamID::masterLimiter } })
    {
        INFO ("missing group, first ID " << c.firstMissingId);
        try
        {
            MiniProcessor mini (layoutWithout (c.skipped), true);
            FAIL ("the constructor accepted a layout without " << c.firstMissingId);
        }
        catch (const vs::ConfigError& e)
        {
            CHECK (std::string (e.what()).find (c.firstMissingId) != std::string::npos);
        }
    }
}

TEST_CASE ("Skeleton: a forgotten initPresets call is reported by name at the first check", "[shell][contract]")
{
    JuceEnv env;
    MiniProcessor mini (bs::createParameterLayout(), false);
    REQUIRE_THROWS_AS (mini.verifyConstructed(), vs::ConfigError);
    try
    {
        mini.verifyConstructed();
    }
    catch (const vs::ConfigError& e)
    {
        CHECK (std::string (e.what()).find ("Mini Test Instrument") != std::string::npos);
        CHECK (std::string (e.what()).find ("initPresets") != std::string::npos);
    }
    // Every use of the presets reports the same mistake instead of dereferencing a null pointer.
    CHECK_THROWS_AS (mini.getNumPrograms(), vs::ConfigError);
    CHECK_THROWS_AS (mini.getProgramName (0), vs::ConfigError);
    CHECK_THROWS_AS (mini.getPresets(), vs::ConfigError);
    juce::MemoryBlock state;
    CHECK_THROWS_AS (mini.getStateInformation (state), vs::ConfigError);
}
