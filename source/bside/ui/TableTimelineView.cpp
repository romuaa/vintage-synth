#include "bside/ui/TableTimelineView.h"

#include "bside/chip/Filter.h"

#include <algorithm>
#include <cmath>

namespace bs::ui
{
using vs::ui::colour;
using vs::ui::Tok;
namespace prg = vs::bside::program;

namespace
{
constexpr float kGutter = 70.0f;    // lane names
constexpr float kTopRow = 18.0f;    // beat labels, tempo note
constexpr float kBottomRow = 18.0f; // seconds, "key released"
constexpr float kUnusedLane = 20.0f;
constexpr int kMaxPitchLabels = 40, kMaxWaveLabels = 12, kMaxFilterLabels = 16;

juce::String noteName (int note)
{
    static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int n = std::clamp (note, 0, 127);
    return juce::String (names[n % 12]) + juce::String (n / 12 - 1);
}

/** "+5", "-3", "0" (semitones from note 60, rounded). */
juce::String relativeText (int semis) { return semis >= 0 ? "+" + juce::String (semis) : juce::String (semis); }

/** The waveform of a control register in the Oscillators page's words, with sync and ring. */
juce::String waveName (std::uint8_t ctrl)
{
    juce::StringArray parts;
    if ((ctrl & prg::bitTri) != 0) parts.add ("Tri");
    if ((ctrl & prg::bitSaw) != 0) parts.add ("Saw");
    if ((ctrl & prg::bitPulse) != 0) parts.add ("Pulse");
    if ((ctrl & prg::bitNoise) != 0) parts.add ("Noise");
    juce::String s = parts.size() == 1 ? (parts[0] == "Tri" ? juce::String ("Triangle") : parts[0]) : parts.joinIntoString ("+");
    if (s.isEmpty())
        s = "silent";
    if ((ctrl & prg::bitSync) != 0) s << ", sync";
    if ((ctrl & prg::bitRing) != 0) s << ", ring";
    return s;
}

juce::String modeName (int bits)
{
    juce::StringArray parts;
    if ((bits & 1) != 0) parts.add ("low");
    if ((bits & 2) != 0) parts.add ("band");
    if ((bits & 4) != 0) parts.add ("high");
    return parts.isEmpty() ? juce::String ("off") : parts.joinIntoString ("+");
}

/** A frequency as the cutoff's own text writes it (9.9.5): whole Hz below 1000, else kHz with two decimals below 10, else one. */
juce::String hzText (double hz)
{
    const double whole = std::floor (hz + 0.5);
    if (whole < 1000.0)
        return juce::String (static_cast<int> (whole)) + " Hz";
    const double k2 = std::floor (hz / 10.0 + 0.5) / 100.0;
    if (k2 < 10.0)
        return juce::String (k2, 2) + " kHz";
    return juce::String (std::floor (hz / 100.0 + 0.5) / 10.0, 1) + " kHz";
}

bool hasWave (std::uint8_t ctrl) noexcept { return (ctrl & 0xf0) != 0; }

/** The pitch a block shows: a note number for an absolute pitch, else the rounded semitones from note 60. */
int shownPitch (const model::TimelineColumn& c, int n) noexcept
{
    const double s = static_cast<double> (c.semitones[n]);
    return static_cast<int> (std::floor ((c.absolutePitch[n] ? s : s - 60.0) + 0.5));
}
} // namespace

TableTimelineView::TableTimelineView (vs::ui::UiContext& ctx, int part, PageServices& services)
    : partIndex (part), svc (services), fonts (ctx.theme)
{
    setTitle (vs::ui::partPrefix (part) + "table timeline: what the table plays");
    setComponentID (prefixOf (part) + "table.timeline");
    setInterceptsMouseClicks (false, false);
    vs::ui::setHelp (*this, "ui.table_timeline", "What the table plays", ctx.help);
    rebuild();
}

TableTimelineView::~TableTimelineView() = default;

std::unique_ptr<juce::AccessibilityHandler> TableTimelineView::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::image);
}

void TableTimelineView::setPicture (const Picture& p)
{
    picture = p;
    rebuild();
}

void TableTimelineView::resized() { rebuild(); }

float TableTimelineView::columnX (int k) const noexcept { return gridX + static_cast<float> (k) * colW; }

