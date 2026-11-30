// The Filter + Chip page (docs/architecture.md 9.9.3.2, 9.9.4.3, 9.9.4.5, 9.9.4.6, 9.9.10): the filter picture against the chip
// filter's own response by a path the picture does not use, the cutoff the picture takes against the one the processor's voice
// filter gets, the three mode toggles over all 8 x 3 flips, the cutoff handle's mapping in both directions and its gestures,
// the routing picture, the layout of the cutoff control, and the picture's follow rules. Goldens: golden/filter_*.
// Hidden: "[.filtershots]" writes the page at 75, 100 and 200 % for human review ($VS_UISHOT_DIR).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "bside/chip/Filter.h"
#include "bside/params/PartMappings.h"
#include "bside/ui/FilterChipPage.h"
#include "bside/ui/FilterModeToggles.h"
#include "bside/ui/RoutingView.h"
#include "bside/ui/models/ChipFilterResponse.h"
#include "bside/ui/models/FilterModeBits.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

using namespace bs::itest;
using Catch::Approx;
namespace ui = vs::ui;
namespace model = bs::ui::model;
using vs::bside::chip::Filter;
using vs::bside::chip::Model;

namespace
{
constexpr double kRate = 96000.0;

/** The magnitude (dB) of `f`'s response at `hz`, MEASURED: a sine of -60 dBFS through Filter::process (the filter's own
    sample path, which the picture's Filter::linearPart and Filter::response do not use), the output's sine and cosine part
    fitted by least squares after the filter has settled. */
double measuredDb (Filter& f, double hz, double rate)
{
    constexpr double amplitude = 0.001; // -60 dBFS
    const double w = 2.0 * std::numbers::pi * hz / rate;
    const int settle = 6000;
    const int window = std::max (4800, static_cast<int> (std::ceil (4.0 * rate / hz)));
    f.reset();
    double ss = 0.0, sc = 0.0, cc = 0.0, ys = 0.0, yc = 0.0;
    for (int n = 0; n < settle + window; ++n)
    {
        const float x = static_cast<float> (amplitude * std::sin (w * static_cast<double> (n)));
        const double y = static_cast<double> (f.process (x));
        if (n < settle)
            continue;
        const double s = std::sin (w * static_cast<double> (n)), c = std::cos (w * static_cast<double> (n));
        ss += s * s;
        sc += s * c;
        cc += c * c;
        ys += y * s;
        yc += y * c;
    }
    const double det = ss * cc - sc * sc;
    const double a = (ys * cc - yc * sc) / det, b = (yc * ss - ys * sc) / det;
    return 20.0 * std::log10 (std::sqrt (a * a + b * b) / amplitude);
}

bs::PartParams paramsFor (int modelChoice, float cutoff, int resonance, int mode, float variation, float offsetPercent, int resolution = 0)
{
    bs::PartParams p;
    p.chipModel = modelChoice;
    p.filterCutoff = cutoff;
    p.filterResonance = resonance;
    p.filterMode = mode;
    p.chipVariation = variation;
    p.macroCutoffOffset = offsetPercent;
    p.chipResolution = resolution;
    return p;
}

/** A filter configured by hand (not through ChipFilterResponse): model, variation 0 ... 1, register, resonance, mode choice. */
Filter referenceFilter (Model m, float variation, double cutoffRegister, int resonance, int modeChoice)
{
    Filter f;
    f.prepare (m, kRate, variation);
    f.setCutoff (static_cast<float> (cutoffRegister));
    f.setResonance (resonance);
    // the mode bits of the 8 choices, written out here: Off, Low, Band, High, Low+Band, Band+High, Low+High, All
    constexpr int bits[8] { 0, 1, 2, 4, 3, 6, 5, 7 };
    f.setMode (static_cast<std::uint8_t> (bits[modeChoice] << 4));
    return f;
}

juce::MouseEvent mouseEvent (juce::Component& c, juce::Point<float> pos, juce::ModifierKeys mods = {}, int clicks = 1)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pos, now, clicks, false);
}

/** Mouse events on a graph handle at its parent's coordinates (what the handle's own code reads). */
struct HandleMouse
{
    ui::GraphHandle& h;
    juce::ModifierKeys mods = juce::ModifierKeys();
    juce::Point<float> local (juce::Point<float> parentPoint) const { return parentPoint - h.getBounds().getPosition().toFloat(); }
    void down (juce::Point<float> p) { h.mouseDown (mouseEvent (h, local (p), mods)); }
    void drag (juce::Point<float> p) { h.mouseDrag (mouseEvent (h, local (p), mods)); }
    void up (juce::Point<float> p) { h.mouseUp (mouseEvent (h, local (p), mods)); }
    void doubleClick (juce::Point<float> p) { h.mouseDoubleClick (mouseEvent (h, local (p), mods, 2)); }
};

bs::ui::FilterChipPage& pageOf (EditorRig& rig, int part)
{
    return rig.editor->getFilterChipPage (part);
}

const juce::String kLabels[8] { "Off", "Low", "Band", "High", "Low+Band", "Band+High", "Low+High", "All" };

/** Whether the parameter's text for a choice ("Low+Band", "All", "Off") names the pass. */
bool labelHasPass (const juce::String& label, const juce::String& pass)
{
    if (label == "All")
        return true;
    return juce::StringArray::fromTokens (label, "+", "").contains (pass);
}

