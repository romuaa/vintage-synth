#include "bside/PluginProcessor.h"

#include "bside/params/CutoffText.h"
#include "bside/presets/BSidePresets.h"
#include "bside/presets/BSideTables.h"
#include "bside/chip/ChipTypes.h"
#include "bside/program/TableTail.h"
#include "bside/ui/PageList.h"

#include <algorithm>

namespace bs
{
BSideProcessor::BSideProcessor() : Base (createParameterLayout())
{
    lowerBinding.bind (apvts, kLowerPrefix);
    upperBinding.bind (apvts, kUpperPrefix);
    clockBinding.bind (apvts);

    // The cutoff text depends on the part's chip model and variation (9.9.5): each CutoffParameter reads its own part's
    // raw values (per instance, never static).
    for (const auto* prefix : { kLowerPrefix, kUpperPrefix })
    {
        auto* cutoff = dynamic_cast<CutoffParameter*> (apvts.getParameter (juce::String (prefix) + "filter.cutoff"));
        auto* model = apvts.getRawParameterValue (juce::String (prefix) + "chip.model");
        auto* variation = apvts.getRawParameterValue (juce::String (prefix) + "chip.variation");
        jassert (cutoff != nullptr && model != nullptr && variation != nullptr);
        if (cutoff != nullptr && model != nullptr && variation != nullptr)
            cutoff->bind (model, variation);
    }
    setUiPageNames (ui::kBSidePageNames); // the session saves the editor's UI state by page name (9.1.3)

    // Presets (after the parameters exist: the schema's defaults are their values right now).
    auto schema = makeBSideSchema (*this);
    auto factory = makeBSideFactoryBank (schema);
    auto sink = std::make_unique<BSideTables>();
    tables = sink.get(); // the preset manager owns it, and outlives every use
    initPresets (std::move (schema), std::move (factory), kPresetProductFolder, std::move (sink));
}

vs::bside::program::ProgramHandover& BSideProcessor::tableHandover (int part) noexcept
{
    return tables->handover (part);
}

void BSideProcessor::abortStaleClaims() const noexcept
{
    for (int p = 0; p < 2; ++p)
        if (claimOpen[static_cast<size_t> (p)])
        {
            tables->handover (p).abort();
            claimOpen[static_cast<size_t> (p)] = false;
        }
}

void BSideProcessor::readInstrumentParams (BSideParams& out) const noexcept
{
    // Inside the block's seqlock window (8.6.7, 8.14): the parameters and both parts' tables as one set. A claim the
    // last block could not commit (its read failed) ends first.
    lowerBinding.read (out.lowerParams);
    upperBinding.read (out.upperParams);
    out.chipClockIndex = clockBinding.read();
    out.claimedTables[0] = out.claimedTables[1] = nullptr;
    if (tables == nullptr)
        return;
    abortStaleClaims();
    for (int p = 0; p < 2; ++p)
    {
        out.claimedTables[p] = tables->handover (p).beginAcquire();
        claimOpen[static_cast<size_t> (p)] = out.claimedTables[p] != nullptr;
    }
}

double BSideProcessor::hostOrArpTempo() const noexcept
{
    // tick.rate = Tempo (8.21.1): the host's tempo while the host gives one (the shell's rule: playing, with a tempo and
    // a position), else arp.tempo
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
            if (pos->getIsPlaying())
                if (const auto bpm = pos->getBpm(); bpm.hasValue() && pos->getPpqPosition().hasValue())
                    return *bpm;
    return getBlockParams().arp.settings.internalBpm;
}

void BSideProcessor::applyInstrumentParams (const BSideParams& p) noexcept
{
    // The read succeeded (the shell calls this only then). Both tables or neither (ProgramHandover.h): a claim that
    // failed (a publish raced with it, which a correct hold makes the read fail as well) keeps both previous tables.
    if (tables != nullptr)
    {
        const bool both = p.claimedTables[0] != nullptr && p.claimedTables[1] != nullptr;
        for (int i = 0; i < 2; ++i)
        {
            if (claimOpen[static_cast<size_t> (i)])
            {
                if (both)
                    tables->handover (i).commit();
                else
                    tables->handover (i).abort();
                claimOpen[static_cast<size_t> (i)] = false;
            }
        }
    }
    tickTempo = hostOrArpTempo();
    for (int i = 0; i < 2; ++i)
    {
        auto& pt = parts[static_cast<size_t> (i)];
        pt.setParams (i == 0 ? p.lowerParams : p.upperParams);
        pt.setChipClock (p.chipClockIndex);
        pt.setTempo (tickTempo);
        // with the committed table's generation: a new one with changed parameters is a program applied (Part.h "PROGRAM
        // APPLY"); every apply publishes the part's table inside the hold that writes its parameters
        if (tables != nullptr)
            pt.setProgram (&tables->handover (i).inUse(), tables->handover (i).inUseGeneration());
        else
            pt.setProgram (nullptr);
    }
}

void BSideProcessor::prepareParts (double hostRate, int maxBlock, int osFactor, int /*realtimeOsFactor*/)
{
    // prepareToPlay read the parameters just now (outside a seqlock window: not concurrent with an apply in a correct
    // host), its table claims included: they are committed here.
    const auto& bp = getBlockParams();
    if (tables != nullptr)
        for (int i = 0; i < 2; ++i)
            if (claimOpen[static_cast<size_t> (i)])
            {
                tables->handover (i).commit();
                claimOpen[static_cast<size_t> (i)] = false;
            }
    tickTempo = bp.arp.settings.internalBpm;
    for (int i = 0; i < 2; ++i)
    {
        auto& pt = parts[static_cast<size_t> (i)];
        const PartParams& pp = i == 0 ? bp.lowerParams : bp.upperParams;
        pt.setParams (pp);
        pt.setChipClock (bp.chipClockIndex);
        pt.setTempo (tickTempo);
        if (tables != nullptr)
            pt.setProgram (&tables->handover (i).inUse(), tables->handover (i).inUseGeneration());
        else
            pt.setProgram (nullptr);
        pt.prepare (hostRate, maxBlock, osFactor, pp, bp.chipClockIndex);
    }
}

double BSideProcessor::synthTailSeconds() const noexcept
{
    // docs/architecture.md 8.23 (after the independent review): tail = max (max (E), 0.3 s) + kLeaveTailSeconds over the
    // parts that can sound and their oscillators that can sound (the parameter's waveform is not Off, or the oscillator's
    // wave lane has rows: ProgramEngine's own "active" rule), with
    //   E = (756 x (P[R] + 1) + 32 768 x (1 + A)) / clock
    // R the largest of the release parameter and the lane's adsr releases, P the chip's rate periods, A the changes of rate
    // the lane's adsr writes can make after the note-off, clock the chip clock. 756 rate periods take the envelope from full
    // level to 0 (the piecewise-exponential counter); 32 768 cycles are one turn of the rate counter (the delay quirk) at each
    // change of rate. A lane whose rates recur after the note-off can keep the rate counter from ever matching, so its
    // envelope can stall until the 30 s rule: its E is the 30 s rule plus E as above (the shell caps the total). The table's
    // part comes from the word published with it (BSideTables::tailWord); the shell adds the effects' tails and caps the
    // total. Parameter atomics and two atomic words only: any thread, no table walked.
    PartParams p[2];
    lowerBinding.read (p[0]);
    upperBinding.read (p[1]);
    const int clockIndex = clockBinding.read();
    const double clock = static_cast<double> (Part::kClockHz[clockIndex == 1 ? 1 : 0]);
    const int soundingParts = currentKeyMode() == vs::KeyMode::Whole ? 1 : 2;
    double longest = 0.0;
    for (int i = 0; i < soundingParts; ++i)
    {
        const PartParams& q = p[i];
        const auto table = vs::bside::program::unpackTableTail (tables != nullptr ? tables->tailWord (i) : BSideTables::kEmptyTail);
        const std::array<int, 3> wave { q.osc1Wave, q.osc2Wave, q.osc3Wave };
        const std::array<int, 3> release { q.osc1Release, q.osc2Release, q.osc3Release };
        for (std::size_t n = 0; n < 3; ++n)
        {
            const auto& lane = table.wave[n];
            if (wave[n] == kOscWaveOff && ! lane.hasRows)
                continue;
            const int r = std::clamp (std::max (release[n], static_cast<int> (lane.maxRelease)), 0, 15);
            const double period = static_cast<double> (vs::bside::chip::kRatePeriods[static_cast<std::size_t> (r)]) + 1.0;
            const double cycles = kReleaseSteps * period + kRateCounterTurn * (1.0 + static_cast<double> (lane.adsrAfterNoteOff));
            const double e = cycles / clock + (lane.ratesRecur ? Part::kIdleAfterNoteOffSeconds : 0.0);
            longest = std::max (longest, e);
        }
    }
    // a voice whose wave lanes run on goes idle at most Part::kLaneWaitSeconds after the note-off (8.23)
    return std::max (longest, Part::kLaneWaitSeconds) + kLeaveTailSeconds;
}

void BSideProcessor::migrateState (juce::ValueTree& state)
{
    // Before v1.0 the version stays 1 and nothing needs migrating; from v1.0 on, each change adds a
    // step here with a test that loads a state saved by the previous version.
    [[maybe_unused]] const int version = state.getProperty (vs::shell::kStateVersionAttr, 1);
    // if (version < 2) { ... }
}
} // namespace bs

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return vs::shell::createPluginProcessor<bs::BSideProcessor>();
}