void TableTimelineView::addText (const juce::String& text, juce::Rectangle<float> area, juce::Colour c, bool bold, juce::Justification j)
{
    texts.emplace_back();
    texts.back().setLine (text, bold ? fonts.smallBold : fonts.small, area, j);
    textColours.push_back (c);
}

void TableTimelineView::rebuild()
{
    rects.clear();
    texts.clear();
    textColours.clear();
    beatX.clear();
    releaseLineX = -1.0f;
    placed.clear();
    quiet.clear();
    columns = 0;
    const auto bounds = getLocalBounds().toFloat();
    plot = bounds.withTrimmedLeft (kGutter).withTrimmedTop (kTopRow).withTrimmedBottom (kBottomRow).withTrimmedRight (6.0f);
    gridX = plot.getX();
    const auto* m = picture.model;
    const bool show = picture.hasTable && m != nullptr && m->numTicksRun() > 0 && ! bounds.isEmpty();
    if (! show)
    {
        if (! bounds.isEmpty())
        {
            texts.emplace_back();
            texts.back().set ("This sound has no table: every note follows the Oscillators and Filter + Chip pages.", fonts.text, bounds.reduced (16.0f),
                              juce::Justification::centred, 2);
            textColours.push_back (colour (Tok::TextSecondary));
        }
        summary = "This sound has no table.";
        setDescription (summary);
        repaint();
        return;
    }

    columns = m->numTicksRun();
    colW = plot.getWidth() / static_cast<float> (columns);
    const double stepSeconds = static_cast<double> (m->period()) / static_cast<double> (m->clockHz());
    const double totalSeconds = stepSeconds * static_cast<double> (columns);
    const auto grey = colour (Tok::TextSecondary);

    // the background of the plot
    rects.push_back ({ plot, colour (Tok::BgTrack) });

    // the key release: the note-off comes half a step before the first released step (the run's own time); labels keep clear of it
    const bool hasRelease = static_cast<int> (m->noteOffTick()) < columns;
    const float rx = columnX (static_cast<int> (m->noteOffTick())) - 0.5f * colW;
    releaseLineX = hasRelease ? rx : -1.0f;
    if (hasRelease)
        placed.push_back ({ rx - 3.0f, plot.getY(), 7.0f, plot.getHeight() });

    // lanes: Osc 1-3, Filter; unused ones are one line high
    bool used[4] {};
    int numUsed = 0;
    for (int n = 0; n < 3; ++n)
        used[n] = picture.laneUsed[static_cast<std::size_t> (n)] || picture.laneUsed[static_cast<std::size_t> (3 + n)];
    used[3] = picture.laneUsed[prg::Filter];
    for (bool u : used)
        numUsed += u ? 1 : 0;
    const float usedH = numUsed > 0 ? (plot.getHeight() - static_cast<float> (4 - numUsed) * kUnusedLane) / static_cast<float> (numUsed) : 0.0f;
    float y = plot.getY();
    for (int lane = 0; lane < 4; ++lane)
    {
        const float h = used[lane] ? usedH : kUnusedLane;
        const juce::Rectangle<float> r (plot.getX(), y, plot.getWidth(), h);
        if (lane > 0)
            rects.push_back ({ juce::Rectangle<float> (0.0f, y, bounds.getWidth(), 1.0f), colour (Tok::BgWindow) });
        if (lane < 3)
            layoutOsc (lane, r);
        else
            layoutFilter (r);
        y += h;
    }

    // beats: lines at multiples of 60 / bpm from the note-on (beat 1)
    const double beat = 60.0 / std::clamp (std::isfinite (picture.bpm) ? picture.bpm : 120.0, 1.0, 1000.0);
    const auto beatColour = grey.withAlpha (vs::ui::metrics::kAxisAlpha);
    float lastLabel = -1.0e9f;
    const float noteW = picture.tempoNote.isEmpty() ? 0.0f : vs::ui::PreparedText::widthOf (picture.tempoNote, fonts.small) + 8.0f;
    for (int j = 0; j < 512; ++j)
    {
        const double t = static_cast<double> (j) * beat;
        if (t > totalSeconds + 1.0e-9)
            break;
        const float x = gridX + static_cast<float> (t / stepSeconds) * colW;
        beatX.push_back (x);
        // in pieces of 6 px (solid) or 3 of every 6 px (dashed), leaving out the pieces over a lane's "not used" text
        for (float yy = plot.getY(); yy < plot.getBottom(); yy += 6.0f)
        {
            const juce::Rectangle<float> piece (x, yy, 1.0f, std::min (picture.followTempo ? 6.0f : 3.0f, plot.getBottom() - yy));
            bool hidden = false;
            for (const auto& q : quiet)
                hidden = hidden || q.intersects (piece);
            if (! hidden)
                rects.push_back ({ piece, beatColour });
        }
        if (x - lastLabel >= 44.0f && x + 50.0f <= bounds.getRight() - noteW - 6.0f)
        {
            addText ("beat " + juce::String (j + 1), { x + 3.0f, 0.0f, 50.0f, kTopRow }, grey);
            lastLabel = x;
        }
    }

    if (hasRelease)
    {
        rects.push_back ({ juce::Rectangle<float> (rx, plot.getY(), 1.5f, plot.getHeight()), colour (Tok::TextPrimary) });
        addText ("key released", { rx + 4.0f, plot.getBottom(), 90.0f, kBottomRow }, colour (Tok::TextPrimary));
    }

    // seconds along the bottom
    const double every = totalSeconds <= 2.6 ? 0.5 : (totalSeconds <= 6.0 ? 1.0 : 2.0);
    addText ("seconds", { 0.0f, plot.getBottom(), kGutter - 6.0f, kBottomRow }, grey);
    for (int j = 1; static_cast<double> (j) * every <= totalSeconds + 1.0e-9; ++j)
    {
        const double t = static_cast<double> (j) * every;
        const float x = gridX + static_cast<float> (t / stepSeconds) * colW;
        if (std::fabs (x - rx) < 70.0f && x > rx)
            continue; // keep "key released" readable
        addText (juce::String (t, 1) + " s", { x - 40.0f, plot.getBottom(), 40.0f, kBottomRow }, grey, false, juce::Justification::centredRight);
    }

    // the tempo the beats use
    if (picture.tempoNote.isNotEmpty())
        addText (picture.tempoNote, { bounds.getRight() - noteW - 6.0f, 0.0f, noteW, kTopRow }, grey, false, juce::Justification::centredRight);

    summary = buildSummary();
    setDescription (summary);
    repaint();
}