/** The label a choice of `filter.mode` must have for these bits, built from the three toggles' names (not from the
    choice order): the parameter's own text for the choice a flip must land on. */
juce::String labelForBits (int bits)
{
    if (bits == 0)
        return "Off";
    if (bits == 7)
        return "All";
    juce::StringArray names;
    if ((bits & 1) != 0)
        names.add ("Low");
    if ((bits & 2) != 0)
        names.add ("Band");
    if ((bits & 4) != 0)
        names.add ("High");
    return names.joinIntoString ("+");
}
} // namespace

// =================================================================================================
// The filter curve against the chip filter's own response
// =================================================================================================

TEST_CASE ("Filter curve: the picture's magnitude equals the chip filter's measured response to a sine (both models, the other model dashed)",
           "[ui][editor][filterchip][bside-ui]")
{
    // Tolerance: 0.2 dB for BOTH models. The contract left Model A's "to confirm in E4": Model A's output functions (a static
    // quintic of the low-pass state, a cubic leak in the band-pass) are nonlinear, but at -60 dBFS their higher terms change the
    // fundamental by far less than a thousandth of a dB (measured worst case over this grid: 0.0002 dB; Model B 0.00002 dB),
    // so Model A needs no wider band than Model B. A wider one would hide a wrong variation (Model A at 30 % against 50 % differs
    // by more than 1 dB over the grid) or a wrong mode bit.
    constexpr double kToleranceDb = 0.2;
    constexpr double kFloorDb = -90.0; // below this the float output's resolution dominates the measurement
    model::ChipFilterResponse response;
    response.prepare (kRate);
    constexpr float offsetPercent = 8.0f; // a non-zero cutoff offset: 8 % = +163.8 register units
    int compared = 0, total = 0;
    double worst = 0.0;
    for (int modelChoice = 0; modelChoice < 2; ++modelChoice)
        for (float cutoff : { 250.0f, 1000.0f, 1800.0f })
            for (int resonance : { 0, 7, 15 })
                for (int mode : { 1, 2, 3 }) // Low, Band, High
                {
                    const float variation = 30.0f;
                    response.update (paramsFor (modelChoice, cutoff, resonance, mode, variation, offsetPercent));
                    const double register_ = std::clamp (static_cast<double> (cutoff) + 8.0 * 20.47, 0.0, 2047.0);
                    auto own = referenceFilter (modelChoice == 0 ? Model::A : Model::B, 0.3f, register_, resonance, mode);
                    auto other = referenceFilter (modelChoice == 0 ? Model::B : Model::A, 0.5f, register_, resonance, mode);
                    for (int i = 0; i < 24; ++i)
                    {
                        const double hz = 30.0 * std::pow (kRate / 4.0 / 30.0, static_cast<double> (i) / 23.0);
                        const double wantOwn = measuredDb (own, hz, kRate), wantOther = measuredDb (other, hz, kRate);
                        total += 2;
                        INFO ("model " << modelChoice << " cutoff " << cutoff << " resonance " << resonance << " mode " << mode << " at " << hz << " Hz");
                        if (wantOwn > kFloorDb)
                        {
                            ++compared;
                            worst = std::max (worst, std::abs (wantOwn - response.mainDb (hz)));
                            CHECK (response.mainDb (hz) == Approx (wantOwn).margin (kToleranceDb));
                        }
                        if (wantOther > kFloorDb)
                        {
                            ++compared;
                            worst = std::max (worst, std::abs (wantOther - response.otherDb (hz)));
                            CHECK (response.otherDb (hz) == Approx (wantOther).margin (kToleranceDb));
                        }
                    }
                }
    CHECK (total == 2 * 3 * 3 * 3 * 2 * 24);
    CHECK (compared > total * 9 / 10); // the floor leaves most points in
    INFO ("worst deviation " << worst << " dB");
    CHECK (worst < kToleranceDb);
}

TEST_CASE ("Filter curve: mode Off draws nothing through (the floor) and the note says so", "[ui][editor][filterchip][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    model::ChipFilterResponse response;
    response.prepare (kRate);
    for (int modelChoice = 0; modelChoice < 2; ++modelChoice)
    {
        response.update (paramsFor (modelChoice, 1000.0f, 5, 0, 50.0f, 0.0f));
        for (double hz : { 20.0, 500.0, 5000.0, 20000.0 })
        {
            CHECK (response.mainDb (hz) <= -100.0);
            CHECK (response.otherDb (hz) <= -100.0);
        }
    }
    EditorRig rig;
    auto& page = pageOf (rig, 0);
    rig.set ("lower.filter.mode", 0.0f);
    rig.tick();
    CHECK (page.getCurveView().getNote() == "Nothing passes");
    rig.set ("lower.filter.mode", 1.0f);
    rig.tick();
    CHECK (page.getCurveView().getNote().isEmpty());
}

