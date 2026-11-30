// The Filter + Chip page (docs/architecture.md 9.9.3.2, 9.9.4.3, 9.9.4.5, 9.9.4.6, 9.9.10): the filter picture against the chip
// filter's own response by a path the picture does not use, the cutoff the picture takes against the one the processor's voice
// filter gets, the three mode toggles over all 8 x 3 flips, the cutoff handle's mapping in both directions and its gestures,
// the routing picture, the layout of the cutoff control, and the picture's follow rules. Goldens: golden/filter_*.
// Hidden: "[.filtershots]" writes the page at 75, 100 and 200 % for human review ($VS_UISHOT_DIR).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "../../support/ui/NullGraphicsContext.h"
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
#include <complex>
#include <numbers>
#include <string>
#include <vector>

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

// The sound itself (processor path), helpers: two processors, one note, harmonics of a saw with the filter and without.
namespace
{
struct SoundSetting
{
    int model = 1;
    float variation = 50.0f;
    float cutoff = 1024.0f;
    int resonance = 0;
    int mode = 1;
    float offset = 0.0f;
    int resolution = 0;
    float keyFollow = 0.0f;
    float velCutoff = 0.0f;
    int clock = 0;
};

void applySetting (bs::BSideProcessor& proc, const SoundSetting& s, bool filtered)
{
    const auto set = [&] (const juce::String& id, float plain) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getState().getParameter (id));
        REQUIRE (p != nullptr);
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
    };
    set ("lower.osc1.wave", 2.0f);
    set ("lower.osc2.wave", 0.0f);
    set ("lower.osc3.wave", 0.0f);
    set ("lower.osc1.sustain", 5.0f);
    set ("lower.osc1.filter", filtered ? 1.0f : 0.0f);
    set ("lower.chip.model", static_cast<float> (s.model));
    set ("lower.chip.variation", s.variation);
    set ("lower.filter.cutoff", s.cutoff);
    set ("lower.filter.resonance", static_cast<float> (s.resonance));
    set ("lower.filter.mode", static_cast<float> (s.mode));
    set ("lower.macro.cutoff_offset", s.offset);
    set ("lower.chip.resolution", static_cast<float> (s.resolution));
    set ("lower.filter.key_follow", s.keyFollow);
    set ("lower.vel.cutoff", s.velCutoff);
    set ("chip.clock", static_cast<float> (s.clock));
}

std::vector<float> renderNoteOf (bs::BSideProcessor& proc, double rate, int samples)
{
    std::vector<float> out;
    out.reserve (static_cast<std::size_t> (samples));
    const int block = 512;
    // settle the parameters
    for (int i = 0; i < static_cast<int> (0.1 * rate) / block; ++i)
    {
        juce::AudioBuffer<float> b (2, block);
        b.clear();
        juce::MidiBuffer m;
        proc.processBlock (b, m);
    }
    bool first = true;
    while (static_cast<int> (out.size()) < samples)
    {
        juce::AudioBuffer<float> b (2, block);
        b.clear();
        juce::MidiBuffer m;
        if (first)
            m.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (127)), 0);
        first = false;
        proc.processBlock (b, m);
        for (int i = 0; i < block && static_cast<int> (out.size()) < samples; ++i)
            out.push_back (b.getSample (0, i));
    }
    return out;
}

std::complex<double> fitSine (const std::vector<float>& y, int start, int end, double hz, double rate)
{
    const double w = 2.0 * std::numbers::pi * hz / rate;
    double ss = 0, sc = 0, cc = 0, ys = 0, yc = 0;
    for (int n = start; n < end; ++n)
    {
        const double s = std::sin (w * n), c = std::cos (w * n);
        ss += s * s;
        sc += s * c;
        cc += c * c;
        ys += y[static_cast<std::size_t> (n)] * s;
        yc += y[static_cast<std::size_t> (n)] * c;
    }
    const double det = ss * cc - sc * sc;
    return { (ys * cc - yc * sc) / det, (yc * ss - ys * sc) / det };
}