void TableTimelineView::layoutOsc (int n, juce::Rectangle<float> lane)
{
    const auto* m = picture.model;
    const auto accent = vs::ui::accentFor (partIndex);
    const auto grey = colour (Tok::TextSecondary);
    const auto dim = colour (Tok::TextDisabled);
    const bool waveUsed = picture.laneUsed[static_cast<std::size_t> (n)];
    const bool pulseUsed = picture.laneUsed[static_cast<std::size_t> (3 + n)];
    const juce::String name = "Osc " + juce::String (n + 1);
    if (! waveUsed && ! pulseUsed)
    {
        addText (name, { 6.0f, lane.getY(), kGutter - 8.0f, lane.getHeight() }, grey, true);
        addQuietText ("not used by the table: follows the Oscillators page", lane);
        return;
    }
    addText (name, { 6.0f, lane.getY() + 2.0f, kGutter - 8.0f, 14.0f }, colour (Tok::TextPrimary), true);
    addText (waveUsed ? "pitch" : "width", { 6.0f, lane.getY() + 16.0f, kGutter - 8.0f, 14.0f }, grey);

    // the pulse width gets its own strip at the bottom of the lane when the pulse lane writes
    constexpr float kWidthStrip = 24.0f;
    auto area = lane;
    juce::Rectangle<float> widthStrip;
    if (pulseUsed && waveUsed && lane.getHeight() > 3.0f * kWidthStrip)
    {
        widthStrip = area.removeFromBottom (kWidthStrip);
        rects.push_back ({ juce::Rectangle<float> (widthStrip.getX(), widthStrip.getY(), widthStrip.getWidth(), 1.0f), colour (Tok::BgPanel) });
        addText ("width", { 6.0f, widthStrip.getY() + 2.0f, kGutter - 8.0f, 14.0f }, grey);
    }
    else if (pulseUsed && waveUsed)
        widthStrip = area;
    else if (pulseUsed)
    {
        // the wave lane is unused: the oscillator plays the Oscillators page's pitch and wave; the lane shows only the width
        widthStrip = area.withTrimmedTop (14.0f);
        area = {};
        addText ("pitch and wave: the Oscillators page's", { lane.getX() + 4.0f, lane.getY() + 1.0f, 260.0f, 12.0f }, colour (Tok::TextDisabled));
    }

    const auto inner = area.reduced (0.0f, 4.0f).withTrimmedTop (12.0f); // room for the wave names
    // the pitch range of the blocks (the unrounded pitch: a vibrato table moves by fractions of a semitone)
    int lo = 1 << 20, hi = -(1 << 20);
    for (int k = 0; k < columns; ++k)
    {
        const auto& c = m->column (k);
        if (! hasWave (c.regs.ctrl[n]))
            continue;
        lo = std::min (lo, static_cast<int> (std::floor (static_cast<double> (c.semitones[n]))));
        hi = std::max (hi, static_cast<int> (std::ceil (static_cast<double> (c.semitones[n]))));
    }
    if (lo <= hi && waveUsed && ! area.isEmpty())
    {
        if (hi - lo < 6)
        {
            const int mid = (hi + lo) / 2;
            lo = mid - 3;
            hi = lo + 6;
        }
        const float labelRoom = 11.0f;
        const float avail = inner.getHeight() - labelRoom;
        const float blockH = std::clamp (avail / static_cast<float> (hi - lo + 2), 3.0f, 6.0f);
        const auto yOf = [&] (double note) {
            return inner.getBottom() - blockH - static_cast<float> ((note - lo) / static_cast<double> (hi - lo)) * (avail - blockH);
        };
        const float gap = colW >= 4.0f ? 1.0f : 0.0f;
        int lastPitch = 1 << 20, labels = 0, waveLabels = 0;
        float lastWaveEnd = -1.0e9f;
        // the same pitch is named again only a good way further on (a repeating arpeggio is named once per cycle or so)
        std::array<float, 64> lastNamed {};
        lastNamed.fill (-1.0e9f);
        const auto namedSlot = [&] (int p) -> float& { return lastNamed[static_cast<std::size_t> (std::clamp (p - lo + 1, 0, 63))]; };
        int lastWave = -1;
        for (int k = 0; k < columns; ++k)
        {
            const auto& c = m->column (k);
            const std::uint8_t ctrl = c.regs.ctrl[n];
            if (! hasWave (ctrl))
                continue;
            const double exact = static_cast<double> (c.semitones[n]);
            const double note = std::floor (exact + 0.5); // the labels are rounded, the blocks are not
            const float x = columnX (k);
            const float by = yOf (exact);
            const bool gate = (ctrl & prg::bitGate) != 0;
            rects.push_back ({ juce::Rectangle<float> (x + gap, by, std::max (1.0f, colW - gap), blockH), gate ? accent : dim });
            const int shown = shownPitch (c, n);
            if (shown != lastPitch && labels < kMaxPitchLabels && x - namedSlot (static_cast<int> (note)) >= 120.0f)
            {
                const auto label = c.absolutePitch[n] ? noteName (shown) : relativeText (shown);
                const float w = vs::ui::PreparedText::widthOf (label, fonts.small) + 3.0f;
                if (placeIfFree ({ x, by - labelRoom, w, labelRoom }))
                {
                    addText (label, { x, by - labelRoom, w, labelRoom }, gate ? grey : dim);
                    namedSlot (static_cast<int> (note)) = x;
                    ++labels;
                }
            }
            lastPitch = shown;
            const int wave = ctrl & 0xfe;
            if (wave != lastWave && waveLabels < kMaxWaveLabels)
            {
                // a wave change is named at its step (or a few pixels after it); a name that cannot sit there is left out
                const auto label = waveName (ctrl);
                const float w = vs::ui::PreparedText::widthOf (label, fonts.small) + 6.0f;
                const float lx = std::max (x, lastWaveEnd);
                if (lx <= x + 4.0f && lx + w <= static_cast<float> (getWidth()) - 4.0f)
                {
                    addText (label, { lx, lane.getY() + 1.0f, w, 12.0f }, grey);
                    lastWaveEnd = lx + w;
                    ++waveLabels;
                }
            }
            lastWave = wave;
        }
    }

    if (pulseUsed)
    {
        const auto pwColour = colour (Tok::TextPrimary).withAlpha (0.7f);
        const auto strip = widthStrip.reduced (0.0f, 4.0f);
        float prevY = 0.0f;
        for (int k = 0; k < columns; ++k)
        {
            const double pw = std::clamp (m->column (k).regs.pw[n], 0.0, 4095.0);
            const float py = strip.getBottom() - 1.5f - static_cast<float> (pw / 4095.0) * (strip.getHeight() - 1.5f);
            const float x = columnX (k);
            rects.push_back ({ juce::Rectangle<float> (x, py, colW, 1.5f), pwColour });
            if (k > 0 && std::fabs (py - prevY) > 1.0f)
                rects.push_back ({ juce::Rectangle<float> (x, std::min (py, prevY), 1.0f, std::fabs (py - prevY)), pwColour });
            prevY = py;
        }
    }
}