TEST_CASE ("Filter curve: the cutoff the picture takes and its filter equal the processor's voice filter at rest, offset and resolution included",
           "[ui][editor][filterchip][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    for (int resolution = 0; resolution < 2; ++resolution)
        for (int modelChoice = 0; modelChoice < 2; ++modelChoice)
        {
            EditorRig rig;
            INFO ("resolution " << resolution << ", model " << modelChoice);
            rig.set ("lower.chip.model", static_cast<float> (modelChoice));
            rig.set ("lower.chip.variation", 30.0f);
            rig.set ("lower.chip.resolution", static_cast<float> (resolution));
            rig.set ("lower.filter.cutoff", 1100.4f);
            rig.set ("lower.filter.resonance", 9.0f);
            rig.set ("lower.filter.mode", 6.0f); // Low+High
            rig.set ("lower.macro.cutoff_offset", 8.3f);
            rig.tick();
            rig.tick();

            // a note at rest through the processor: note 60 at full velocity, then a few hundred milliseconds
            {
                juce::AudioBuffer<float> buffer (2, 512);
                buffer.clear();
                juce::MidiBuffer midi;
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (127)), 0);
                rig.proc.processBlock (buffer, midi);
            }
            for (int i = 0; i < 40; ++i)
                rig.render (512);
            const auto& part = rig.proc.getLowerPart();
            const bs::NoteVoice* voice = nullptr;
            for (int i = 0; i < bs::Part::kVoices && voice == nullptr; ++i)
                if (part.getVoice (i).active && part.getVoice (i).note == 60)
                    voice = &part.getVoice (i);
            REQUIRE (voice != nullptr);

            auto& page = pageOf (rig, 0);
            const auto& response = page.getResponse();
            // the voice's own filter: its cutoff (the engine's effCutoff), resonance, mode, model
            CHECK (response.cutoffUsed() == Approx (static_cast<double> (voice->filter.cutoff())).margin (1.0e-4));
            CHECK (voice->filter.resonance() == 9);
            CHECK (voice->filter.mode() == 0x50);
            CHECK ((voice->filter.model() == Model::A) == (modelChoice == 0));
            // the cutoff really is the parameter plus the offset (not the bare parameter): 1100.4 + 8.3 % of 2047
            const double want = 1100.4 + 8.3 * 20.47;
            CHECK (static_cast<double> (voice->filter.cutoff()) == Approx (resolution == 1 ? std::floor (want + 0.5) : want).margin (0.01));
            // and the picture's filter has the voice's response at every point (the same rate: the voice's internal rate)
            CHECK (response.rate() == Approx (part.getInternalRate()));
            const auto live = voice->filter.linearPart();
            for (int i = 0; i < model::ChipFilterResponse::kPoints; ++i)
            {
                const double hz = 5.0 * std::pow (4000.0, static_cast<double> (i) / 320.0);
                const double db = 20.0 * std::log10 (std::max (1.0e-6, std::abs (Filter::response (live, hz, part.getInternalRate()))));
                REQUIRE (response.mainDb (hz) == Approx (db).margin (1.0e-6));
            }
        }
}

TEST_CASE ("Filter curve: the update runs once per change of an input, and only for an input (host writes, the rate)", "[ui][editor][filterchip][follow][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.set ("lower.chip.model", 0.0f); // Model A: the variation shows
    rig.tick();
    rig.tick();
    auto& page = pageOf (rig, 0);
    const double probeHz = 1500.0;
    const auto reference = [&] {
        // an independent evaluation of the picture's setting from the parameters
        const auto cutoff = std::clamp (static_cast<double> (rig.param ("lower.filter.cutoff").convertFrom0to1 (rig.param ("lower.filter.cutoff").getValue()))
                                            + static_cast<double> (rig.param ("lower.macro.cutoff_offset").convertFrom0to1 (rig.param ("lower.macro.cutoff_offset").getValue())) * 20.47,
                                        0.0, 2047.0);
        const auto plain = [&] (const juce::String& id) { return rig.param (id).convertFrom0to1 (rig.param (id).getValue()); };
        auto f = referenceFilter (plain ("lower.chip.model") < 0.5f ? Model::A : Model::B, plain ("lower.chip.variation") * 0.01f,
                                  plain ("lower.chip.resolution") > 0.5f ? std::floor (cutoff + 0.5) : cutoff, static_cast<int> (std::lround (plain ("lower.filter.resonance"))),
                                  static_cast<int> (std::lround (plain ("lower.filter.mode"))));
        return 20.0 * std::log10 (std::max (1.0e-6, std::abs (Filter::response (f.linearPart(), probeHz, page.getResponse().rate()))));
    };
    const auto settle = [&] { rig.tick(); rig.tick(); };

    struct Write { const char* id; float plain; };
    // each input of the picture: writing it recomputes the picture exactly once (the host writes from another thread)
    for (const Write w : { Write { "lower.filter.cutoff", 640.0f }, { "lower.filter.resonance", 11.0f }, { "lower.filter.mode", 2.0f },
                           { "lower.chip.variation", 80.0f }, { "lower.macro.cutoff_offset", -25.0f }, { "lower.chip.model", 1.0f }, { "lower.chip.resolution", 1.0f } })
    {
        const int before = page.curveUpdates(), viewBefore = page.getCurveView().recomputeCount();
        hostWrite (rig.param (w.id), rig.param (w.id).convertTo0to1 (w.plain));
        settle();
        INFO (w.id);
        CHECK (page.curveUpdates() == before + 1);
        CHECK (page.getCurveView().recomputeCount() > viewBefore);
        CHECK (page.getResponse().mainDb (probeHz) == Approx (reference()).margin (1.0e-9));
        // and the handle follows
        juce::String why;
        for (const auto& e : rig.editor->getRegistry().entries())
            if (e.page == "filter" && e.part == 0)
                CHECK (e.view->showsMirroredValue (why));
    }
    // the picture changed for the inputs that change the sound: the probe differs between two settings
    {
        rig.set ("lower.chip.model", 1.0f);
        rig.set ("lower.filter.mode", 1.0f);
        rig.set ("lower.filter.cutoff", 400.0f);
        settle();
        const double low = page.getResponse().mainDb (3000.0);
        rig.set ("lower.filter.cutoff", 1600.0f);
        settle();
        CHECK (page.getResponse().mainDb (3000.0) > low + 6.0);
    }
    // unrelated writes (another part, the oscillators, the chip volume, the output) do not recompute anything
    {
        const int before = page.curveUpdates(), viewBefore = page.getCurveView().recomputeCount();
        for (const Write w : { Write { "upper.filter.cutoff", 300.0f }, { "upper.chip.model", 0.0f }, { "lower.osc1.coarse", 5.0f }, { "lower.chip.volume", 7.0f },
                               { "lower.mix.level", -6.0f }, { "lower.filter.key_follow", 40.0f }, { "lower.filter.topology", 1.0f }, { "master.volume", -12.0f } })
        {
            hostWrite (rig.param (w.id), rig.param (w.id).convertTo0to1 (w.plain));
            settle();
        }
        CHECK (page.curveUpdates() == before);
        CHECK (page.getCurveView().recomputeCount() == viewBefore);
    }
    // the internal rate: changing it prepares the filters again (one update), the same rate again does nothing
    {
        auto& feed = rig.proc.getUiFeed();
        const int before = page.curveUpdates();
        const float oldRate = feed.internalRate.load();
        feed.internalRate.store (oldRate * 0.5f);
        settle();
        CHECK (page.getResponse().rate() == Approx (static_cast<double> (oldRate) * 0.5));
        CHECK (page.curveUpdates() == before + 1);
        settle();
        CHECK (page.curveUpdates() == before + 1);
        feed.internalRate.store (oldRate);
        settle();
        CHECK (page.getResponse().rate() == Approx (static_cast<double> (oldRate)));
    }
}

