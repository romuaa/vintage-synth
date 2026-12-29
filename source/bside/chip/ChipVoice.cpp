// One chip's whole analog chain (ChipVoice.h; docs/architecture.md 8.19.4). Reachable from the audio thread: no
// allocation, no locks, no exceptions; every loop is bounded (kBlock samples per inner block, kMaxPending writes,
// kMaxConfigs configurations, the half-band filters' pairs).

#include "bside/chip/ChipVoice.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace vs::bside::chip
{
namespace
{
constexpr double kPassHz = ChipVoice::kAntiAliasPassHz;
constexpr double kDeviation = ChipVoice::kAntiAliasDeviation;

bool sameBits (double a, double b) noexcept { return std::bit_cast<std::uint64_t> (a) == std::bit_cast<std::uint64_t> (b); }

/** Model A's output function with blended coefficients (Filter::outputShape's form). */
double shapeWith (const std::array<double, 5>& p, double lp, double lo, double hi) noexcept
{
    const double v = lp < lo ? lo : (lp > hi ? hi : lp);
    return ((((p[4] * v + p[3]) * v + p[2]) * v + p[1]) * v + p[0]) * v;
}

std::array<double, 5> shapeOf (const Filter::Shape& s) noexcept { return { s.p1, s.p2, s.p3, s.p4, s.p5 }; }
} // namespace

ChipVoice::ChipVoice() noexcept
{
    prepare (Config {});
}

void ChipVoice::prepare (const Config& config) noexcept
{
    cfg = config;
    blockSamples = 0;
    c.prepare (cfg);
    c.renderBendVoices (true); // Model A's voice bend in the renderer ("ALIAS"; no effect on Model B)
    st = OutputStage {};
    st.prepare (cfg.model, cfg.internalRate, cfg.volumeDc);
    const HalfBandDesign pre = designHalfBand (cfg.internalRate, kPassHz, kDeviation);
    const HalfBandDesign twice = designHalfBand (2.0 * cfg.internalRate, kPassHz, ChipVoice::kTwiceDeviation);
    mixFir.prepare (pre);
    preAc.prepare (pre);
    preDc.prepare (pre);
    preDirect.prepare (pre);
    upLin.prepare (twice);
    upLow.prepare (twice);
    down.prepare (twice);
    if (cfg.model == Model::A)
    {
        preDelay = pre.delay();
        postDelay = upLin.pairCount() + down.pairCount() - 1;
        shapeDelay = upLin.pairCount() - 1;
        Filter probe;
        probe.prepare (Model::A, cfg.internalRate, cfg.variation);
        probe.setMode (Filter::kLowPass);
        const Filter::Shape s = probe.outputShapeCoefficients();
        lpMin = s.lpMin;
        lpMax = s.lpMax;
    }
    else
    {
        preDelay = 0;
        postDelay = pre.delay();
        shapeDelay = 0;
        lpMin = -1.0e9;
        lpMax = 1.0e9;
    }
    latency = Chip::kLatencySamples + preDelay + postDelay;
    reset();
}

void ChipVoice::setFilter (Filter* f) noexcept
{
    // safe at any time (8.19.4 after the third review): the configurations keep their own output parameters; dynamics
    // changes still waiting belong to the filter left and are dropped (the new filter takes the current registers)
    filter = f;
    dynHead = dynCount = 0;
    outDiffers = false;
    if (filter != nullptr)
    {
        filter->setCutoff (cutoffValue);
        filter->setResonance (resonanceNow >> 4);
        filter->setMode (modeVolumeNow);
        refreshStaticDc();
    }
}

void ChipVoice::reset() noexcept
{
    c.reset();
    st.reset();
    paramHead = paramCount = configHead = configCount = 0;
    nConfigs = 0;
    dynHead = dynCount = 0;
    outDiffers = false;
    overflows = 0;
    cutoffValue = 0.0f;
    lastCutoffChange = 0;
    cutoffChanged = false;
    moving = false;
    resonanceNow = 0;
    modeVolumeNow = 0;
    lastFv = lastDv = -1.0;
    rounding = render::OutputRounding {};
    mixFir.reset();
    preAc.reset();
    preDc.reset();
    preDirect.reset();
    upLin.reset();
    upLow.reset();
    down.reset();
    freshPre = freshPost = true;
    settle = false;
    preDcNow = 0.0;
    postRing = {};
    countRing = {};
    shapeRing = {};
    postPos = countPos = 0;
    ringsClean = false;
    lastFilterIn = lastFilterOut = 0.0;
    injected = 0;
    st.setModeVolume (0);
    st.setRouting (0);
    if (filter != nullptr)
    {
        filter->reset();
        setFilter (filter);
    }
}

void ChipVoice::suspend() noexcept
{
    c.renderStop();
    // what is still waiting takes effect now, in order: the blends and the dynamics' places end (the newest
    // resonance written so far is the filter's), then the queued cutoff, resonance, mode and volume writes
    dynHead = dynCount = 0;
    nConfigs = 0;
    outDiffers = false;
    if (filter != nullptr)
        filter->setResonance (resonanceNow >> 4);
    for (int k = 0; k < paramCount; ++k)
        applyNow (params[static_cast<std::size_t> ((paramHead + k) % kMaxPending)]);
    for (int k = 0; k < configCount; ++k)
        applyNow (configs[static_cast<std::size_t> ((configHead + k) % kMaxPending)]);
    paramHead = paramCount = configHead = configCount = 0;
    lastCutoffChange = 0;
    cutoffChanged = false;
    moving = false;
    if (filter != nullptr)
    {
        filter->setCutoff (cutoffValue);
        filter->reset(); // set to its fixed point at the first sample (settle)
    }
    st.setRouting (c.registerValue (reg::resonanceRouting));
    st.setModeVolume (modeVolumeNow);
    st.reset(); // the board filters: settled at the first sample
    lastFv = lastDv = -1.0;
    rounding = render::OutputRounding {};
    mixFir.reset();
    preAc.reset();
    preDc.reset();
    preDirect.reset();
    upLin.reset();
    upLow.reset();
    down.reset();
    freshPre = freshPost = true;
    settle = true;
    preDcNow = 0.0;
    postRing = {};
    countRing = {};
    shapeRing = {};
    postPos = countPos = 0;
    ringsClean = false;
    lastFilterIn = lastFilterOut = 0.0;
    refreshStaticDc();
}

void ChipVoice::reconfigure (std::uint32_t clockHz, bool authentic, bool volumeDc) noexcept
{
    cfg.clockHz = clockHz;
    cfg.authentic = authentic;
    cfg.volumeDc = volumeDc;
    c.prepare (cfg); // the tables are process-wide and built: the clock's increment and a reset only
    c.renderBendVoices (true);
    st.setVolumeDc (volumeDc);
    reset();
}

// ---- inputs ----

void ChipVoice::write (std::uint8_t reg, std::uint8_t value) noexcept
{
    const auto r = static_cast<std::uint8_t> (reg & reg::kAddressMask);
    c.write (reg, value);
    if (r == reg::cutoffLo || r == reg::cutoffHi)
    {
        const auto fc = static_cast<float> ((c.registerValue (reg::cutoffLo) & 7) | (c.registerValue (reg::cutoffHi) << 3));
        queue (reg::cutoffLo, 0, fc);
    }
    else if (r == reg::resonanceRouting || r == reg::modeVolume)
        queue (r, value, 0.0f);
}

void ChipVoice::setOscillator (int n, const OscInput& in) noexcept { c.setOscillator (n, in); }

void ChipVoice::setFilterInput (const FilterInput& in) noexcept
{
    c.setFilter (in);
    queue (reg::cutoffLo, 0, c.cutoffSmooth());
    queue (reg::resonanceRouting, c.registerValue (reg::resonanceRouting), 0.0f);
    queue (reg::modeVolume, c.registerValue (reg::modeVolume), 0.0f);
}

void ChipVoice::powerOnKeepingTime() noexcept
{
    c.powerOnKeepingTime();
    queue (reg::cutoffLo, 0, 0.0f);
    queue (reg::resonanceRouting, 0, 0.0f);
    queue (reg::modeVolume, 0, 0.0f);
}

void ChipVoice::queue (std::uint8_t reg, std::uint8_t value, float cutoffNew) noexcept
{
    // Only what the filter or the stage read: the cutoff, the resonance nibble, the volume and mode bits (the routing
    // and oscillator 3's mute move in the renderer). The last queued value decides whether a write changes anything.
    Pending p;
    p.reg = reg;
    p.value = value;
    p.cutoff = cutoffNew;
    const Chip::EventTime t = c.renderEventTime();
    if (t.beforeStart)
    {
        applyNow (p);
        return;
    }
    p.sample = t.sample;
    c.unitStepTaps (t.base, p.taps, p.first);
    // volume, mode and resonance blend configurations (band-limited at the write's place); the cutoff is a parameter
    const bool config = reg == reg::modeVolume || reg == reg::resonanceRouting;
    auto& q = config ? configs : params;
    int& head = config ? configHead : paramHead;
    int& count = config ? configCount : paramCount;
    if (count == kMaxPending)
    {
        // full (ChipVoice.h "QUEUE"): the oldest entry is applied at once, as if its sample had come; order and values kept
        ++overflows;
        const Pending& oldest = q[static_cast<std::size_t> (head)];
        if (config)
            beginConfig (oldest);
        else
            applyParam (oldest, static_cast<std::int64_t> (oldest.sample));
        head = (head + 1) % kMaxPending;
        --count;
    }
    q[static_cast<std::size_t> ((head + count) % kMaxPending)] = p;
    ++count;
}

void ChipVoice::applyNow (const Pending& p) noexcept
{
    if (p.reg == reg::modeVolume)
    {
        modeVolumeNow = p.value;
        st.setModeVolume (p.value);
        if (filter != nullptr)
            filter->setMode (p.value);
        for (int i = 0; i < nConfigs; ++i)
        {
            auto& o = old[static_cast<std::size_t> (i)];
            o.stage.setModeVolume (p.value);
            if (filter != nullptr)
                o.filter.setMode (p.value); // Shared: the copies are never run
        }
        refreshStaticDc();
        return;
    }
    if (p.reg == reg::resonanceRouting)
    {
        applyParam (p, 0);
        return;
    }
    cutoffValue = p.cutoff; // part of the starting state: not a movement
    if (filter != nullptr)
        filter->setCutoff (cutoffValue);
}

void ChipVoice::applyParam (const Pending& p, std::int64_t q) noexcept
{
    if (p.reg == reg::resonanceRouting)
    {
        const auto r = static_cast<std::uint8_t> (p.value & 0xf0);
        if (r == resonanceNow)
            return;
        resonanceNow = r;
        if (filter != nullptr)
        {
            filter->setResonance (r >> 4);
            if (outDiffers)
                outNow.setResonance (r >> 4);
            for (int i = 0; i < nConfigs; ++i)
                old[static_cast<std::size_t> (i)].filter.setResonance (r >> 4);
        }
        refreshStaticDc();
        return;
    }
    // the cutoff
    if (! (p.cutoff < cutoffValue || p.cutoff > cutoffValue))
        return;
    cutoffValue = p.cutoff;
    if (cutoffChanged && q - lastCutoffChange < kCutoffSettle)
        moving = true;
    lastCutoffChange = q;
    cutoffChanged = true;
    // from its own sample on, in the filter (the one state's dynamics) and in every configuration's output parameters
    if (! moving && filter != nullptr)
    {
        filter->setCutoff (cutoffValue);
        if (outDiffers)
            outNow.setCutoff (cutoffValue);
        for (int i = 0; i < nConfigs; ++i)
            old[static_cast<std::size_t> (i)].filter.setCutoff (cutoffValue);
    }
}

void ChipVoice::beginConfig (const Pending& p) noexcept
{
    const bool resonanceWrite = p.reg == reg::resonanceRouting;
    if (resonanceWrite && ((p.value & 0xf0) == resonanceNow || filter == nullptr))
    {
        resonanceNow = static_cast<std::uint8_t> (p.value & 0xf0); // unchanged, or Shared (the owner's filter): nothing to blend
        return;
    }
    if (! resonanceWrite && (p.value & 0x7f) == (modeVolumeNow & 0x7f))
    {
        modeVolumeNow = p.value; // only the mute bit (the renderer's): nothing to blend
        st.setModeVolume (p.value);
        return;
    }
    if (nConfigs == kMaxConfigs)
    {
        // bounded: the oldest configuration's blend ends at once (its output parameters only: the dynamics are the one
        // state's and keep their places)
        for (int i = 1; i < nConfigs; ++i)
            old[static_cast<std::size_t> (i - 1)] = old[static_cast<std::size_t> (i)];
        --nConfigs;
    }
    Old& o = old[static_cast<std::size_t> (nConfigs)];
    o.stage = st;
    if (filter != nullptr)
        o.filter = outParams(); // the configuration before the write: its output parameters
    o.sample = p.sample;
    o.first = p.first;
    o.taps = p.taps;
    ++nConfigs;
    if (resonanceWrite)
    {
        // The output equation changes with the blend (band-limited at the write's place, as a mode write's); the
        // DYNAMICS of the one state change at the write's place itself, which lies between two samples: the step that
        // contains it is mixed from the old and the new resonance (stepDynamics), exact to first order in the place. The
        // place: the centre of the blend's weights. Until then the newest output parameters are held apart (outNow).
        resonanceNow = static_cast<std::uint8_t> (p.value & 0xf0);
        if (! outDiffers)
        {
            outNow = *filter;
            outDiffers = true;
        }
        outNow.setResonance (resonanceNow >> 4);
        double centre = 0.0;
        double prev = weightAt (static_cast<std::int64_t> (p.sample) + p.first - 1, p.sample, p.first, p.taps);
        for (int k = 0; k <= render::kKernelTaps; ++k)
        {
            const std::int64_t q = static_cast<std::int64_t> (p.sample) + p.first + k;
            const double w = weightAt (q, p.sample, p.first, p.taps);
            centre += (w - prev) * static_cast<double> (q);
            prev = w;
        }
        const double fl = std::floor (centre);
        pushDynChange ({ static_cast<std::int64_t> (fl), centre - fl, resonanceNow >> 4 });
    }
    else
    {
        modeVolumeNow = p.value;
        st.setModeVolume (p.value);
        if (filter != nullptr)
        {
            filter->setMode (p.value); // the output row only: the dynamics do not depend on the mode
            if (outDiffers)
                outNow.setMode (p.value);
        }
    }
    refreshStaticDc();
}

void ChipVoice::pushDynChange (const DynChange& d) noexcept
{
    if (dynCount == kMaxPending)
    {
        // full: the oldest change takes effect at once (cannot happen with fewer than kMaxPending resonance writes
        // within one write's window; ChipVoice.h "TIMING")
        filter->setResonance (dyn[static_cast<std::size_t> (dynHead)].resonance);
        dynHead = (dynHead + 1) % kMaxPending;
        --dynCount;
    }
    dyn[static_cast<std::size_t> ((dynHead + dynCount) % kMaxPending)] = d;
    ++dynCount;
}

double ChipVoice::peekConfig (Filter& outputParams, double in, double& lowPass) noexcept
{
    return moving ? outputParams.peekWithCutoffLinearDouble (in, cutoffValue, *filter, lowPass) : outputParams.peekLinearDouble (in, *filter, lowPass);
}

void ChipVoice::stepDynamics (double in, std::int64_t t) noexcept
{
    // the changes placed in this sample. A change is pushed at the first sample of its write's window, which lies at
    // least 7 samples before its place (the long kernel's centre), and this runs at every filter sample, so a change's
    // place is never already behind (`at < t`): checked by a probe over the whole B-Side suite and the full write set
    // (S3b-2 closing round); were it so, it would simply be mixed into this sample's step.
    int n = 0;
    std::array<double, kMaxStepMix> alpha {};
    std::array<int, kMaxStepMix> res {};
    while (dynCount > 0 && dyn[static_cast<std::size_t> (dynHead)].at <= t)
    {
        const DynChange& d = dyn[static_cast<std::size_t> (dynHead)];
        if (n == kMaxStepMix)
        {
            // more than kMaxStepMix changes in one sample: the last kept one takes this one's resonance (its place
            // stays), so the parameters after the sample are always the newest written
            res[static_cast<std::size_t> (n - 1)] = d.resonance;
        }
        else
        {
            alpha[static_cast<std::size_t> (n)] = d.alpha;
            res[static_cast<std::size_t> (n)] = d.resonance;
            ++n;
        }
        dynHead = (dynHead + 1) % kMaxPending;
        --dynCount;
    }
    double unused = 0.0;
    if (n == 0)
        runFilter (*filter, in, unused);
    else
    {
        // the step from one state with each parameter set in turn, weighted by the part of the step it holds: the
        // parameters before the first change for alpha_1, after change j for alpha_j+1 - alpha_j, the last for 1 - alpha_n
        stepCopy[0] = *filter;
        for (int j = 1; j <= n; ++j)
        {
            stepCopy[static_cast<std::size_t> (j)] = stepCopy[static_cast<std::size_t> (j - 1)];
            stepCopy[static_cast<std::size_t> (j)].setResonance (res[static_cast<std::size_t> (j - 1)]);
            // with the cutoff moving, outNow's table is built (its output equation ran this sample): the same one unless
            // a newer resonance is already written
            stepCopy[static_cast<std::size_t> (j)].adoptCutTable (outNow);
        }
        std::array<double, 2> mix { 0.0, 0.0 };
        double before = 0.0;
        for (int j = 0; j <= n; ++j)
        {
            const double until = j < n ? std::max (alpha[static_cast<std::size_t> (j)], before) : 1.0;
            const double w = until - before;
            before = until;
            runFilter (stepCopy[static_cast<std::size_t> (j)], in, unused);
            const auto sj = stepCopy[static_cast<std::size_t> (j)].state();
            mix[0] += w * sj[0];
            mix[1] += w * sj[1];
        }
        filter->setResonance (res[static_cast<std::size_t> (n - 1)]);
        filter->adoptCutTable (stepCopy[static_cast<std::size_t> (n)]); // the last step ran with these parameters
        filter->setState (mix);
    }
    if (dynCount == 0)
        outDiffers = false; // the filter's parameters are the newest written again
}

void ChipVoice::refreshStaticDc() noexcept
{
    // with volume DC off the stage subtracts what the filter makes of its bus's static DC (OutputStage "volumeDc off"):
    // Model B the voices' DC at the counts, Model A the pre-filtered voices' DC the filter is fed; Shared: the owner's
    // figure, per sample (chainSample)
    if (filter == nullptr)
        return;
    const bool a = cfg.model == Model::A;
    st.setFilterStaticDc (outParams().staticOutput (a ? preDcNow : st.staticFilterBusDc()));
    for (int i = 0; i < nConfigs; ++i)
    {
        auto& o = old[static_cast<std::size_t> (i)];
        o.stage.setFilterStaticDc (o.filter.staticOutput (a ? preDcNow : o.stage.staticFilterBusDc()));
    }
}

// ---- per output sample ----

double ChipVoice::weightAt (std::int64_t q, std::uint64_t sample, int first, const std::array<double, render::kKernelTaps>& taps) noexcept
{
    const auto s = static_cast<std::int64_t> (sample);
    const std::int64_t k = q - (s + first);
    double w = q >= s ? 1.0 : 0.0;
    if (k >= 0 && k < render::kKernelTaps)
        w += taps[static_cast<std::size_t> (k)];
    return w;
}

void ChipVoice::advanceTo (std::int64_t q) noexcept
{
    // parameters from their own sample on
    while (paramCount > 0 && static_cast<std::int64_t> (params[static_cast<std::size_t> (paramHead)].sample) <= q)
    {
        applyParam (params[static_cast<std::size_t> (paramHead)], q);
        paramHead = (paramHead + 1) % kMaxPending;
        --paramCount;
    }
    // configurations from the first sample of their window on
    while (configCount > 0)
    {
        const Pending& p = configs[static_cast<std::size_t> (configHead)];
        if (static_cast<std::int64_t> (p.sample) + p.first > q)
            break;
        beginConfig (p);
        configHead = (configHead + 1) % kMaxPending;
        --configCount;
    }
    // the oldest configuration retires once its transition is complete
    while (nConfigs > 0)
    {
        const Old& o = old[0];
        if (q < static_cast<std::int64_t> (o.sample) + o.first + render::kKernelTaps || q < static_cast<std::int64_t> (o.sample))
            break;
        for (int i = 1; i < nConfigs; ++i)
            old[static_cast<std::size_t> (i - 1)] = old[static_cast<std::size_t> (i)];
        --nConfigs;
    }
    // a moving cutoff that has stood still long enough: the stored cutoff again (process)
    if (moving && q - lastCutoffChange >= kCutoffSettle)
    {
        moving = false;
        if (filter != nullptr)
        {
            filter->setCutoff (cutoffValue);
            if (outDiffers)
                outNow.setCutoff (cutoffValue);
            for (int i = 0; i < nConfigs; ++i)
                old[static_cast<std::size_t> (i)].filter.setCutoff (cutoffValue);
        }
    }
}

double ChipVoice::runFilter (Filter& f, double in, double& lowPass) const noexcept
{
    return moving ? f.processWithCutoffLinearDouble (in, cutoffValue, lowPass) : f.processLinearDouble (in, lowPass);
}

void ChipVoice::prepareBlock (int n) noexcept
{
    if (cfg.model != Model::A)
    {
        for (int i = 0; i < n; ++i)
        {
            const auto j = static_cast<std::size_t> (i);
            cF[j] = fv[j];
            cD[j] = dv[j];
        }
        return;
    }
    // Model A: both buses through the pre-filter (the filter bus's audio and envelopes, its voices' DC, and the direct
    // bus's whole sum with the counts of its own sample); the counts the stage uses wait for the delayed signal
    const double vdc = OutputStage::voiceDc (Model::A);
    for (int i = 0; i < n; ++i)
    {
        const auto j = static_cast<std::size_t> (i);
        const double ac = st.filterInputAc (fa[j], fe[j]);
        const double dc = vdc * fv[j];
        const double di = st.directSumWith (da[j], de[j], dv[j]);
        if (freshPre)
        {
            // after suspend the static level (no audio, envelopes 0: the voices' DC only), else the first input
            preAc.prime (settle ? 0.0 : ac);
            preDc.prime (dc);
            preDirect.prime (settle ? st.directSumWith (0.0, 0.0, dv[j]) : di);
            for (auto& r : countRing)
                r = { fv[j], dv[j] };
            freshPre = false;
        }
        pAc[j] = preAc.process (ac);
        pDi[j] = preDirect.process (di);
        // the voices' DC moves only at routing writes: once it has stood still for the filter's length the FIR returns
        // it as it is and skips its taps (HalfBandFir: a constant input), Per Note and Shared alike
        pDc[j] = preDc.process (dc);
        countPos = (countPos + 1) & (kDelayRing - 1);
        countRing[static_cast<std::size_t> (countPos)] = { fv[j], dv[j] };
        const auto& late = countRing[static_cast<std::size_t> ((countPos + kDelayRing - preDelay) & (kDelayRing - 1))];
        cF[j] = late[0];
        cD[j] = late[1];
    }
}

double ChipVoice::chainSample (int i, std::int64_t q, bool shared, const Filter::Shape* sharedShape, const double* sharedLinear, const double* sharedLowPass,
                               const double* sharedStaticOut, int chips, const double* sharedWeight) noexcept
{
    const auto j = static_cast<std::size_t> (i);
    const bool modelA = cfg.model == Model::A;
    const std::int64_t t = q - preDelay; // the filter's signal time
    advanceTo (t);
    if (cF[j] < lastFv || cF[j] > lastFv || cD[j] < lastDv || cD[j] > lastDv)
    {
        lastFv = cF[j];
        lastDv = cD[j];
        st.setVoices (cF[j], cD[j]);
        for (int k = 0; k < nConfigs; ++k)
            old[static_cast<std::size_t> (k)].stage.setVoices (cF[j], cD[j]);
        refreshStaticDc();
    }

    // the filter: its linear output and low-pass value per configuration (Per Note) or the owner's (Shared); the share
    double lin = 0.0, lp = 0.0, so = 0.0, pScale = 1.0;
    double settleLin = 0.0, settleLp = 0.0; // after suspend (Per Note): the filter's output on the static level
    std::array<double, kMaxConfigs> linOld {};
    Filter::Shape shapeNow {}; // the output function of the filter in effect (Per Note: the voice's; Shared: the owner's)
    if (! shared)
    {
        if (modelA && ! sameBits (pDc[j], preDcNow))
        {
            preDcNow = pDc[j];
            refreshStaticDc();
        }
        const double in = modelA ? pAc[j] + pDc[j] : st.filterInput (fa[j], fe[j]);
        if (settle)
        {
            // after suspend: the filter starts on its fixed point for the static level (the voices' DC, no audio, the
            // envelopes at 0), and what it outputs there primes the stages after it
            const double inStatic = modelA ? pDc[j] : st.filterInput (0.0, 0.0);
            filter->primeSteady (inStatic);
            settleLin = outParams().peekLinearDouble (inStatic, *filter, settleLp);
        }
        if (nConfigs == 0 && ! outDiffers)
            lin = runFilter (*filter, in, lp); // no write in flight: one step, as always
        else
        {
            // every configuration's output equation at the one state, then the state advances once (its dynamics
            // changes placed in this sample mixed in)
            lin = peekConfig (outParams(), in, lp);
            for (int k = 0; k < nConfigs; ++k)
            {
                double lpk = 0.0;
                linOld[static_cast<std::size_t> (k)] = peekConfig (old[static_cast<std::size_t> (k)].filter, in, lpk);
            }
            stepDynamics (in, t);
        }
        lastFilterIn = in;
        const Filter& cur = outParams();
        lastFilterOut = lin + cur.outputShape (lp);
        shapeNow = cur.outputShapeCoefficients();
    }
    else
    {
        if (sharedShape != nullptr)
            shapeNow = sharedShape[j];
        so = sharedStaticOut[j];
        st.setFilterStaticDc (so);
        for (int k = 0; k < nConfigs; ++k)
            old[static_cast<std::size_t> (k)].stage.setFilterStaticDc (so);
        lin = sharedLinear[j];
        lp = sharedLowPass != nullptr ? sharedLowPass[j] : 0.0;
        if (sharedWeight != nullptr)
        {
            // this chip's share as a weight (finishSharedWeighted): the static output in full, w of the rest; a weight
            // of 1 is the filter's output itself (no arithmetic on it: bit for bit Per Note)
            const double w = sharedWeight[j];
            if (settle)
            {
                settleLin = w < 1.0 ? (sharedSettleLin - so) * w + so : sharedSettleLin;
                settleLp = sharedSettleLp;
            }
            if (w < 1.0)
            {
                lin = (lin - so) * w + so;
                pScale = w;
            }
        }
        else
        {
            if (settle)
            {
                // after suspend: the owner's filter on this chip's static level (settleShared)
                settleLin = chips > 1 ? (sharedSettleLin - so) / static_cast<double> (chips) + so : sharedSettleLin;
                settleLp = sharedSettleLp;
            }
            if (chips > 1)
            {
                // this chip's share (OutputStage "SHARED"): the static output in full, 1/n of the rest (the output
                // function's part through pScale)
                const double n = static_cast<double> (chips);
                lin = (lin - so) / n + so;
                pScale = 1.0 / n;
            }
        }
        for (int k = 0; k < nConfigs; ++k)
            linOld[static_cast<std::size_t> (k)] = lin;
    }
    const double di = modelA ? pDi[j] : st.directSumWith (da[j], de[j], dv[j]);

    // the configurations blended at the mixer's input (gain x sum) and after the curve (its coefficients)
    double x = 0.0, pa = 0.0, pb = 0.0, pp = 0.0;
    std::array<double, 5> shape {};
    if (nConfigs == 0)
    {
        const double g = st.gainFactor();
        x = g * (lin + di);
        pa = st.postScale();
        pb = st.postOffset();
        pp = st.postGain();
        if (modelA)
        {
            const auto p = shapeOf (shapeNow);
            for (std::size_t m = 0; m < 5; ++m)
                shape[m] = g * pScale * p[m];
        }
    }
    else
    {
        // y = sum over the configurations of (h_i - h_i+1) y_i: h_i the unit step into configuration i (h_0 = 1), the
        // current one last
        auto add = [&] (double w, const OutputStage& stage, double l, const Filter::Shape& f) {
            const double g = stage.gainFactor();
            x += w * g * (l + di);
            pa += w * stage.postScale();
            pb += w * stage.postOffset();
            pp += w * stage.postGain();
            if (modelA)
            {
                const auto p = shapeOf (f);
                for (std::size_t m = 0; m < 5; ++m)
                    shape[m] += w * g * pScale * p[m];
            }
        };
        const Old& newest = old[static_cast<std::size_t> (nConfigs - 1)];
        double hNext = weightAt (t, newest.sample, newest.first, newest.taps);
        add (hNext, st, lin, shapeNow);
        for (int k = nConfigs - 1; k >= 0; --k)
        {
            const Old& o = old[static_cast<std::size_t> (k)];
            const Old& before = old[static_cast<std::size_t> (k > 0 ? k - 1 : 0)];
            const double h = k > 0 ? weightAt (t, before.sample, before.first, before.taps) : 1.0;
            add (h - hNext, o.stage, linOld[static_cast<std::size_t> (k)], shared ? shapeNow : o.filter.outputShapeCoefficients());
            hNext = h;
        }
    }

    // the anti-alias stages; the post-curve coefficients delayed with the signal
    double settleMix = 0.0; // after suspend (Per Note): the mixer's value on the static level
    if (freshPost)
    {
        double xp = x, lpp = lp;
        if (settle && nConfigs == 0)
        {
            xp = st.gainFactor() * (settleLin + st.directSumWith (0.0, 0.0, modelA ? cD[j] : dv[j]));
            lpp = settleLp;
            const double ms = st.mixerCurve (xp + shapeWith (shape, lpp, lpMin, lpMax));
            settleMix = pa * ms + pb;
        }
        else if (settle)
            settleMix = pa * st.mixerCurve (x + shapeWith (shape, lp, lpMin, lpMax)) + pb; // a write in flight: the first value
        mixFir.prime (xp);
        upLin.prime (xp);
        upLow.prime (lpp);
        down.prime (st.mixerCurve (xp + shapeWith (shape, lpp, lpMin, lpMax)));
        for (auto& r : postRing)
            r = { pa, pb, pp };
        for (auto& r : shapeRing)
            r = shape;
        freshPost = false;
    }
    postPos = (postPos + 1) & (kDelayRing - 1);
    postRing[static_cast<std::size_t> (postPos)] = { pa, pb, pp };
    ringsClean = false; // fastBlock looks at the rings again before it relies on them
    const auto& post = postRing[static_cast<std::size_t> ((postPos + kDelayRing - postDelay) & (kDelayRing - 1))];
    double m = 0.0;
    if (! modelA)
        m = st.mixerCurve (mixFir.process (x));
    else
    {
        // the coefficients with the low-pass value they act on: the interpolator's second output is the input
        // shapeDelay samples ago, its first lies half a sample earlier, so it takes the mean of the coefficients of
        // shapeDelay and shapeDelay + 1 samples ago (the interpolated coefficients for the interpolated sample)
        shapeRing[static_cast<std::size_t> (postPos)] = shape;
        const auto& sh = shapeRing[static_cast<std::size_t> ((postPos + kDelayRing - shapeDelay) & (kDelayRing - 1))];
        const auto& shBefore = shapeRing[static_cast<std::size_t> ((postPos + kDelayRing - shapeDelay - 1) & (kDelayRing - 1))];
        std::array<double, 5> shMid {};
        for (std::size_t k = 0; k < 5; ++k)
            shMid[k] = 0.5 * (sh[k] + shBefore[k]);
        double l0 = 0.0, l1 = 0.0, p0 = 0.0, p1 = 0.0;
        upLin.process (x, l0, l1);
        upLow.process (lp, p0, p1);
        const double m0 = st.mixerCurve (l0 + shapeWith (shMid, p0, lpMin, lpMax));
        const double m1 = st.mixerCurve (l1 + shapeWith (sh, p1, lpMin, lpMax));
        m = down.process (m0, m1);
    }
    const double mix = post[0] * m + post[1];
    if (settle)
    {
        st.primeBoard (settleMix); // after suspend: the board filters start on their steady state for the static level
        settle = false;
    }
    return board ? st.board (mix, post[2]) : mix * post[2];
}

Chip::BusBlock ChipVoice::block() noexcept
{
    return { fa.data(), da.data(), fe.data(), de.data(), fv.data(), dv.data() };
}

int ChipVoice::renderUntil (double* out, int maxSamples, std::uint64_t untilCycle) noexcept
{
    if (filter == nullptr)
        return 0;
    int done = 0;
    while (done < maxSamples)
    {
        const int want = std::min (kBlock, maxSamples - done);
        blockStart = c.renderSampleIndex();
        const int n = c.renderBusesUntil (block(), want, untilCycle);
        prepareBlock (n);
        const std::int64_t q0 = static_cast<std::int64_t> (blockStart) - kRingLag;
        if (! fastBlock (n, q0, out + done))
            for (int i = 0; i < n; ++i)
                out[done + i] += chainSample (i, q0 + i, false, nullptr, nullptr, nullptr, nullptr, 1, nullptr);
        done += n;
        if (n < want)
            break;
    }
    return done;
}

bool ChipVoice::ringsUniform (const std::array<double, 3>& postNow, const std::array<double, 5>& shapeNow) noexcept
{
    if (ringsClean)
    {
        // nothing has written the rings since they were found uniform: only the current values can have moved (a write
        // applied outside a sample, the owner's setVariation on the lent filter)
        const auto& last = postRing[static_cast<std::size_t> (postPos)];
        bool same = sameBits (last[0], postNow[0]) && sameBits (last[1], postNow[1]) && sameBits (last[2], postNow[2]);
        if (same && cfg.model == Model::A)
        {
            const auto& sh = shapeRing[static_cast<std::size_t> (postPos)];
            for (std::size_t k = 0; k < 5; ++k)
                same = same && sameBits (sh[k], shapeNow[k]);
        }
        return same;
    }
    // every entry a sample of this block can read: the newest postDelay (the output function's: shapeDelay + 1)
    for (int d = 0; d <= postDelay; ++d)
    {
        const auto& e = postRing[static_cast<std::size_t> ((postPos + kDelayRing - d) & (kDelayRing - 1))];
        if (! (sameBits (e[0], postNow[0]) && sameBits (e[1], postNow[1]) && sameBits (e[2], postNow[2])))
            return false;
    }
    if (cfg.model == Model::A)
        for (int d = 0; d <= shapeDelay + 1; ++d)
        {
            const auto& e = shapeRing[static_cast<std::size_t> ((postPos + kDelayRing - d) & (kDelayRing - 1))];
            for (std::size_t k = 0; k < 5; ++k)
                if (! sameBits (e[k], shapeNow[k]))
                    return false;
        }
    // the whole of both rings now counts as holding these values: entries older than a sample can read are never read
    // before they are written again, and fastBlock leaves the rings alone
    ringsClean = true;
    return true;
}

bool ChipVoice::fastBlock (int n, std::int64_t q0, double* out) noexcept
{
    if (n <= 0)
        return true;
    if (! blockPath || settle || freshPost || nConfigs != 0 || outDiffers || dynCount != 0 || moving || filter == nullptr)
        return false;
    // nothing becomes due before the block's last sample (advanceTo's conditions at the filter's signal time)
    const std::int64_t tLast = q0 + n - 1 - preDelay;
    if (paramCount > 0 && static_cast<std::int64_t> (params[static_cast<std::size_t> (paramHead)].sample) <= tLast)
        return false;
    if (configCount > 0)
    {
        const Pending& p = configs[static_cast<std::size_t> (configHead)];
        if (static_cast<std::int64_t> (p.sample) + p.first <= tLast)
            return false;
    }
    // the voice counts as the stage has them (a routing or mute write moves them: setVoices), Model A's pre-filtered
    // voice DC as the stage's static DC was taken for
    const bool modelA = cfg.model == Model::A;
    bool steady = true;
    for (int i = 0; i < n; ++i)
    {
        const auto j = static_cast<std::size_t> (i);
        steady = steady && sameBits (cF[j], lastFv) && sameBits (cD[j], lastDv);
    }
    if (modelA)
        for (int i = 0; i < n; ++i)
            steady = steady && sameBits (pDc[static_cast<std::size_t> (i)], preDcNow);
    if (! steady)
        return false;

    Filter& f = *filter;
    const double g = st.gainFactor();
    const double pa = st.postScale(), pb = st.postOffset(), pp = st.postGain();
    std::array<double, 5> shape {};
    if (modelA)
    {
        // chainSample: shape[m] = g * pScale * p[m] with pScale = 1 (Per Note)
        const auto p = shapeOf (f.outputShapeCoefficients());
        for (std::size_t m = 0; m < 5; ++m)
            shape[m] = g * p[m];
    }
    if (! ringsUniform ({ pa, pb, pp }, shape))
        return false;

    double in = 0.0, lin = 0.0, lp = 0.0;
    if (! modelA)
    {
        for (int i = 0; i < n; ++i)
        {
            const auto j = static_cast<std::size_t> (i);
            in = st.filterInput (fa[j], fe[j]);
            lin = f.processLinearDoubleInline (in, lp);
            const double di = st.directSumWith (da[j], de[j], dv[j]);
            const double x = g * (lin + di);
            const double m = st.mixerCurveInline (mixFir.processInline (x));
            const double mix = pa * m + pb;
            out[i] += board ? st.boardInline (mix, pp) : mix * pp;
        }
    }
    else
    {
        // the delayed coefficients all equal `shape`, so the interpolated sample's mean of two of them is `shape` too
        // (0.5 * (s + s) = s exactly)
        for (int i = 0; i < n; ++i)
        {
            const auto j = static_cast<std::size_t> (i);
            in = pAc[j] + pDc[j];
            lin = f.processLinearDoubleInline (in, lp);
            const double di = pDi[j];
            const double x = g * (lin + di);
            double l0 = 0.0, l1 = 0.0, p0 = 0.0, p1 = 0.0;
            upLin.processInline (x, l0, l1);
            upLow.processInline (lp, p0, p1);
            const double m0 = st.mixerCurveInline (l0 + shapeWith (shape, p0, lpMin, lpMax));
            const double m1 = st.mixerCurveInline (l1 + shapeWith (shape, p1, lpMin, lpMax));
            const double m = down.processInline (m0, m1);
            const double mix = pa * m + pb;
            out[i] += board ? st.boardInline (mix, pp) : mix * pp;
        }
    }
    lastFilterIn = in;
    lastFilterOut = lin + f.outputShape (lp);
    blockSamples += static_cast<std::uint64_t> (n);
    return true;
}

void ChipVoice::render (double* out, int numInternalSamples) noexcept
{
    renderUntil (out, numInternalSamples, ~std::uint64_t { 0 });
}

int ChipVoice::renderUntil (float* out, int maxSamples, std::uint64_t untilCycle) noexcept
{
    if (filter == nullptr)
        return 0;
    int done = 0;
    while (done < maxSamples)
    {
        const int want = std::min (kBlock, maxSamples - done);
        blockStart = c.renderSampleIndex();
        const int n = c.renderBusesUntil (block(), want, untilCycle);
        prepareBlock (n);
        for (int i = 0; i < n; ++i)
            out[done + i] += rounding.next (chainSample (i, static_cast<std::int64_t> (blockStart) + i - kRingLag, false, nullptr, nullptr, nullptr, nullptr, 1, nullptr));
        done += n;
        if (n < want)
            break;
    }
    return done;
}

std::int64_t ChipVoice::sharedSwitchSample() noexcept
{
    const Chip::EventTime t = c.renderEventTime();
    if (t.beforeStart)
        return -1;
    // the write lies `base` (0 .. 2) samples before the end of sample t.sample (Chip.h "EVENT TIME"), where Per Note's
    // blend (the long kernel's unit step there, ChipVoice::queue) has its centre; the filter's signal sample nearest it
    // is t.sample + floor (1 - base), shown at the bus sample filterLagSamples () later (tested at every cycle of three
    // samples per rate: within 0.45 samples of the blend's centre)
    return static_cast<std::int64_t> (t.sample) + filterLagSamples() + static_cast<std::int64_t> (std::floor (1.0 - t.base));
}

int ChipVoice::renderBusesUntil (int maxSamples, std::uint64_t untilCycle) noexcept
{
    blockStart = c.renderSampleIndex();
    const int n = c.renderBusesUntil (block(), std::min (kBlock, maxSamples), untilCycle);
    prepareBlock (n);
    return n;
}

double ChipVoice::filterInputAc (int i) const noexcept
{
    const auto j = static_cast<std::size_t> (i);
    return cfg.model == Model::A ? pAc[j] : st.filterInputAc (fa[j], fe[j]);
}

double ChipVoice::staticFilterBusDc (int i) const noexcept
{
    const auto j = static_cast<std::size_t> (i);
    return cfg.model == Model::A ? pDc[j] : OutputStage::voiceDc (cfg.model) * fv[j];
}

void ChipVoice::finishShared (const Filter::Shape* sharedShape, const double* sharedLinear, const double* sharedLowPass, const double* filterStaticOut,
                              int chips, double* out, int n) noexcept
{
    for (int i = 0; i < n && i < kBlock; ++i)
        out[i] += chainSample (i, static_cast<std::int64_t> (blockStart) + i - kRingLag, true, sharedShape, sharedLinear, sharedLowPass, filterStaticOut, chips, nullptr);
}

void ChipVoice::finishSharedWeighted (const Filter::Shape* sharedShape, const double* sharedLinear, const double* sharedLowPass,
                                      const double* filterStaticOut, const double* weight, double* out, int n) noexcept
{
    for (int i = 0; i < n && i < kBlock; ++i)
        out[i] += chainSample (i, static_cast<std::int64_t> (blockStart) + i - kRingLag, true, sharedShape, sharedLinear, sharedLowPass, filterStaticOut, 1, weight);
}

void ChipVoice::processBuses (const Chip::BusBlock& in, int n, double* out) noexcept
{
    if (filter == nullptr)
        return;
    int done = 0;
    while (done < n)
    {
        const int k = std::min (kBlock, n - done);
        for (int i = 0; i < k; ++i)
        {
            const auto j = static_cast<std::size_t> (i);
            const auto s = static_cast<std::size_t> (done + i);
            fa[j] = in.filterAudio[s];
            da[j] = in.directAudio[s];
            fe[j] = in.filterEnvelope[s];
            de[j] = in.directEnvelope[s];
            fv[j] = in.filterVoices[s];
            dv[j] = in.directVoices[s];
        }
        prepareBlock (k);
        for (int i = 0; i < k; ++i)
            out[done + i] += chainSample (i, static_cast<std::int64_t> (injected++) - kRingLag, false, nullptr, nullptr, nullptr, nullptr, 1, nullptr);
        done += k;
    }
}
} // namespace vs::bside::chip