void TableTimelineView::addQuietText (const juce::String& text, juce::Rectangle<float> lane)
{
    const float w = vs::ui::PreparedText::widthOf (text, fonts.small) + 8.0f;
    const juce::Rectangle<float> box (lane.getX() + 2.0f, lane.getY() + 1.0f, std::min (w, lane.getWidth() - 4.0f), lane.getHeight() - 2.0f);
    quiet.push_back (box);
    addText (text, box.withTrimmedLeft (4.0f), colour (Tok::TextDisabled));
}

bool TableTimelineView::placeIfFree (juce::Rectangle<float> r)
{
    for (const auto& p : placed)
        if (p.intersects (r))
            return false;
    placed.push_back (r);
    return true;
}

void TableTimelineView::layoutFilter (juce::Rectangle<float> lane)
{
    const auto* m = picture.model;
    const auto grey = colour (Tok::TextSecondary);
    if (! picture.laneUsed[prg::Filter])
    {
        addText ("Filter", { 6.0f, lane.getY(), kGutter - 8.0f, lane.getHeight() }, grey, true);
        addQuietText ("not used by the table: follows the Filter + Chip page", lane);
        return;
    }
    addText ("Filter", { 6.0f, lane.getY() + 2.0f, kGutter - 8.0f, 14.0f }, colour (Tok::TextPrimary), true);
    addText ("cutoff", { 6.0f, lane.getY() + 16.0f, kGutter - 8.0f, 14.0f }, grey);
    const auto inner = lane.reduced (0.0f, 4.0f).withTrimmedTop (12.0f);
    const auto accent = vs::ui::accentFor (partIndex);
    float prevY = 0.0f, lastLabelX = -1.0e9f;
    int lastRes = -1, lastMode = -1, labels = 0;
    for (int k = 0; k < columns; ++k)
    {
        const auto& r = m->column (k).regs;
        const double fc = std::clamp (r.cutoff, 0.0, 2047.0);
        const float cy = inner.getBottom() - 2.0f - static_cast<float> (fc / 2047.0) * (inner.getHeight() - 4.0f);
        const float x = columnX (k);
        rects.push_back ({ juce::Rectangle<float> (x, cy, colW, 2.0f), accent });
        if (k > 0 && std::fabs (cy - prevY) > 1.0f)
            rects.push_back ({ juce::Rectangle<float> (x, std::min (cy, prevY), 1.0f, std::fabs (cy - prevY) + 2.0f), accent });
        prevY = cy;
        const int res = r.resRoute >> 4, mode = (r.modeVol >> 4) & 7;
        if ((res != lastRes || mode != lastMode) && labels < kMaxFilterLabels && x - lastLabelX >= 90.0f)
        {
            addText (modeName (mode) + ", res " + juce::String (res), { x + 2.0f, lane.getY() + 1.0f, 110.0f, 12.0f }, grey);
            lastLabelX = x;
            ++labels;
        }
        lastRes = res;
        lastMode = mode;
    }

    // a scale in Hz (the cutoff at resonance 0 for the part's model and variation, as the cutoff's own text): the first value,
    // the lowest and the highest, each at the first step that has it
    int first = 0, lowest = 0, highest = 0;
    for (int k = 1; k < columns; ++k)
    {
        const double v = m->column (k).regs.cutoff;
        if (v < m->column (lowest).regs.cutoff)
            lowest = k;
        if (v > m->column (highest).regs.cutoff)
            highest = k;
    }
    for (const int k : { first, highest, lowest })
    {
        const double fc = std::clamp (m->column (k).regs.cutoff, 0.0, 2047.0);
        const auto label = hzText (vs::bside::chip::Filter::cutoffCurveHz (picture.chipModel == 0 ? vs::bside::chip::Model::A : vs::bside::chip::Model::B,
                                                                          fc, std::clamp (picture.variation, 0.0, 1.0)));
        const float cy = inner.getBottom() - 2.0f - static_cast<float> (fc / 2047.0) * (inner.getHeight() - 4.0f);
        const float w = vs::ui::PreparedText::widthOf (label, fonts.small) + 4.0f;
        const juce::Rectangle<float> r (std::min (columnX (k) + 2.0f, plot.getRight() - w), std::max (cy - 13.0f, inner.getY()), w, 12.0f);
        if (placeIfFree (r))
            addText (label, r, grey);
    }
}