double findNoteHz (const std::vector<float>& y, int start, int end, double rate)
{
    double lo = 261.6256 * 0.99, hi = 261.6256 * 1.01;
    // coarse scan then golden refine
    double best = lo, bestP = -1;
    for (int i = 0; i <= 400; ++i)
    {
        const double f = lo + (hi - lo) * i / 400.0;
        const double p = std::abs (fitSine (y, start, end, f, rate));
        if (p > bestP)
        {
            bestP = p;
            best = f;
        }
    }
    double a = best - (hi - lo) / 400.0, b = best + (hi - lo) / 400.0;
    for (int it = 0; it < 60; ++it)
    {
        const double m1 = a + (b - a) * 0.382, m2 = a + (b - a) * 0.618;
        if (std::abs (fitSine (y, start, end, m1, rate)) > std::abs (fitSine (y, start, end, m2, rate)))
            b = m2;
        else
            a = m1;
    }
    return 0.5 * (a + b);
}

struct SoundResult
{
    double worst = 0.0, worstHz = 0.0;
    int points = 0;
    double offset = 0.0, resid = 0.0, residHz = 0.0;
    int residPoints = 0;
};

/** The sound: two processors (osc 1 direct and filtered), harmonics of a saw at note 60, ratio in dB, against the page's picture
    (an editor opened on the filtered processor). */