// =================================================================================================
// The mode toggles
// =================================================================================================

TEST_CASE ("Filter mode toggles: every flip of every one of the 8 choices lands on the choice with that bit flipped", "[ui][editor][filterchip][toggles][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    int flips = 0;
    for (int part = 0; part < 2; ++part)
    {
        auto& toggles = pageOf (rig, part).getModeToggles();
        const auto id = bs::ui::prefixOf (part) + "filter.mode";
        for (int choice = 0; choice < 8; ++choice)
            for (int bit = 0; bit < 3; ++bit)
            {
                rig.set (id, static_cast<float> (choice));
                rig.tick();
                // the buttons show the choice: the labels' own names (Low+Band ...), not the bit table
                for (int k = 0; k < 3; ++k)
                    CHECK (toggles.isOn (k) == labelHasPass (kLabels[choice], juce::StringArray { "Low", "Band", "High" }[k]));
                const int wantBits = [&] {
                    int bits = 0;
                    for (int k = 0; k < 3; ++k)
                        if (toggles.isOn (k))
                            bits |= 1 << k;
                    return bits ^ (1 << bit);
                }();
                GestureCounter host (rig.proc);
                toggles.press (bit);
                CHECK (host.begins == 1);
                CHECK (host.ends == 0);
                toggles.release();
                CHECK (host.begins == 1);
                CHECK (host.ends == 1);
                auto& param = rig.param (id);
                const auto text = param.getText (param.getValue(), 0);
                INFO ("part " << part << ", choice " << kLabels[choice] << ", flip " << bit);
                CHECK (text == labelForBits (wantBits));
                rig.tick();
                for (int k = 0; k < 3; ++k)
                    CHECK (toggles.isOn (k) == (((wantBits >> k) & 1) != 0));
                ++flips;
            }
    }
    CHECK (flips == 2 * 8 * 3);
}

