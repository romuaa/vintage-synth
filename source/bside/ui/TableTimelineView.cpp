#include "bside/ui/TableTimelineView.h"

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
    placed.clear();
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
    for (int j = 0; j < 512; ++j)
    {
        const double t = static_cast<double> (j) * beat;
        if (t > totalSeconds + 1.0e-9)
            break;
        const float x = gridX + static_cast<float> (t / stepSeconds) * colW;
        beatX.push_back (x);
        if (picture.followTempo)
            rects.push_back ({ juce::Rectangle<float> (x, plot.getY(), 1.0f, plot.getHeight()), beatColour });
        else
            for (float yy = plot.getY(); yy < plot.getBottom(); yy += 6.0f)
                rects.push_back ({ juce::Rectangle<float> (x, yy, 1.0f, std::min (3.0f, plot.getBottom() - yy)), beatColour });
        if (x - lastLabel >= 44.0f && x + 50.0f <= bounds.getRight() - 200.0f)
        {
            addText ("beat " + juce::String (j + 1), { x + 3.0f, 0.0f, 50.0f, kTopRow }, grey);
            lastLabel = x;
        }
    }

    // the key release
    const float rx = columnX (static_cast<int> (m->noteOffTick()));
    if (static_cast<int> (m->noteOffTick()) < columns)
    {
        rects.push_back ({ juce::Rectangle<float> (rx, plot.getY(), 1.5f, plot.getHeight()), colour (Tok::TextPrimary) });
        addText ("key released", { rx + 4.0f, plot.getBottom(), 90.0f, kBottomRow }, colour (Tok::TextPrimary));
    }

    // seconds along the bottom
    const double every = totalSeconds <= 2.6 ? 0.5 : (totalSeconds <= 6.0 ? 1.0 : 2.0);
    addText ("steps", { 0.0f, plot.getBottom(), kGutter - 6.0f, kBottomRow }, grey);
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
        addText (picture.tempoNote, { bounds.getRight() - 200.0f, 0.0f, 194.0f, kTopRow }, grey, false, juce::Justification::centredRight);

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
        addText ("not used by the table: follows the Oscillators page", lane.reduced (6.0f, 0.0f), dim);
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
    else if (pulseUsed)
        widthStrip = area;

    const auto inner = area.reduced (0.0f, 4.0f).withTrimmedTop (12.0f); // room for the wave names
    // the pitch range of the blocks
    int lo = 1 << 20, hi = -(1 << 20);
    for (int k = 0; k < columns; ++k)
    {
        const auto& c = m->column (k);
        if (! hasWave (c.regs.ctrl[n]))
            continue;
        const int p = static_cast<int> (std::floor (static_cast<double> (c.semitones[n]) + 0.5));
        lo = std::min (lo, p);
        hi = std::max (hi, p);
    }
    if (lo <= hi && (waveUsed || ! pulseUsed || ! widthStrip.isEmpty()))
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
            const double note = std::floor (static_cast<double> (c.semitones[n]) + 0.5);
            const float x = columnX (k);
            const float by = yOf (note);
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
                // a wave change is always named: next to the previous name when the change comes sooner than its width
                const auto label = waveName (ctrl);
                const float w = vs::ui::PreparedText::widthOf (label, fonts.small) + 6.0f;
                const float lx = std::max (x, lastWaveEnd);
                if (lx + w <= static_cast<float> (getWidth()) - 4.0f)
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
        addText ("not used by the table: follows the Filter + Chip page", lane.reduced (6.0f, 0.0f), colour (Tok::TextDisabled));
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