SoundResult compareProcessor (const SoundSetting& s, double hostRate, bool offline = false, double minDb = -40.0)
{
    juce::ScopedJuceInitialiser_GUI init;
    SoundResult r;
    bs::BSideProcessor direct, filtered;
    for (auto* p : { &direct, &filtered })
    {
        p->setNonRealtime (offline);
        p->setPlayConfigDetails (0, 2, hostRate, 512);
        p->prepareToPlay (hostRate, 512);
    }
    applySetting (direct, s, false);
    applySetting (filtered, s, true);
    std::unique_ptr<bs::ui::BSideEditor> editor (dynamic_cast<bs::ui::BSideEditor*> (filtered.createEditor()));
    double ms = 1000.0;
    for (int i = 0; i < 4; ++i)
        editor->tick (ms += 20.0);
    const int n = static_cast<int> (0.9 * hostRate);
    const auto yd = renderNoteOf (direct, hostRate, n);
    const auto yf = renderNoteOf (filtered, hostRate, n);
    const int start = static_cast<int> (0.3 * hostRate), end = n;
    const double f0 = findNoteHz (yd, start, end, hostRate);
    const auto& resp = editor->getFilterChipPage (0).getResponse();
    const double top = std::min (18000.0, 0.45 * hostRate);
    const double fund = std::abs (fitSine (yd, start, end, f0, hostRate));
    std::vector<std::pair<double, double>> dp; // (picture, diff) at hz
    std::vector<double> hzs;
    for (int k = 1; k * f0 < top; ++k)
    {
        const double hz = k * f0;
        const double d = std::abs (fitSine (yd, start, end, hz, hostRate));
        const double f = std::abs (fitSine (yf, start, end, hz, hostRate));
        if (d < fund * 0.003) // harmonic too weak to measure
            continue;
        const double measured = 20.0 * std::log10 (f / d);
        if (measured < minDb)
            continue;
        const double picture = resp.mainDb (hz);
        const double err = std::abs (measured - picture);
        dp.emplace_back (picture, measured - picture);
        hzs.push_back (hz);
        ++r.points;
        if (err > r.worst)
        {
            r.worst = err;
            r.worstHz = hz;
        }
    }
    std::vector<double> flat;
    for (const auto& [pic, d] : dp)
        if (pic > -12.0)
            flat.push_back (d);
    if (! flat.empty())
    {
        std::sort (flat.begin(), flat.end());
        r.offset = flat[flat.size() / 2];
        for (std::size_t i = 0; i < dp.size(); ++i)
            if (dp[i].first > -30.0)
            {
                ++r.residPoints;
                const double e = std::abs (dp[i].second - r.offset);
                if (e > r.resid)
                {
                    r.resid = e;
                    r.residHz = hzs[i];
                }
            }
    }
    return r;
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
// The picture against the sound (Model B), the cutoff handle's vertical drag, host values between choices, a drag with host
// automation, the editor closed mid-drag, the paint allocations (cases taken over from the review, E4 step)
// =================================================================================================

TEST_CASE ("Filter curve, Model B: the picture equals the processor's own sound (harmonics of a saw, filtered against direct)", "[ui][editor][filterchip][sound][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    // Tolerance 0.6 dB on every harmonic where the filter's gain is above -30 dB (and the harmonic above 0.3 % of the
    // fundamental), against the picture's `mainDb` at that harmonic. Measured over the 17 settings below (1067 points): worst
    // 0.49 dB; the spread is the measurement's (a weak harmonic's amplitude from a 0.6 s render), not the picture's.
    // Below -30 dB the harmonics are too weak and too close to the note's own aliasing floor to measure to this accuracy. Model B only: it is linear, so what the sound does to a
    // saw is the filter's response; Model A's picture against the sound is a separate matter (its linearisation point).
    constexpr double kToleranceDb = 0.6;
    constexpr double kMinGainDb = -30.0;
    struct Case { SoundSetting s; double rate; };
    std::vector<Case> cases;
    for (int mode = 1; mode < 8; ++mode)
        cases.push_back ({ SoundSetting { 1, 50.0f, 900.0f, 6, mode }, 48000.0 });
    for (float c : { 200.0f, 1024.0f, 1600.0f })
        for (int res : { 0, 15 })
            cases.push_back ({ SoundSetting { 1, 50.0f, c, res, 1 }, 48000.0 });
    cases.push_back ({ SoundSetting { 1, 30.0f, 700.0f, 10, 4, 12.5f, 0, 80.0f, 0.7f }, 48000.0 });  // offset, key follow, velocity
    cases.push_back ({ SoundSetting { 1, 70.0f, 1300.4f, 4, 6, -17.3f, 1, 50.0f, 0.5f }, 48000.0 }); // negative offset, Authentic
    cases.push_back ({ SoundSetting { 1, 50.0f, 1000.0f, 12, 3 }, 96000.0 });
    cases.push_back ({ SoundSetting { 1, 50.0f, 1000.0f, 12, 3 }, 44100.0 });
    double worst = 0.0;
    int points = 0;
    for (const auto& c : cases)
    {
        const auto r = compareProcessor (c.s, c.rate, false, kMinGainDb);
        INFO ("cutoff " << c.s.cutoff << " resonance " << c.s.resonance << " mode " << c.s.mode << " rate " << c.rate << ": worst " << r.worst << " dB at " << r.worstHz << " Hz");
        CHECK (r.points >= 5);
        CHECK (r.worst <= kToleranceDb);
        worst = std::max (worst, r.worst);
        points += r.points;
    }
    std::printf ("Model B picture vs sound: %d points, worst %.4f dB\n", points, worst);
    CHECK (points > 100);
}

TEST_CASE ("Filter handle: a vertical-only drag leaves the cutoff bit for bit as it was and opens one gesture (the resonance), on both models", "[ui][editor][filterchip][handle][gestures][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& page = pageOf (rig, 0);
    auto& h = page.getHandle();
    struct C { int model; float cutoff; float variation; };
    int drags = 0;
    for (const C c : { C { 1, 10.0f, 50.0f }, C { 1, 1000.0f, 50.0f }, C { 0, 384.0f, 50.0f }, C { 0, 512.0f, 50.0f }, C { 0, 1024.0f, 50.0f }, C { 0, 1536.0f, 0.0f },
                       C { 0, 2047.0f, 50.0f } })
        for (bool fine : { false, true })
        {
            rig.set ("lower.chip.model", static_cast<float> (c.model));
            rig.set ("lower.chip.variation", c.variation);
            rig.set ("lower.filter.cutoff", c.cutoff);
            rig.set ("lower.filter.resonance", 4.0f);
            rig.tick();
            rig.tick();
            INFO ("model " << c.model << " cutoff " << c.cutoff << (fine ? " fine" : ""));
            const float before = rig.param ("lower.filter.cutoff").getValue();
            const float resBefore = rig.param ("lower.filter.resonance").getValue();
            GestureCounter host (rig.proc);
            HandleMouse m { h, fine ? juce::ModifierKeys (juce::ModifierKeys::shiftModifier) : juce::ModifierKeys() };
            const auto centre = h.getCentre();
            m.down (centre);
            m.drag ({ centre.x, centre.y - (fine ? 150.0f : 30.0f) });
            m.drag ({ centre.x, centre.y - (fine ? 300.0f : 60.0f) });
            CHECK (host.openCount() == 1); // the resonance only
            CHECK (sameBits (rig.param ("lower.filter.cutoff").getValue(), before));
            m.up ({ centre.x, centre.y - 60.0f });
            CHECK (host.begins == 1);
            CHECK (host.ends == 1);
            CHECK (sameBits (rig.param ("lower.filter.cutoff").getValue(), before));
            CHECK (rig.param ("lower.filter.resonance").getValue() > resBefore); // up = more
            ++drags;
        }
    CHECK (drags == 14);

    // a click without moving writes nothing; a double-click is the reset: both parameters to their defaults (and nothing when
    // they already are)
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("lower.filter.cutoff", 1024.0f);
    rig.set ("lower.filter.resonance", 0.0f);
    rig.tick();
    {
        GestureCounter host (rig.proc);
        HandleMouse m { h };
        const float before = rig.param ("lower.filter.cutoff").getValue();
        m.down (h.getCentre());
        m.up (h.getCentre());
        CHECK (host.begins == 0);
        CHECK (sameBits (rig.param ("lower.filter.cutoff").getValue(), before));
        m.doubleClick (h.getCentre());
        CHECK (sameBits (rig.param ("lower.filter.cutoff").getValue(), before)); // already the default
    }
    rig.set ("lower.filter.cutoff", 1500.0f);
    rig.set ("lower.filter.resonance", 6.0f);
    rig.tick();
    {
        HandleMouse m { h };
        m.doubleClick (h.getCentre());
        CHECK (rig.param ("lower.filter.cutoff").convertFrom0to1 (rig.param ("lower.filter.cutoff").getValue()) == Approx (1024.0f));
        CHECK (rig.param ("lower.filter.resonance").convertFrom0to1 (rig.param ("lower.filter.resonance").getValue()) == Approx (0.0f));
    }
}

TEST_CASE ("Filter mode toggles: a host value between two choices shows the choice the engine reads (701 values)", "[ui][editor][filterchip][toggles][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& page = pageOf (rig, 0);
    auto& toggles = page.getModeToggles();
    auto& param = rig.param ("lower.filter.mode");
    int bad = 0;
    for (int i = 0; i <= 700; ++i)
    {
        hostWrite (param, static_cast<float> (i) / 700.0f);
        rig.tick();
        rig.tick();
        // the engine's choice: what the processor's part reads (convertFrom0to1, sanitised like PartParamReader)
        const int engineChoice = vs::map::sanitiseIndex (param.convertFrom0to1 (param.getValue()), 0, 7, 1);
        bool ok = page.getPassesCaption() == juce::String ("Passes: ") + bs::kFilterModeLabels[static_cast<std::size_t> (engineChoice)];
        for (int k = 0; k < 3; ++k)
            ok = ok && toggles.isOn (k) == model::filterModeHasBit (engineChoice, k);
        bad += ok ? 0 : 1;
    }
    CHECK (bad == 0);
}

TEST_CASE ("Filter handle: host automation during a drag, the rate changing, and the editor closed mid-drag leave no gesture open", "[ui][editor][filterchip][handle][gestures][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& page = pageOf (rig, 0);
    auto& h = page.getHandle();
    GestureCounter host (rig.proc);
    const auto c = h.getCentre();
    HandleMouse m { h };
    m.down (c);
    m.drag ({ c.x + 30.0f, c.y - 30.0f });
    CHECK (host.openCount() == 2);
    // host automation arrives during the drag: it is shown within a tick, the drag's gestures stay open
    hostWrite (rig.param ("lower.filter.cutoff"), 0.1f);
    rig.tick();
    CHECK (rig.param ("lower.filter.cutoff").getValue() == Approx (0.1f).margin (1.0e-6f));
    CHECK (host.openCount() == 2);
    // the rate changes during the drag
    rig.proc.getUiFeed().internalRate.store (44100.0f * 2.0f);
    rig.set ("lower.filter.cutoff", 0.3f);
    rig.tick();
    CHECK (page.getResponse().rate() == Approx (88200.0));
    m.up ({ c.x + 30.0f, c.y - 30.0f });
    CHECK (host.openCount() == 0);
    // and an editor closed in the middle of a drag ends its gestures
    {
        auto& page2 = pageOf (rig, 0);
        HandleMouse m2 { page2.getHandle() };
        const auto c2 = page2.getHandle().getCentre();
        m2.down (c2);
        m2.drag ({ c2.x - 20.0f, c2.y - 20.0f });
        CHECK (host.openCount() == 2);
        rig.editor.reset();
        CHECK (host.openCount() == 0);
        CHECK (host.begins == host.ends);
    }
    rig.open();
    rig.tick();
    rig.tick();
    CHECK (pageOf (rig, 0).getResponse().rate() == Approx (88200.0));
}

TEST_CASE ("Filter page: nothing the page draws allocates while painting, in the states of the pictures", "[ui][editor][filterchip][paint][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
#if VS_SEQ_COUNT_ALLOCATIONS
    EditorRig rig;
    rig.editor->setVisible (true);
    auto& page = pageOf (rig, 0);
    showPage (rig, 1, 0);
    struct St { const char* id; float v; };
    const std::vector<std::vector<St>> states {
        {},
        { { "lower.filter.mode", 0.0f } },
        { { "lower.filter.mode", 7.0f }, { "lower.chip.model", 0.0f }, { "lower.chip.variation", 0.0f }, { "lower.filter.cutoff", 2047.0f }, { "lower.filter.resonance", 15.0f } },
        { { "lower.osc1.filter", 0.0f }, { "lower.osc2.filter", 0.0f }, { "lower.osc3.filter", 0.0f }, { "lower.osc1.wave", 0.0f }, { "lower.osc3.mute", 1.0f } },
        { { "lower.filter.cutoff", 0.0f }, { "lower.macro.cutoff_offset", -100.0f }, { "lower.filter.mode", 3.0f } },
    };
    vs::itest::NullGraphicsContext context;
    juce::Graphics g (context);
    int si = 0, painted = 0;
    for (const auto& st : states)
    {
        for (const auto& w : st)
            rig.set (w.id, w.v);
        for (int t = 0; t < 4; ++t)
            rig.tick (t < 2 ? 2200.0 : 100.0); // past the markers of the writes
        vs::itest::forEachVisible (page, [&] (juce::Component& comp) {
            if (vs::itest::typeNameOf (comp).contains ("juce"))
                return;
            comp.paint (g);
            comp.paintOverChildren (g); // warm-up
            for (int pass = 0; pass < 2; ++pass)
            {
                int n = 0;
                {
                    vs::seq::test::AllocationCounter counter;
                    comp.paint (g);
                    comp.paintOverChildren (g);
                    n = counter.count();
                }
                INFO ("state " << si << " " << vs::itest::typeNameOf (comp) << " " << comp.getComponentID());
                CHECK (n == 0);
            }
            ++painted;
        });
        ++si;
    }
    CHECK (painted > 5 * 20);
#endif
}

TEST_CASE ("Filter page: with every oscillator direct the filter's controls (not 'Filter for') are inactive; one filtered, they are active", "[ui][editor][filterchip][inactive][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        const auto p = bs::ui::prefixOf (part);
        const auto inactive = [&] (const char* suffix) { return static_cast<const ui::BoundComponent*> (primaryOf (rig.editor->getRegistry(), p + suffix)->view)->isInactive(); };
        for (int mask = 0; mask < 8; ++mask) // bit n: oscillator n+1 goes through the filter
        {
            for (int n = 0; n < 3; ++n)
                rig.set (p + "osc" + juce::String (n + 1) + ".filter", ((mask >> n) & 1) != 0 ? 1.0f : 0.0f);
            rig.tick();
            INFO ("part " << part << " mask " << mask);
            const bool none = mask == 0;
            for (const char* suffix : { "filter.mode", "filter.cutoff", "filter.resonance", "filter.key_follow", "vel.cutoff" })
                CHECK (inactive (suffix) == none);
            CHECK (! inactive ("filter.topology"));
            CHECK (! inactive ("chip.model"));
            CHECK (! inactive ("chip.volume"));
        }
        rig.set (p + "osc1.filter", 1.0f);
        rig.set (p + "osc2.filter", 1.0f);
        rig.set (p + "osc3.filter", 1.0f);
        rig.tick();
    }
}