TEST_CASE ("Filter mode toggles: all off is Off (nothing passes), a host write moves the buttons, Space and Return flip the focused one, accessibility",
           "[ui][editor][filterchip][toggles][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& toggles = pageOf (rig, 0).getModeToggles();
    auto& param = rig.param ("lower.filter.mode");
    const auto textNow = [&] { return param.getText (param.getValue(), 0); };

    // from Low, switching Low off leaves Off
    rig.set ("lower.filter.mode", 1.0f);
    rig.tick();
    toggles.flip (0);
    CHECK (textNow() == "Off");
    // a host write moves the buttons within a tick
    hostWrite (param, param.convertTo0to1 (7.0f));
    rig.tick();
    CHECK (toggles.isOn (0));
    CHECK (toggles.isOn (1));
    CHECK (toggles.isOn (2));
    hostWrite (param, param.convertTo0to1 (6.0f)); // Low+High
    rig.tick();
    CHECK (toggles.isOn (0));
    CHECK (! toggles.isOn (1));
    CHECK (toggles.isOn (2));
    juce::String why;
    CHECK (toggles.showsMirroredValue (why));

    // Space and Return on a button
    auto& band = toggles.button (1);
    CHECK (band.getWantsKeyboardFocus());
    CHECK (band.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (textNow() == "All");
    CHECK (band.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK (textNow() == "Low+High");
    CHECK (! band.keyPressed (juce::KeyPress ('x')));

    // accessibility: a toggle button named for its part and pass, checked state, the parameter's text as the value
    const juce::String names[3] { "Lower filter passes low", "Lower filter passes band", "Lower filter passes high" };
    rig.tick();
    for (int k = 0; k < 3; ++k)
    {
        auto handler = toggles.button (k).createAccessibilityHandler();
        REQUIRE (handler != nullptr);
        CHECK (handler->getRole() == juce::AccessibilityRole::toggleButton);
        CHECK (handler->getTitle() == names[k]);
        CHECK (handler->getCurrentState().isChecked() == toggles.isOn (k));
        CHECK (handler->getCurrentState().isCheckable());
        REQUIRE (handler->getValueInterface() != nullptr);
        CHECK (handler->getValueInterface()->getCurrentValueAsString() == "Low+High");
    }
    {
        auto handler = toggles.button (2).createAccessibilityHandler();
        REQUIRE (handler->getActions().invoke (juce::AccessibilityActionType::toggle));
        CHECK (textNow() == "Low"); // High off
    }
    // the group itself takes neither mouse nor keys
    CHECK (! toggles.getWantsKeyboardFocus());
    bool onThis = true, onChildren = false;
    toggles.getInterceptsMouseClicks (onThis, onChildren);
    CHECK (! onThis);
    CHECK (onChildren);
    // the page names the combination beside the toggles and agrees
    rig.tick();
    CHECK (pageOf (rig, 0).getPassesCaption() == "Passes: Low");
}

TEST_CASE ("Filter mode toggles are the primary control of filter.mode: all 8 choices reachable and shown, in the parameter's order", "[ui][editor][filterchip][toggles][registry][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    const auto& reg = rig.editor->getRegistry();
    for (int part = 0; part < 2; ++part)
    {
        const auto id = bs::ui::prefixOf (part) + "filter.mode";
        // exactly one entry, the primary: the toggles, labelled "Passes", on the Filter page; no segmented switch for it any more
        int entries = 0;
        for (const auto& e : reg.entries())
            if (e.paramId == id)
            {
                ++entries;
                CHECK (e.placement == ui::Placement::Primary);
                CHECK (e.control == "FilterModeToggles");
                CHECK (e.page == "filter");
            }
        CHECK (entries == 1);
        auto& toggles = pageOf (rig, part).getModeToggles();
        CHECK (toggles.getLabel() == "Passes");
        CHECK (dynamic_cast<const ui::BoundComponent*> (primaryOf (reg, id)->view) == &toggles);

        // the parameter's own choices, in order (the order the engine's mode bits rely on)
        auto& param = rig.param (id);
        REQUIRE (param.getNumSteps() == 8);
        for (int c = 0; c < 8; ++c)
            CHECK (param.getText (param.convertTo0to1 (static_cast<float> (c)), 0) == kLabels[c]);

        // every choice is shown by the buttons and by the caption, and every choice can be reached from Off by the buttons alone
        for (int c = 0; c < 8; ++c)
        {
            rig.set (id, static_cast<float> (c));
            rig.tick();
            INFO ("part " << part << ", choice " << kLabels[c]);
            for (int k = 0; k < 3; ++k)
                CHECK (toggles.isOn (k) == labelHasPass (kLabels[c], juce::StringArray { "Low", "Band", "High" }[k]));
            CHECK (toggles.shownText() == kLabels[c]);
            CHECK (pageOf (rig, part).getPassesCaption() == "Passes: " + kLabels[c]);
        }
        for (int bits = 0; bits < 8; ++bits)
        {
            rig.set (id, 0.0f);
            rig.tick();
            for (int k = 0; k < 3; ++k)
                if (((bits >> k) & 1) != 0)
                    toggles.flip (k);
            rig.tick();
            INFO ("part " << part << ", bits " << bits);
            CHECK (param.getText (param.getValue(), 0) == labelForBits (bits));
        }
    }
}

// =================================================================================================
// The cutoff handle: mapping both ways, clamp, gestures
// =================================================================================================

namespace
{
/** The lowest integer register whose cutoff reaches `hz`, by a plain scan (the contract's rule written out again here), or
    -1 when no register does. */
int lowestRegisterReaching (Model m, double variation, double hz)
{
    for (int v = 0; v <= 2047; ++v)
        if (Filter::cutoffCurveHz (m, static_cast<double> (v), variation) >= hz)
            return v;
    return -1;
}
} // namespace

TEST_CASE ("Filter handle: x maps to the lowest register that reaches the frequency, clamped to the plot, and back", "[ui][editor][filterchip][handle][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int part = 0; part < 2; ++part)
        for (int modelChoice = 0; modelChoice < 2; ++modelChoice)
        {
            const auto p = bs::ui::prefixOf (part);
            rig.set (p + "chip.model", static_cast<float> (modelChoice));
            rig.set (p + "chip.variation", 30.0f);
            rig.tick();
            auto& page = pageOf (rig, part);
            auto& view = page.getCurveView();
            const auto axis = view.frequencyAxis();
            const auto plot = view.plotArea();
            const Model m = modelChoice == 0 ? Model::A : Model::B;
            INFO ("part " << part << ", model " << modelChoice);

            // forward: from the pointer to the cutoff value
            int reached = 0;
            for (int i = -4; i <= 40; ++i)
            {
                const float px = plot.getX() + plot.getWidth() * static_cast<float> (i) / 36.0f; // from a little left of the plot to beyond its right edge
                const double hz = axis.valueAt (axis.clampPx (px));
                const double value = static_cast<double> (page.cutoffValueAtPx (px)) * 2047.0;
                const int lowest = lowestRegisterReaching (m, 0.3, hz);
                INFO ("px " << px << " hz " << hz << " lowest register " << lowest << " value " << value);
                if (lowest < 0)
                {
                    CHECK (value == Approx (2047.0).margin (1.0e-3));
                    continue;
                }
                ++reached;
                // the value lies between the code before and the lowest code that reaches (linear in between: it is the
                // frequency's own place), never at a later code
                CHECK (value <= static_cast<double> (lowest) + 1.0e-3);
                CHECK (value >= static_cast<double> (std::max (0, lowest - 1)) - 1.0e-3);
                if (lowest > 0)
                    CHECK (Filter::cutoffCurveHz (m, value, 0.3) == Approx (hz).epsilon (2.0e-4));
                else
                    CHECK (value == Approx (0.0).margin (1.0e-3));
            }
            CHECK (reached > 30);
            // the clamp: beyond either edge of the plot is the edge
            CHECK (sameBits (page.cutoffValueAtPx (plot.getRight() + 300.0f), page.cutoffValueAtPx (plot.getRight())));
            CHECK (sameBits (page.cutoffValueAtPx (plot.getX() - 300.0f), page.cutoffValueAtPx (plot.getX())));
            CHECK (page.cutoffValueAtPx (plot.getX() - 300.0f) == Approx (0.0f).margin (1.0e-6f));

            // backward: the handle is drawn at the parameter's own frequency, clamped to the plot, on the curve's height
            for (float reg : { 0.0f, 100.0f, 479.0f, 480.0f, 700.0f, 1023.0f, 1024.0f, 1500.0f, 2046.0f, 2047.0f })
            {
                rig.set (p + "filter.cutoff", reg);
                rig.tick();
                const double hz = Filter::cutoffCurveHz (m, static_cast<double> (reg), 0.3);
                const float wantX = axis.clampPx (axis.positionOf (std::clamp (hz, axis.lo, axis.hi)));
                auto& h = page.getHandle();
                INFO ("cutoff " << reg << " = " << hz << " Hz");
                CHECK (h.getCentre().x == Approx (wantX).margin (0.01));
                CHECK (h.getCentre().x >= plot.getX() - 0.01f);
                CHECK (h.getCentre().x <= plot.getRight() + 0.01f);
                CHECK (h.getCentre().y >= plot.getY() - 0.01f);
                CHECK (h.getCentre().y <= plot.getBottom() + 0.01f);
                // the handle's place maps back to the same frequency (or to its clamp)
                const double back = static_cast<double> (page.cutoffValueAtPx (h.getCentre().x)) * 2047.0;
                if (hz <= axis.hi && hz >= Filter::cutoffCurveHz (m, 0.0, 0.3))
                    CHECK (Filter::cutoffCurveHz (m, back, 0.3) == Approx (hz).epsilon (2.0e-3));
                if (modelChoice == 0 && reg > 2046.5f)
                {
                    // Model A reaches about 21 kHz at 2047: its handle sits at the plot's right edge
                    CHECK (hz > axis.hi);
                    CHECK (h.getCentre().x == Approx (plot.getRight()).margin (0.01));
                }
            }
        }
}

TEST_CASE ("Filter handle: a drag writes cutoff and resonance in host gestures, the picture follows live, the fine modifier and keys", "[ui][editor][filterchip][handle][gestures][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.set ("lower.chip.model", 1.0f);
    rig.set ("lower.filter.cutoff", 1000.0f);
    rig.set ("lower.filter.resonance", 4.0f);
    rig.tick();
    auto& page = pageOf (rig, 0);
    auto& h = page.getHandle();
    GestureCounter host (rig.proc);
    const auto axis = page.getCurveView().frequencyAxis();
    const auto plain = [&] (const char* id) { return rig.param (id).convertFrom0to1 (rig.param (id).getValue()); };

    // horizontal only: the cutoff, in one gesture; the resonance is not touched
    {
        HandleMouse m { h };
        const auto c = h.getCentre();
        m.down (c);
        m.drag ({ c.x + 40.0f, c.y });
        CHECK (host.openCount() == 1);
        CHECK (rig.param ("lower.filter.cutoff").getValue() == Approx (page.cutoffValueAtPx (c.x + 40.0f)).margin (1.0e-4));
        CHECK (plain ("lower.filter.resonance") == Approx (4.0f));
        // live: before any tick the handle sits where the written cutoff puts it, and the picture was recomputed
        const double hz = Filter::cutoffCurveHz (Model::B, static_cast<double> (plain ("lower.filter.cutoff")), 0.5);
        CHECK (h.getCentre().x == Approx (axis.positionOf (hz)).margin (0.6));
        CHECK (page.getResponse().cutoffUsed() == Approx (static_cast<double> (plain ("lower.filter.cutoff"))).margin (1.0e-3));
        m.up ({ c.x + 40.0f, c.y });
        CHECK (host.openCount() == 0);
        CHECK (host.begins == 1);
        CHECK (host.ends == 1);
        rig.tick();
        juce::String why;
        for (const auto& e : rig.editor->getRegistry().entries())
            if (e.page == "filter" && e.part == 0)
                CHECK (e.view->showsMirroredValue (why));
    }
    // vertical: up = more resonance, 200 px = the full range of 15 steps; the cutoff is not touched
    {
        HandleMouse m { h };
        const auto c = h.getCentre();
        const float cutoffBefore = rig.param ("lower.filter.cutoff").getValue();
        host.begins = host.ends = 0;
        m.down (c);
        m.drag ({ c.x, c.y - 50.0f });
        CHECK (host.openCount() == 1);
        CHECK (plain ("lower.filter.resonance") == Approx (8.0f)); // 4/15 + 50/200 = 0.517 -> step 8
        CHECK (sameBits (rig.param ("lower.filter.cutoff").getValue(), cutoffBefore));
        m.drag ({ c.x, c.y + 400.0f });
        CHECK (plain ("lower.filter.resonance") == Approx (0.0f)); // far down: the bottom
        m.drag ({ c.x, c.y - 400.0f });
        CHECK (plain ("lower.filter.resonance") == Approx (15.0f)); // far up: the top
        m.up ({ c.x, c.y - 400.0f });
        CHECK (host.openCount() == 0);
        CHECK (host.begins == 1);
        CHECK (host.ends == 1);
    }
    // both at once: two gestures, each parameter in its own
    {
        rig.set ("lower.filter.resonance", 4.0f);
        rig.tick();
        HandleMouse m { h };
        const auto c = h.getCentre();
        host.begins = host.ends = 0;
        m.down (c);
        m.drag ({ c.x - 30.0f, c.y - 30.0f });
        CHECK (host.openCount() == 2);
        m.up ({ c.x - 30.0f, c.y - 30.0f });
        CHECK (host.openCount() == 0);
        CHECK (host.begins == 2);
        CHECK (host.ends == 2);
    }
    // the fine modifier moves the handle a tenth as far
    {
        rig.set ("lower.filter.cutoff", 1000.0f);
        rig.tick();
        HandleMouse m { h, juce::ModifierKeys (juce::ModifierKeys::shiftModifier) };
        const auto c = h.getCentre();
        m.down (c);
        m.drag ({ c.x + 100.0f, c.y });
        m.up ({ c.x + 100.0f, c.y });
        CHECK (rig.param ("lower.filter.cutoff").getValue() == Approx (page.cutoffValueAtPx (c.x + 10.0f)).margin (1.0e-4));
    }
    // arrow keys move the cutoff by 1 % of its range (a timed gesture), double-click resets both
    {
        rig.set ("lower.filter.cutoff", 1000.0f);
        rig.tick();
        const float before = rig.param ("lower.filter.cutoff").getValue();
        CHECK (h.keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
        CHECK (rig.param ("lower.filter.cutoff").getValue() == Approx (before + 0.01f).margin (1.0e-5));
        CHECK (host.openCount() == 1);
        h.getModel().cancel();
        CHECK (host.openCount() == 0);
        HandleMouse m { h };
        m.doubleClick (h.getCentre());
        CHECK (plain ("lower.filter.cutoff") == Approx (1024.0f));
        CHECK (plain ("lower.filter.resonance") == Approx (0.0f));
    }
    // the handle's accessible text names its parameters
    CHECK (h.getTitle() == "Lower Filter cutoff");
    CHECK (h.getWantsKeyboardFocus());
}

// =================================================================================================
// The routing picture
// =================================================================================================

TEST_CASE ("Routing view: the switches live inside it, lines follow the routing and the waves, the summary names them", "[ui][editor][filterchip][routing][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        const auto p = bs::ui::prefixOf (part);
        auto& routing = pageOf (rig, part).getRouting();
        // the four primary controls are children of the picture
        for (int n = 0; n < 3; ++n)
        {
            const auto id = p + "osc" + juce::String (n + 1) + ".filter";
            const auto* e = primaryOf (rig.editor->getRegistry(), id);
            REQUIRE (e != nullptr);
            CHECK (dynamic_cast<const juce::Component*> (e->view) == &routing.getOscFilter (n));
            CHECK (routing.isParentOf (&routing.getOscFilter (n)));
        }
        CHECK (routing.isParentOf (&routing.getOsc3Mute()));
        CHECK (dynamic_cast<const juce::Component*> (primaryOf (rig.editor->getRegistry(), p + "osc3.mute")->view) == &routing.getOsc3Mute());

        // defaults: Osc 1 Pulse, the others Off; all three through the filter
        rig.set (p + "osc1.wave", 2.0f);
        rig.set (p + "osc2.wave", 3.0f);
        rig.set (p + "osc3.wave", 0.0f);
        for (int n = 1; n <= 3; ++n)
            rig.set (p + "osc" + juce::String (n) + ".filter", 1.0f);
        rig.tick();
        for (int n = 0; n < 3; ++n)
            CHECK (routing.throughFilter (n));
        CHECK (! routing.lineIsGrey (0));
        CHECK (! routing.lineIsGrey (1));
        CHECK (routing.lineIsGrey (2)); // wave Off, no lane
        CHECK (routing.summary().contains ("Osc 1 Saw, filtered"));
        CHECK (routing.summary().contains ("Osc 3 Off, filtered"));

        hostWrite (rig.param (p + "osc2.filter"), 0.0f);
        rig.tick();
        CHECK (routing.throughFilter (0));
        CHECK (! routing.throughFilter (1));
        CHECK (routing.summary().contains ("Osc 2 Pulse, direct"));
        CHECK (routing.getOscFilter (1).litSegment() == 0);

        hostWrite (rig.param (p + "osc3.wave"), rig.param (p + "osc3.wave").convertTo0to1 (4.0f));
        rig.tick();
        CHECK (! routing.lineIsGrey (2));
        hostWrite (rig.param (p + "osc3.wave"), 0.0f);
        rig.tick();
        CHECK (routing.lineIsGrey (2));
        routing.setLaneHasRows (2, true); // E8: a table lane drives the oscillator
        CHECK (! routing.lineIsGrey (2));
        routing.setLaneHasRows (2, false);
        CHECK (routing.lineIsGrey (2));

        // the picture is a group; it takes no mouse of its own and no keys
        CHECK (! routing.getWantsKeyboardFocus());
        bool onThis = true, onChildren = false;
        routing.getInterceptsMouseClicks (onThis, onChildren);
        CHECK (! onThis);
        CHECK (onChildren);
        auto handler = routing.createAccessibilityHandler();
        REQUIRE (handler != nullptr);
        CHECK (handler->getRole() == juce::AccessibilityRole::group);
        CHECK (handler->getTitle().isNotEmpty());
        rig.set (p + "osc2.filter", 1.0f); // back for the next part
    }
}

// =================================================================================================
// The cutoff control's layout, the page's inactive rules
// =================================================================================================

TEST_CASE ("Filter page: the cutoff's value slot holds the text of 9.9.5 ('14.6 kHz (2047)') in its own font, apart from the label, at every size",
           "[ui][editor][filterchip][layout][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    for (int part = 0; part < 2; ++part)
    {
        const auto* e = primaryOf (rig.editor->getRegistry(), bs::ui::prefixOf (part) + "filter.cutoff");
        REQUIRE (e != nullptr);
        const auto* slider = dynamic_cast<const ui::Slider*> (e->view);
        REQUIRE (slider != nullptr);
        // the longest texts the cutoff shows, in the slider's value font
        const auto& font = rig.editor->getTheme().fonts().textBold;
        float widest = 0.0f;
        for (const char* text : { "14.6 kHz (2047)", "21.0 kHz (2047)", "10.0 kHz (1805)", "2.41 kHz (1100)", "999 Hz (480)", "260 Hz (0)" })
            widest = std::max (widest, ui::PreparedText::widthOf (text, font));
        // the slot is in design pixels and the whole editor scales uniformly, so one check covers 75 % to 200 %; the sizes are
        // still run to see the slot does not collapse when the page is laid out again
        for (int percent : { 75, 100, 200 })
        {
            rig.editor->setSizePercent (percent);
            showPage (rig, 1, part);
            INFO ("part " << part << " at " << percent << " %: widest text " << widest << " px, value slot " << slider->valueBounds().getWidth() << " px");
            CHECK (slider->valueBounds().getWidth() >= widest + 4.0f);
            CHECK (slider->labelBounds().getRight() <= slider->valueBounds().getX());
            CHECK (slider->labelBounds().getWidth() >= ui::PreparedText::widthOf ("Cutoff", font)); // the label keeps its room
        }
    }
}

TEST_CASE ("Filter page: Chip variation is inactive on Model B, Osc 3 when direct while Osc 3 is filtered; the table's rules are not here",
           "[ui][editor][filterchip][inactive][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        const auto p = bs::ui::prefixOf (part);
        auto& page = pageOf (rig, part);
        for (int modelChoice = 0; modelChoice < 2; ++modelChoice)
        {
            rig.set (p + "chip.model", static_cast<float> (modelChoice));
            rig.tick();
            CHECK (static_cast<const ui::BoundComponent*> (primaryOf (rig.editor->getRegistry(), p + "chip.variation")->view)->isInactive() == (modelChoice == 1));
        }
        for (int on = 0; on < 2; ++on)
        {
            rig.set (p + "osc3.filter", static_cast<float> (on));
            rig.tick();
            CHECK (page.getRouting().getOsc3Mute().isInactive() == (on == 1));
        }
    }
}

// =================================================================================================
// Hidden: screenshots at 75, 100 and 200 %
// =================================================================================================

TEST_CASE ("Filter page shots: Model A and Model B, modes combined, 75 / 100 / 200 %", "[.filtershots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    EditorRig rig;
    // Lower: Model B, Low, resonance 8, Osc 2 direct. Upper: Model A at variation 30 %, Low+Band, resonance 11, a cutoff offset, the
    // cutoff near the top of the plot.
    rig.set ("lower.filter.resonance", 8.0f);
    rig.set ("lower.filter.cutoff", 1100.0f);
    rig.set ("lower.osc1.wave", 2.0f);
    rig.set ("lower.osc2.wave", 6.0f);
    rig.set ("lower.osc2.filter", 0.0f);
    rig.set ("upper.chip.model", 0.0f);
    rig.set ("upper.chip.variation", 30.0f);
    rig.set ("upper.filter.mode", 4.0f);
    rig.set ("upper.filter.resonance", 11.0f);
    rig.set ("upper.filter.cutoff", 1500.0f);
    rig.set ("upper.macro.cutoff_offset", 10.0f);
    rig.set ("upper.osc1.wave", 2.0f);
    rig.tick();
    for (int scale : { 75, 100, 200 })
    {
        rig.editor->setSizePercent (scale);
        for (int part = 0; part < 2; ++part)
        {
            rig.editor->selectPage (1, part);
            rig.tick();
            const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
            const auto file = out.getChildFile ("filter_" + juce::String (part == 0 ? "lower" : "upper") + "_" + juce::String (scale) + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            REQUIRE (stream.openedOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
        }
    }
}