juce::String TableTimelineView::buildSummary() const
{
    const auto* m = picture.model;
    juce::StringArray parts;
    const int held = std::min (columns, static_cast<int> (m->noteOffTick()));
    for (int n = 0; n < 3; ++n)
    {
        if (! picture.laneUsed[static_cast<std::size_t> (n)])
        {
            if (picture.laneUsed[static_cast<std::size_t> (3 + n)])
                parts.add ("Osc " + juce::String (n + 1) + ": pulse width set by the table");
            continue;
        }
        // the pitch of each held step that sounds, and the shortest repeat of that sequence
        std::array<int, model::TableTimelineModel::kMaxTicks> seq {};
        std::array<bool, model::TableTimelineModel::kMaxTicks> abs {};
        int count = 0;
        for (int k = 0; k < held; ++k)
        {
            const auto& c = m->column (k);
            if (! hasWave (c.regs.ctrl[n]))
                continue;
            seq[static_cast<std::size_t> (count)] = shownPitch (c, n);
            abs[static_cast<std::size_t> (count)] = c.absolutePitch[n];
            ++count;
        }
        if (count == 0)
        {
            parts.add ("Osc " + juce::String (n + 1) + ": silent while held");
            continue;
        }
        // changes only: +0 +5 +9 +0 +5 +9 ...
        std::array<int, model::TableTimelineModel::kMaxTicks> changes {};
        std::array<bool, model::TableTimelineModel::kMaxTicks> changesAbs {};
        int nc = 0;
        for (int i = 0; i < count; ++i)
            if (i == 0 || seq[static_cast<std::size_t> (i)] != seq[static_cast<std::size_t> (i - 1)]
                || abs[static_cast<std::size_t> (i)] != abs[static_cast<std::size_t> (i - 1)])
            {
                changes[static_cast<std::size_t> (nc)] = seq[static_cast<std::size_t> (i)];
                changesAbs[static_cast<std::size_t> (nc)] = abs[static_cast<std::size_t> (i)];
                ++nc;
            }
        int period = nc;
        for (int p = 1; p <= nc / 2; ++p)
        {
            bool ok = true;
            for (int i = p; i < nc && ok; ++i)
                ok = changes[static_cast<std::size_t> (i)] == changes[static_cast<std::size_t> (i - p)];
            if (ok)
            {
                period = p;
                break;
            }
        }
        const bool repeating = period < nc && nc >= 2 * period;
        juce::String s = "Osc " + juce::String (n + 1) + ":";
        const int shown = std::min (repeating ? period : nc, 8);
        for (int i = 0; i < shown; ++i)
            s << " " << (changesAbs[static_cast<std::size_t> (i)] ? noteName (changes[static_cast<std::size_t> (i)]) : relativeText (changes[static_cast<std::size_t> (i)]));
        if (repeating)
            s << " repeating";
        else if (nc > shown)
            s << " ...";
        parts.add (s);
    }
    if (picture.laneUsed[prg::Filter])
        parts.add ("Filter: cutoff set by the table");
    if (parts.isEmpty())
        parts.add ("the table plays the controls' own values");
    juce::String out = parts.joinIntoString ("; ");
    if (static_cast<int> (m->noteOffTick()) < columns)
        out << "; released at step " << juce::String (static_cast<int> (m->noteOffTick()));
    if (picture.followTempo) // 9.9.8: the steps follow the tempo but start with each note, not on the song's beat grid
        out << "; the steps follow the tempo and start with the note, so a note played on the beat lines them up with the beats";
    return out;
}

void TableTimelineView::paint (juce::Graphics& g)
{
    for (const auto& r : rects)
    {
        g.setColour (r.c);
        g.fillRect (r.r);
    }
    for (std::size_t i = 0; i < texts.size(); ++i)
    {
        g.setColour (textColours[i]);
        texts[i].draw (g);
    }
}
} // namespace bs::ui