TEST_CASE ("Filter mode toggles: a held Space or Return flips once, again only after the key went up", "[ui][editor][filterchip][toggles][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& toggles = pageOf (rig, 0).getModeToggles();
    auto& param = rig.param ("lower.filter.mode");
    rig.set ("lower.filter.mode", 1.0f);
    rig.tick();
    auto& low = toggles.button (0);
    for (int key : { static_cast<int> (juce::KeyPress::spaceKey), static_cast<int> (juce::KeyPress::returnKey) })
    {
        rig.set ("lower.filter.mode", 1.0f);
        rig.tick();
        for (int repeat = 0; repeat < 4; ++repeat)
            CHECK (low.keyPressed (juce::KeyPress (key))); // the auto-repeat of a held key
        CHECK (param.getText (param.getValue(), 0) == "Off"); // one flip
        low.keyStateChanged (false);                         // released
        CHECK (low.keyPressed (juce::KeyPress (key)));
        CHECK (param.getText (param.getValue(), 0) == "Low");
        low.keyStateChanged (false);
    }
}

TEST_CASE ("Routing view: a bridge where a direct line drops across a filtered one, a silent direct Osc 3 draws no live line", "[ui][editor][filterchip][routing][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& routing = pageOf (rig, 0).getRouting();
    rig.set ("lower.osc3.wave", 2.0f);
    rig.set ("lower.osc1.filter", 0.0f); // Osc 1 direct: its line drops across the lines of Osc 2 and Osc 3
    rig.set ("lower.osc2.filter", 1.0f);
    rig.set ("lower.osc3.filter", 1.0f);
    rig.tick();
    CHECK (routing.throughFilter (1));
    CHECK (routing.throughFilter (2));
    CHECK (! routing.throughFilter (0));
    CHECK (routing.crossingsDrawn() == 2); // two hops: over Osc 2's and over Osc 3's line
    rig.set ("lower.osc1.filter", 1.0f);
    rig.tick();
    CHECK (routing.crossingsDrawn() == 0);
    // Osc 3 direct and heard: live line; direct and Silent: grey; through the filter: Silent does not matter
    rig.set ("lower.osc3.filter", 0.0f);
    rig.set ("lower.osc3.mute", 0.0f);
    rig.tick();
    CHECK (! routing.lineIsGrey (2));
    rig.set ("lower.osc3.mute", 1.0f);
    rig.tick();
    CHECK (routing.lineIsGrey (2));
    CHECK (routing.summary().contains ("Osc 3 Saw, direct, silent"));
    rig.set ("lower.osc3.filter", 1.0f);
    rig.tick();
    CHECK (! routing.lineIsGrey (2));
}


TEST_CASE ("Filter handle: leaving the page in the middle of a drag ends the drag's gestures", "[ui][editor][filterchip][handle][gestures][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        showPage (rig, 1, part);
        auto& page = pageOf (rig, part);
        GestureCounter host (rig.proc);
        HandleMouse m { page.getHandle() };
        const auto c = page.getHandle().getCentre();
        m.down (c);
        m.drag ({ c.x + 25.0f, c.y - 25.0f });
        CHECK (host.openCount() == 2);
        showPage (rig, 0, part); // another page, through the editor as the rail does
        rig.tick();
        INFO ("part " << part);
        CHECK (host.openCount() == 0);
        CHECK (host.begins == host.ends);
        CHECK (! page.getHandle().getModel().isInGesture());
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
