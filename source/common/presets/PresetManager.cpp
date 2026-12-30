#include "common/presets/PresetManager.h"

#include "common/presets/PresetFiles.h"
#include "common/presets/StrictJson.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace vs::presets
{
namespace
{
constexpr const char* kInfoType = "Preset";

juce::String errorFor (const juce::File& f, const juce::String& what) { return what + " (" + f.getFileName() + ")"; }

/** Whether a save onto `file` writes the file of the user bank shown (`shown`; juce::File() when none is): the same
    path, or the same existing file reached through links or another spelling. */
bool isShownBankFile (const juce::File& file, const juce::File& shown)
{
    return shown != juce::File() && (file == shown || isSameFilePath (file, shown));
}

bool sameBits (float a, float b) noexcept { return std::memcmp (&a, &b, sizeof (float)) == 0; }

/** A session flag written as "1"/"0" (or "true"/"false"); anything else is `fallback`. */
bool parseFlag (const juce::var& v, bool fallback)
{
    if (v.isBool())
        return static_cast<bool> (v);
    const auto s = v.toString();
    if (s == "1" || s == "true")
        return true;
    if (s == "0" || s == "false")
        return false;
    return fallback;
}

/** One parameter change gesture for the scope. `end()` is the normal end, called where the plain call was,
    so an exception from `endChangeGesture` itself propagates as before. If the scope is left without it (the
    write between begin and end threw), the destructor ends the gesture so the host never sees a begin without
    an end. The catch-all is the one allowed here: an exception is already propagating then, a second one
    from a gesture listener must not reach `std::terminate`, and nothing is hidden (the first still propagates).
    Not copyable or movable. */
class GestureScope
{
public:
    explicit GestureScope (juce::AudioProcessorParameter& param) : p (param) { p.beginChangeGesture(); }
    GestureScope (const GestureScope&) = delete;
    GestureScope& operator= (const GestureScope&) = delete;
    GestureScope (GestureScope&&) = delete;
    GestureScope& operator= (GestureScope&&) = delete;
    ~GestureScope() noexcept
    {
        if (done)
            return;
        try
        {
            p.endChangeGesture();
        }
        catch (...)
        {
        }
    }
    void end()
    {
        done = true;
        p.endChangeGesture();
    }

private:
    juce::AudioProcessorParameter& p;
    bool done = false;
};

/** Counts a write in progress (PresetManager::applying) for the scope; declared before the ApplyGate hold so
    that it ends after it, as the explicit calls did. Not copyable or movable. */
class ApplyingScope
{
public:
    explicit ApplyingScope (std::atomic<int>& c) noexcept : counter (c) { counter.fetch_add (1, std::memory_order_acq_rel); }
    ~ApplyingScope() noexcept { counter.fetch_sub (1, std::memory_order_acq_rel); }
    ApplyingScope (const ApplyingScope&) = delete;
    ApplyingScope& operator= (const ApplyingScope&) = delete;
    ApplyingScope (ApplyingScope&&) = delete;
    ApplyingScope& operator= (ApplyingScope&&) = delete;

private:
    std::atomic<int>& counter;
};
} // namespace

Locations Locations::userDefault (const juce::String& product)
{
    Locations l;
    l.root = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Exitium").getChildFile (product);
    return l;
}

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state, Schema s, Bank factoryBank, ApplyGate& g, Locations loc,
                              std::unique_ptr<TableSink> tableSink)
    : apvts (state), schema (std::move (s)), factory (std::move (factoryBank)), gate (g), locations (std::move (loc)),
      sink (std::move (tableSink))
{
    if (schema.instrument().hasTables())
    {
        tables.assign (static_cast<size_t> (schema.numTones()), {});
        tableErrors.assign (static_cast<size_t> (schema.numTones()), {});
    }
    numTableGenerations = std::max (0, schema.numTones());
    tableGenerations = std::make_unique<std::atomic<std::uint32_t>[]> (static_cast<size_t> (numTableGenerations));
    for (int t = 0; t < numTableGenerations; ++t)
        tableGenerations[static_cast<size_t> (t)].store (0, std::memory_order_relaxed);
    jassert (schema.isValid());
    jassert (static_cast<int> (factory.programs.size()) == schema.bankSize());

    const auto n = static_cast<size_t> (schema.numParams());
    params.assign (n, nullptr);
    raw.assign (n, nullptr);
    lastNormalised = std::make_unique<std::atomic<float>[]> (n);
    int maxProcessorIndex = 0;
    for (int i = 0; i < schema.numParams(); ++i)
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (schema.spec (i).id));
        jassert (p != nullptr);
        params[static_cast<size_t> (i)] = p;
        raw[static_cast<size_t> (i)] = apvts.getRawParameterValue (schema.spec (i).id);
        maxProcessorIndex = std::max (maxProcessorIndex, p->getParameterIndex());
    }
    processorIndexToSpec.assign (static_cast<size_t> (maxProcessorIndex) + 1u, -1);
    for (int i = 0; i < schema.numParams(); ++i)
        processorIndexToSpec[static_cast<size_t> (params[static_cast<size_t> (i)]->getParameterIndex())] = i;
    resyncLastValues();
    for (auto* p : params)
        p->addListener (this);

    bank = factory;
    current = bank.programs[0].meta;
    // JUCE timers may be started from any thread (a host can construct plugins off the message
    // thread); the callback always runs on the message thread.
    startTimer (kPollMs);
}

PresetManager::~PresetManager()
{
    stopTimer();
    for (auto* p : params)
        p->removeListener (this);
}

void PresetManager::setLocations (Locations l)
{
    const juce::ScopedLock sl (lock);
    locations = std::move (l);
}

Locations PresetManager::getLocations() const
{
    const juce::ScopedLock sl (lock);
    return locations;
}

// ---------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------
int PresetManager::currentIndex() const noexcept
{
    const int q = queuedProgram.load (std::memory_order_acquire);
    return q >= 0 ? q : index.load (std::memory_order_relaxed);
}

juce::String PresetManager::currentName() const { const juce::ScopedLock sl (lock); return current.name; }
juce::String PresetManager::currentCategory() const { const juce::ScopedLock sl (lock); return current.category; }
juce::String PresetManager::currentAuthor() const { const juce::ScopedLock sl (lock); return current.author; }
bool PresetManager::isFactoryBank() const { const juce::ScopedLock sl (lock); return status == BankStatus::Factory; }
BankStatus PresetManager::bankStatus() const { const juce::ScopedLock sl (lock); return status; }

juce::File PresetManager::bankFile() const
{
    const juce::ScopedLock sl (lock);
    return status == BankStatus::User ? userBankFile : juce::File();
}

juce::String PresetManager::gridBankName() const
{
    const juce::ScopedLock sl (lock);
    return bank.name; // the grid's bank: a session's pending or missing bank is not loaded, `bank` is the factory bank
}

juce::String PresetManager::bankName() const
{
    const juce::ScopedLock sl (lock);
    return status == BankStatus::Pending || status == BankStatus::Missing ? bankDisplayName : bank.name;
}

juce::String PresetManager::programName (int i) const
{
    if (i < 0 || i >= bankSize())
        return {};
    const juce::ScopedLock sl (lock);
    return bank.programs[static_cast<size_t> (i)].meta.name;
}

Meta PresetManager::slotMeta (int slot) const
{
    if (slot < 0 || slot >= bankSize())
        return { {}, {}, {} };
    const juce::ScopedLock sl (lock);
    return bank.programs[static_cast<size_t> (slot)].meta;
}

std::uint32_t PresetManager::bankGeneration() const
{
    const juce::ScopedLock sl (lock);
    return generation;
}

float PresetManager::slotValue (int slot, int paramIndex) const
{
    if (slot < 0 || slot >= bankSize() || paramIndex < 0 || paramIndex >= schema.numParams())
        return std::numeric_limits<float>::quiet_NaN();
    const juce::ScopedLock sl (lock);
    return bank.programs[static_cast<size_t> (slot)].values[static_cast<size_t> (paramIndex)];
}

void PresetManager::setCurrent (int i, const Meta& meta, bool nowModified, bool nowDetached)
{
    {
        const juce::ScopedLock sl (lock);
        index.store (nowDetached ? 0 : std::clamp (i, 0, bankSize() - 1), std::memory_order_relaxed);
        detached.store (nowDetached, std::memory_order_relaxed);
        current = meta;
    }
    modified.store (nowModified, std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------------------------
// Applying
// ---------------------------------------------------------------------------------------------
void PresetManager::resyncLastValues()
{
    for (size_t i = 0; i < params.size(); ++i)
        lastNormalised[i].store (params[i]->getValue(), std::memory_order_relaxed);
}

void PresetManager::parameterValueChanged (int parameterIndex, float newValue)
{
    // Any thread (the audio thread when a host automates): atomics only.
    if (parameterIndex < 0 || static_cast<size_t> (parameterIndex) >= processorIndexToSpec.size())
        return;
    const int i = processorIndexToSpec[static_cast<size_t> (parameterIndex)];
    if (i < 0)
        return;
    const float previous = lastNormalised[static_cast<size_t> (i)].exchange (newValue, std::memory_order_relaxed);
    if (applying.load (std::memory_order_acquire) > 0 || schema.isExcluded (i))
        return;
    if (previous < newValue || previous > newValue)
        modified.store (true, std::memory_order_relaxed);
}

bool PresetManager::applyIndices (const std::vector<int>& indices, const std::vector<float>& values,
                                  std::vector<TableUpdate>* tableUpdates)
{
    jassert (onMessageThread());
    // Under the writer lock: 1. hold the audio thread's parameter values  2. have it release every
    // note (it acknowledges at the start of its next block, or we give up when no audio runs)
    // 3. write all the parameters, then let the audio thread read them at once. See ApplyGate.h.
    const juce::ScopedLock w (writer);
    const ApplyingScope scope (applying); // ends after the hold, as before
    const ApplyGate::ScopedHold hold (gate); // ends the hold also if something below throws
    lastAcknowledged.store (gate.requestReleaseAndWait(), std::memory_order_relaxed);
    const std::uint32_t serial = replacements;
    bool stopped = false;
    for (const int i : indices)
    {
        auto* p = params[static_cast<size_t> (i)];
        const float target = values[static_cast<size_t> (i)];
        // Written unless the parameter holds exactly this value already (no needless host event;
        // never "close enough": a loaded program is the file's values, as far as the host's
        // normalised representation can carry them).
        if (sameBits (raw[static_cast<size_t> (i)]->load (std::memory_order_relaxed), target))
            continue;
        // R35: a listener may replace the whole sound from inside either report of this write, the gesture's begin
        // or the value (same thread, `writer` is re-entrant). That replacement is the later action, so the serial is
        // read after the gesture begins (the value is not written then) and after the write: nothing more is written.
        GestureScope gesture (*p);
        if (replacements == serial) // not replaced from the gesture's own report
            p->setValueNotifyingHost (p->convertTo0to1 (target));
        gesture.end();
        if (replacements != serial)
        {
            stopped = true;
            break;
        }
    }
    if (tableUpdates != nullptr && ! stopped)
        commitTables (*tableUpdates); // same hold: a block reads the parameters and the tables as one set
    resyncLastValues();
    return ! stopped;
}

void PresetManager::withParametersHeld (const std::function<void()>& restore)
{
    const juce::ScopedLock w (writer);
    // The sound is replaced: a save under way must not claim it (see restores). The shell holds `writer` across
    // this and restoreSessionInfo, and both advance the counter: a caller may restore either step alone.
    restores.fetch_add (1, std::memory_order_acq_rel);
    epoch.fetch_add (1, std::memory_order_acq_rel);
    ++replacements; // R35: an apply this restore is nested in stops
    const ApplyingScope scope (applying);
    const ApplyGate::ScopedHold hold (gate);
    restore();
    resyncLastValues();
}

juce::String PresetManager::partLabel (int tone) const
{
    auto key = schema.toneKey (tone);
    return key.isEmpty() ? juce::String ("Table") : key.substring (0, 1).toUpperCase() + key.substring (1) + " table";
}

PresetManager::TableUpdate PresetManager::prepareTable (int tone, const std::vector<std::string>& lines, const juce::String& context) const
{
    TableUpdate u;
    u.tone = tone;
    const auto& inst = schema.instrument();
    const auto fail = [&] (const juce::String& why)
    {
        u.lines.clear();
        u.prepared.reset();
        u.error = context.isNotEmpty() ? context + ": " + why : why;
        return u;
    };
    if (auto e = validateTableLines (inst, lines); e.isNotEmpty())
        return fail (e);
    if (sink != nullptr && ! lines.empty()) // no table: the sink's ready-made empty one is published
    {
        // Before any hold: this may allocate and may fail, and then the table is rejected as a whole, so the
        // saved state and the audio side cannot disagree.
        try
        {
            u.prepared = sink->prepareTable (tone, lines);
        }
        catch (...)
        {
            u.prepared.reset();
        }
        if (u.prepared == nullptr)
            return fail ("The table could not be prepared for playing.");
    }
    u.lines = lines; // verbatim
    return u;
}

bool PresetManager::sameTable (const std::vector<std::string>& a, const std::vector<std::string>& b) const
{
    if (a == b)
        return true;
    const auto& canonicalise = schema.instrument().canonicaliseTable;
    if (! canonicalise || a.empty() || b.empty())
        return false;
    try
    {
        const auto ca = canonicalise (a), cb = canonicalise (b);
        return ! ca.empty() && ca == cb;
    }
    catch (...)
    {
        return false;
    }
}

bool PresetManager::soundDiffersFrom (const Program& stored) const
{
    // R36. Caller holds `writer`, not `lock`. Tables first: when either side's table did not check out, the two
    // cannot be compared and nothing is marked, whatever the parameters say.
    std::vector<std::vector<std::string>> held;
    if (hasTables())
    {
        {
            const juce::ScopedLock sl (lock);
            for (const auto& e : tableErrors)
                if (e.isNotEmpty())
                    return false; // a restored table was rejected
            held = tables;
        }
        for (int t = 0; t < schema.numTones(); ++t)
            if (static_cast<size_t> (t) < stored.data.size() && validateTableLines (schema.instrument(), stored.data[static_cast<size_t> (t)]).isNotEmpty())
                return false; // the slot's table does not check out
    }
    if (stored.values.size() != static_cast<size_t> (schema.numParams()))
        return false;
    for (int i = 0; i < schema.numParams(); ++i)
    {
        if (schema.isExcluded (i)) // not stored in a program
            continue;
        const auto& s = schema.spec (i);
        const double bound = std::ldexp (1.0, -16) * std::max (std::abs (static_cast<double> (s.lo)), std::abs (static_cast<double> (s.hi)));
        const double now = static_cast<double> (raw[static_cast<size_t> (i)]->load (std::memory_order_relaxed));
        if (std::abs (now - static_cast<double> (stored.values[static_cast<size_t> (i)])) > bound)
            return true;
    }
    for (int t = 0; t < static_cast<int> (held.size()); ++t)
        if (! sameTable (held[static_cast<size_t> (t)], static_cast<size_t> (t) < stored.data.size() ? stored.data[static_cast<size_t> (t)] : std::vector<std::string>()))
            return true; // canonical form: a reformatted table is the same table
    return false;
}

void PresetManager::notifyNonParameterState()
{
    if (onMessageThread())
        apvts.processor.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
}

void PresetManager::commitTables (std::vector<TableUpdate>& updates) noexcept
{
    for (auto& u : updates)
    {
        if (u.tone < 0 || u.tone >= static_cast<int> (tables.size()))
            continue;
        {
            const juce::ScopedLock sl (lock);
            tables[static_cast<size_t> (u.tone)].swap (u.lines); // no allocation: the old text ends up in `u`
            std::swap (tableErrors[static_cast<size_t> (u.tone)], u.error);
            // Replaced (also by the same lines): the editor's draft logic, 9.9.6. Wraps after 2^32 replacements; readers only compare for change.
            if (u.tone < numTableGenerations)
                tableGenerations[static_cast<size_t> (u.tone)].fetch_add (1, std::memory_order_acq_rel);
        }
        if (sink != nullptr) // the table was prepared before the hold; publishing copies into a free buffer
            sink->publishTable (u.tone, u.prepared != nullptr ? *u.prepared : sink->emptyTable (u.tone));
    }
}

std::vector<std::string> PresetManager::currentTable (int part) const
{
    const juce::ScopedLock sl (lock);
    return part >= 0 && part < static_cast<int> (tables.size()) ? tables[static_cast<size_t> (part)] : std::vector<std::string>();
}

std::vector<std::string> PresetManager::currentTable (int part, std::uint32_t& tableGen) const
{
    const juce::ScopedLock sl (lock); // commitTables bumps the generation under this lock: lines and number match
    tableGen = tableGeneration (part);
    return part >= 0 && part < static_cast<int> (tables.size()) ? tables[static_cast<size_t> (part)] : std::vector<std::string>();
}

std::uint32_t PresetManager::tableGeneration (int part) const noexcept
{
    return part >= 0 && part < numTableGenerations ? tableGenerations[static_cast<size_t> (part)].load (std::memory_order_acquire) : 0u;
}

bool PresetManager::slotHasTable (int slot, int tone) const
{
    if (! hasTables() || slot < 0 || slot >= bankSize() || tone < 0 || tone >= schema.numTones())
        return false;
    const juce::ScopedLock sl (lock);
    const auto& data = bank.programs[static_cast<size_t> (slot)].data;
    return static_cast<size_t> (tone) < data.size() && ! data[static_cast<size_t> (tone)].empty();
}

juce::String PresetManager::tableError (int part) const
{
    const juce::ScopedLock sl (lock);
    return part >= 0 && part < static_cast<int> (tableErrors.size()) ? tableErrors[static_cast<size_t> (part)] : juce::String();
}

juce::String PresetManager::setTable (int part, const std::vector<std::string>& lines)
{
    jassert (onMessageThread());
    if (! hasTables())
        return "This instrument has no tables.";
    if (part < 0 || part >= schema.numTones())
        return "No such part.";
    auto u = prepareTable (part, lines, partLabel (part));
    if (u.error.isNotEmpty())
        return u.error;
    bool textChanged = false, contentChanged = false;
    {
        const juce::ScopedLock w (writer); // writers are serialised: nobody else changes the tables while we compare
        std::vector<std::string> old;
        {
            const juce::ScopedLock sl (lock);
            old = tables[static_cast<size_t> (part)];
        }
        textChanged = old != u.lines;
        contentChanged = ! sameTable (old, u.lines); // two parses, outside `lock` (host threads read names under it)
        std::vector<TableUpdate> updates;
        updates.push_back (std::move (u)); // allocated before the hold
        {
            const ApplyingScope scope (applying);
            const ApplyGate::ScopedHold hold (gate);
            commitTables (updates);
        }
        if (contentChanged)
            modified.store (true, std::memory_order_relaxed);
    }
    if (textChanged)
        notifyNonParameterState();
    broadcaster.sendSynchronousChangeMessage();
    return {};
}

void PresetManager::notifyHost()
{
    apvts.processor.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withProgramChanged (true).withNonParameterStateChanged (true));
}

void PresetManager::broadcastIfMessageThread()
{
    if (onMessageThread())
        broadcaster.sendSynchronousChangeMessage();
}

void PresetManager::applyProgram (const Program& program, int slot, bool markModified, bool tellHost)
{
    {
        // Parameters, tables and the program's name change together for anyone saving state meanwhile.
        const juce::ScopedLock w (writer);
        applyHeld (program, slot, markModified);
    }
    if (tellHost)
        notifyHost();
    broadcaster.sendSynchronousChangeMessage();
}

void PresetManager::applyHeld (const Program& program, int slot, bool markModified)
{
    jassert (static_cast<int> (program.values.size()) == schema.numParams());
    std::vector<int> indices = schema.globalParams();
    for (int t = 0; t < schema.numTones(); ++t)
        for (int k = 0; k < schema.toneSize(); ++k)
            indices.push_back (schema.toneParam (t, k));
    // Prepared under `writer` (R34: a slot's program is read there, see applyTaken). Never under `lock`, and no host
    // callback: setTable parses under `writer` too, and the audio thread never takes it.
    std::vector<TableUpdate> tableUpdates;
    if (hasTables())
        for (int t = 0; t < schema.numTones(); ++t)
            tableUpdates.push_back (prepareTable (t, static_cast<size_t> (t) < program.data.size() ? program.data[static_cast<size_t> (t)] : std::vector<std::string>(),
                                                  partLabel (t) + " of \"" + program.meta.name + "\""));
    // Advanced first, not last as in setBank and restoreSessionInfo: safe because this runs on the message thread
    // only (applyIndices has a debug-build assertion for it), which is where every reader of programEpoch() runs; a
    // save compares under `writer`.
    epoch.fetch_add (1, std::memory_order_acq_rel); // the program is replaced (programEpoch)
    ++replacements;                                 // R35: the whole sound is replaced; an apply this one is nested in stops
    if (applyIndices (indices, program.values, &tableUpdates)) // false: a nested replacement won; it linked its own
        setCurrent (slot, program.meta, markModified, slot < 0);
}

void PresetManager::applyTone (const Tone& tone, int part)
{
    jassert (part >= 0 && part < schema.numTones());
    jassert (static_cast<int> (tone.values.size()) == schema.toneSize());
    std::vector<int> indices;
    std::vector<float> values (static_cast<size_t> (schema.numParams()), 0.0f);
    for (int k = 0; k < schema.toneSize(); ++k)
    {
        const int i = schema.toneParam (part, k);
        indices.push_back (i);
        values[static_cast<size_t> (i)] = tone.values[static_cast<size_t> (k)];
    }
    std::vector<TableUpdate> tableUpdates;
    if (hasTables())
        tableUpdates.push_back (prepareTable (part, tone.data, partLabel (part) + " of \"" + tone.meta.name + "\""));
    bool tableChanged = false;
    {
        const juce::ScopedLock w (writer);
        if (hasTables())
        {
            const juce::ScopedLock sl (lock);
            tableChanged = tables[static_cast<size_t> (part)] != tableUpdates.front().lines;
        }
        if (applyIndices (indices, values, &tableUpdates)) // false: stopped by a nested whole replacement (R35)
            modified.store (true, std::memory_order_relaxed); // the sound no longer is the loaded program
    }
    if (tableChanged)
        notifyNonParameterState(); // a parameter change tells the host itself; a table is not a parameter
    broadcaster.sendSynchronousChangeMessage();
}

juce::String PresetManager::applyToneFromSlot (int slot, int sourceTone, int targetPart)
{
    if (slot < 0 || slot >= bankSize())
        return "No such slot.";
    if (sourceTone < 0 || sourceTone >= schema.numTones() || targetPart < 0 || targetPart >= schema.numTones())
        return "No such part.";
    Program p;
    {
        const juce::ScopedLock sl (lock);
        p = bank.programs[static_cast<size_t> (slot)];
    }
    applyTone (toneOf (schema, p, sourceTone), targetPart);
    return {};
}

bool PresetManager::selectProgram (int i)
{
    if (i < 0 || i >= bankSize())
        return false;
    // R32: the user's choice is later than a host request or a MIDI Program Change waiting for the poll. Dropped first,
    // before the apply: what is stored from now on (also while the program below is being applied) is newer than this
    // choice and stays for the next poll; dropping after the apply would lose it.
    dropPendingRequests();
    return applySlot (i, true);
}

bool PresetManager::applyTaken (const std::function<int()>& take, bool endsWait, bool tellHost)
{
    {
        // R34: the slot is taken, its program read and applied in one `writer` scope. A restore on another thread holds
        // `writer` for its whole change, so it lands before or after this.
        const juce::ScopedLock w (writer);
        Program p;
        int i = -1;
        {
            const juce::ScopedLock sl (lock);
            if (status == BankStatus::Pending && ! endsWait)
                return false; // nothing taken: it waits for a poll after the session's bank is looked up
            i = take();
            if (i < 0 || i >= bankSize())
                return false;
            if (status == BankStatus::Pending || status == BankStatus::Missing)
            {
                // Choosing a program of the bank that is shown (the factory bank) ends the wait for,
                // or the report of, the session's user bank.
                status = BankStatus::Factory;
                bank = factory;
                bankReference.clear();
                ++generation;
            }
            p = bank.programs[static_cast<size_t> (i)];
        }
        applyHeld (p, i, false);
    }
    if (tellHost)
        notifyHost();
    broadcaster.sendSynchronousChangeMessage();
    return true;
}

void PresetManager::initialise()
{
    dropPendingRequests(); // R32: first, as in selectProgram
    {
        // R34: the slot is decided in the same `writer` scope that applies, so a restore on another thread cannot
        // come between. A user bank keeps the slot (Save stores the blank program there); the factory bank has no
        // slot to store it in, so the program leaves it. A pending bank is a user bank that is not read yet. The slot
        // of the current sound, not a host request still queued (R31).
        const juce::ScopedLock w (writer);
        const bool inFactory = bankStatus() == BankStatus::Factory;
        applyHeld (makeInitProgram (schema), isDetached() || inFactory ? -1 : linkedIndex(), true);
    }
    notifyHost();
    broadcaster.sendSynchronousChangeMessage();
}

void PresetManager::requestProgram (int i)
{
    if (i < 0 || i >= bankSize())
        return;
    if (onMessageThread())
    {
        // The newest request wins: one queued earlier from another thread is dropped (first, as in selectProgram). A
        // pending MIDI Program Change is not: this is the host's action, not the user's (R32); the next poll applies it.
        dropQueuedRequest();
        applySlot (i, false); // the host asked: it knows already, and an edit of the same parameter must not be
                              // answered from inside its own call
    }
    else
    {
        queuedProgram.store (i, std::memory_order_release); // the only thing done off the message thread
    }
}

void PresetManager::pollRequests()
{
    jassert (onMessageThread());
    if (resolvePending.exchange (false, std::memory_order_acq_rel))
        resolvePendingBank();
    // Taken before it is applied, and applied without R32's drop: a request (or MIDI Program Change) stored while this
    // one is applied is newer and stays for the next poll; of two requests before a poll, the last one is taken.
    // R34: taken only while the session's bank is not pending (else left for the next poll, which looks it up first).
    // Each is first checked without a lock, so an idle tick takes none; a value stored just after the check waits one tick.
    if (queuedProgram.load (std::memory_order_acquire) >= 0)
        applyTaken ([this] { return queuedProgram.exchange (-1, std::memory_order_acq_rel); }, false, true);
    // MIDI Program Change: applied here, some time after the block that carried it (see ApplyGate.h).
    // Program Changes outside the bank (64..127) are taken and ignored; there is no Bank Select.
    if (gate.hasMidiProgram())
        applyTaken ([this] { return gate.takeMidiProgram(); }, false, true);
}

Program PresetManager::captureProgram() const
{
    const juce::ScopedLock w (writer); // a whole sound: never half a state restore (or half an apply)
    return captureHeld();
}

Program PresetManager::captureHeld() const
{
    Program p;
    p.values.resize (static_cast<size_t> (schema.numParams()));
    for (int i = 0; i < schema.numParams(); ++i)
        p.values[static_cast<size_t> (i)] = schema.sanitise (i, static_cast<double> (raw[static_cast<size_t> (i)]->load (std::memory_order_relaxed)));
    const juce::ScopedLock sl (lock);
    p.meta = current;
    if (hasTables())
        p.data = tables;
    return p;
}

Tone PresetManager::captureTone (int part) const
{
    return toneOf (schema, captureProgram(), part); // under `writer`: a tone file is wholly one sound
}

PresetManager::Captured PresetManager::captureForSave (std::optional<std::uint32_t> expectedEpoch) const
{
    if (beforeCaptureHook)
        beforeCaptureHook();
    // One `writer` scope: the counter and the sound are read together, so the sound is wholly one state (a restore
    // writes the parameters and advances the counter under `writer`) and the counter is the one that state followed.
    // The epoch is compared in the same scope (R25 made exact): everything that replaces the program advances it under
    // `writer`, so the sound captured here belongs to the expected program exactly when the epoch is the expected one.
    Captured c;
    {
        const juce::ScopedLock w (writer);
        if (expectedEpoch.has_value() && *expectedEpoch != epoch.load (std::memory_order_acquire))
        {
            c.refused = true;
            return c;
        }
        c.restoresSeen = restores.load (std::memory_order_acquire);
        c.program = captureHeld();
    }
    if (afterCaptureHook)
        afterCaptureHook();
    return c;
}

void PresetManager::setBank (Bank b, const juce::File& userFile)
{
    {
        // Under `writer` too: the epoch advances where a save's capture compares it (captureForSave), so the change of
        // link is ordered against every save on any thread, not only through the message thread.
        const juce::ScopedLock w (writer);
        const juce::ScopedLock sl (lock);
        ++generation;
        bankReference.clear();
        bankFoundByName = false;
        if (userFile == juce::File())
        {
            status = BankStatus::Factory;
            userBankFile = juce::File();
            bank = factory;
        }
        else
        {
            status = BankStatus::User;
            userBankFile = userFile;
            bank = std::move (b);
            bank.programs.resize (static_cast<size_t> (bankSize()), makeInitProgram (schema));
        }
        // A changed sound that stays loaded is stored in no slot of the new bank (a sound that is not
        // modified is the caller's to replace, by selecting a program).
        if (modified.load (std::memory_order_relaxed) && ! detached.load (std::memory_order_relaxed))
        {
            index.store (0, std::memory_order_relaxed);
            detached.store (true, std::memory_order_relaxed);
        }
        // The bank and the link changed (programEpoch): the counter advances last, as in restoreSessionInfo, so a reader
        // that loads the new counter also sees the index and flag stored above (they are read without `lock`).
        epoch.fetch_add (1, std::memory_order_acq_rel);
    }
    notifyHost();
    broadcaster.sendSynchronousChangeMessage();
}

// ---------------------------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------------------------
juce::String PresetManager::writeFile (const juce::File& file, const std::string& text, bool followSymlinks) const
{
    // R37: a link is written through or refused, never replaced. Everything below is about the file written
    // (`target`); messages name the file the user chose.
    juce::File target;
    if (auto e = resolveSaveTarget (file, followSymlinks, target); e.isNotEmpty())
        return e;
    // A folder is never replaced (moving the temporary file onto an empty folder replaces it on Linux).
    if (target.isDirectory())
        return errorFor (file, "That is a folder, not a file");
    // Nor is a pipe, a device or a socket: the rename would put a plain file in its place.
    if (isSpecialFile (target))
        return errorFor (file, "Not an ordinary file: not saved");
#if ! JUCE_WINDOWS
    // A read-only file is left alone. On macOS and Linux the temporary file below would be moved over it (a rename
    // asks only the folder) and the flag would be gone, so it is checked before anything is written. Not on
    // Windows: there hasWriteAccess asks the file's security descriptor and says "no" whenever that cannot be read
    // (network shares, file systems without access lists), which would refuse files that can be written; and
    // Windows itself refuses to replace a read-only file (ReplaceFile), with the "could not be replaced" below.
    if (target.exists() && ! target.hasWriteAccess())
        return errorFor (file, "The file is read-only");
#endif
    // Never write what this instrument's own reader would refuse (a save that cannot be loaded again).
    if (text.size() > schema.instrument().fileCap())
        return errorFor (file, "Not saved: the file would be " + juce::String (static_cast<juce::int64> (text.size())) + " bytes, more than the "
                                   + juce::String (static_cast<juce::int64> (schema.instrument().fileCap())) + " bytes this instrument reads");
    if (! target.getParentDirectory().createDirectory())
        return errorFor (file, "The folder could not be created");
    // Written to a uniquely named temporary file next to the target and moved over it, so a failed
    // write never damages an existing file.
    juce::TemporaryFile tmp (target, juce::TemporaryFile::useHiddenFile);
    if (! tmp.getFile().replaceWithData (text.data(), text.size()))
        return errorFor (file, "The file could not be written");
    if (! tmp.overwriteTargetFileWithTemporary())
        return errorFor (file, "The file could not be replaced");
    if (afterWriteHook)
        afterWriteHook();
    return {};
}

juce::String PresetManager::writeBankFile (const juce::File& file, const std::string& text, bool followSymlinks) const
{
    // A session names a bank of the Banks folder and resolveBankFile refuses a link there. (A file found by
    // that name, followSymlinks false, keeps writeFile's own message.)
    if (followSymlinks && file.getParentDirectory() == getLocations().banks() && isLinkFile (file))
        return errorFor (file, "Songs cannot open a bank through a link in the Banks folder: choose another file name");
    return writeFile (file, text, followSymlinks);
}

juce::String PresetManager::refusedOverShownBank (const juce::File& file, const juce::String& what, const juce::String& instead) const
{
    juce::File shown;
    juce::String name;
    {
        const juce::ScopedLock sl (lock);
        if (status == BankStatus::User)
        {
            shown = userBankFile;
            name = bank.name;
        }
    }
    if (! isShownBankFile (file, shown))
        return {};
    return "\"" + file.getFileName() + "\" is the file of your bank \"" + name + "\", which is shown: " + what
           + " would replace all its programs. " + instead;
}

juce::String PresetManager::loadProgramFile (const juce::File& file)
{
    std::string data;
    if (auto e = readPresetFile (file, schema.instrument().fileCap(), true, data); e.isNotEmpty())
        return e;
    const auto parsed = parseProgram (schema, data);
    if (! parsed.ok)
        return errorFor (file, parsed.error);
    dropPendingRequests(); // R32: the file is loaded; first, as in selectProgram
    applyProgram (parsed.value, -1, false); // the file's program, in no slot
    return {};
}

juce::String PresetManager::saveProgramFile (const juce::File& file, const juce::String& name, std::optional<std::uint32_t> expectedEpoch)
{
    // Also for a program or tone file: a link can lead one to the bank's file.
    if (auto e = refusedOverShownBank (file, "a program file saved there", "Choose another name."); e.isNotEmpty())
        return e;
    auto [p, seen, refused] = captureForSave (expectedEpoch); // see restores
    if (refused)
        return kProgramChangedNothingSaved;
    if (name.isNotEmpty())
        p.meta.name = sanitiseName (name);
    if (auto e = writeFile (file, toJson (schema, p)); e.isNotEmpty())
        return e;
    {
        // The name, the link and the flag change together for anyone saving state meanwhile, and only if no
        // session was restored while the file was written (the sound would be the session's, not the file's).
        const juce::ScopedLock w (writer);
        const juce::ScopedLock sl (lock);
        if (restores.load (std::memory_order_acquire) != seen)
            return restoredMeanwhile (file);
        index.store (0, std::memory_order_relaxed);
        detached.store (true, std::memory_order_relaxed);
        current.name = sanitiseName (p.meta.name);
        modified.store (false, std::memory_order_relaxed);
    }
    notifyHost(); // the host's current program changed (no slot now: program 0)
    broadcaster.sendSynchronousChangeMessage();
    return {};
}

juce::String PresetManager::loadToneFile (const juce::File& file, int part)
{
    if (part < 0 || part >= schema.numTones())
        return "No such part.";
    std::string data;
    if (auto e = readPresetFile (file, schema.instrument().fileCap(), true, data); e.isNotEmpty())
        return e;
    const auto parsed = parseTone (schema, data);
    if (! parsed.ok)
        return errorFor (file, parsed.error);
    applyTone (parsed.value, part);
    return {};
}

juce::String PresetManager::saveToneFile (const juce::File& file, int part, const juce::String& name, std::optional<std::uint32_t> expectedEpoch)
{
    if (part < 0 || part >= schema.numTones())
        return "No such part.";
    if (auto e = refusedOverShownBank (file, "a tone file saved there", "Choose another name."); e.isNotEmpty())
        return e;
    const auto c = captureForSave (expectedEpoch); // under `writer`: a tone file is wholly one sound
    if (c.refused)
        return kProgramChangedNothingSaved;
    auto t = toneOf (schema, c.program, part);
    if (name.isNotEmpty())
        t.meta.name = sanitiseName (name);
    return writeFile (file, toJson (schema, t));
}

juce::String PresetManager::loadBankFile (const juce::File& file)
{
    std::string data;
    if (auto e = readPresetFile (file, schema.instrument().fileCap(), true, data); e.isNotEmpty())
        return e;
    const auto parsed = parseBank (schema, data);
    if (! parsed.ok)
        return errorFor (file, parsed.error);
    dropPendingRequests(); // R32: the bank switch and its first program replace the sound; once, before both
    setBank (parsed.value, file);
    applySlot (0, true);
    return {};
}

void PresetManager::showFactoryBankFirstProgram()
{
    dropPendingRequests(); // R32: as loadBankFile, once, before the bank switch (its notification may bring a newer request)
    setBank ({}, juce::File());
    applySlot (0, true);
}

juce::String PresetManager::saveBankCopy (const juce::File& file, const juce::String& name)
{
    Bank b;
    juce::File shown;
    {
        const juce::ScopedLock sl (lock);
        if (status == BankStatus::User)
            shown = userBankFile;
        b = bank; // the stored programs: never the current, unsaved changes
    }
    // A copy written onto the bank's own file would leave the name shown different from the file's.
    if (isShownBankFile (file, shown))
        return "That is the file of the bank shown. Choose another file name for the copy.";
    if (name.isNotEmpty())
        b.name = sanitiseName (name);
    return writeBankFile (file, toJson (schema, b)); // nothing else changes
}

namespace
{
constexpr const char* kRestoredMeanwhile = "The file was written, but a session was restored meanwhile, so nothing else changed";
}

juce::String PresetManager::restoredMeanwhile (const juce::File& file) { return errorFor (file, kRestoredMeanwhile); }

bool PresetManager::isRestoredMeanwhile (const juce::String& message) { return message.startsWith (kRestoredMeanwhile); }

juce::String PresetManager::bankAsWritten (const Bank& b, const juce::File& file, std::string& text, Bank& asRead) const
{
    text = toJson (schema, b);
    // What a reload of the file gives (the parameters that are not part of a program at their defaults): the
    // bank shown is exactly that, never the bank as it was captured (R2).
    auto parsed = parseBank (schema, text);
    if (! parsed.ok)
        return errorFor (file, "Not saved: the bank would not read back (" + parsed.error + ")");
    asRead = std::move (parsed.value);
    asRead.programs.resize (static_cast<size_t> (bankSize()), makeInitProgram (schema));
    return {};
}

juce::String PresetManager::showUserBank (Bank&& b, const juce::File& file, int slot, std::uint32_t restoresSeen)
{
    {
        // One scope under both locks: a state saved meanwhile sees the old bank with the old link, name and
        // flag, or the new bank with the new ones, never half of each.
        const juce::ScopedLock w (writer);
        const juce::ScopedLock sl (lock);
        if (restores.load (std::memory_order_acquire) != restoresSeen)
            return restoredMeanwhile (file); // the restored session's bank (also a pending one), link and name stay
        ++generation;
        bank = std::move (b);
        status = BankStatus::User;
        userBankFile = file;
        bankFoundByName = false; // a file the user chose
        bankReference.clear();
        setCurrent (slot, bank.programs[static_cast<size_t> (slot)].meta, false, false); // `lock` is re-entrant
    }
    notifyHost();
    broadcastIfMessageThread();
    return {};
}

juce::String PresetManager::createBankFile (const juce::File& file, const juce::String& name, int slot, const juce::String& storedName,
                                            std::optional<std::uint32_t> expectedEpoch)
{
    if (slot < 0 || slot >= bankSize())
        return "No such slot.";
    // Before the capture: a session restored after this check is then another program than expected, and refused.
    if (auto e = refusedOverShownBank (file, "a new bank file",
                                       "Choose another name, or use \"Save as...\" and \"Into your bank\" to store this program in a slot.");
        e.isNotEmpty())
        return e;
    auto [p, seen, refused] = captureForSave (expectedEpoch); // see restores
    if (refused)
        return kProgramChangedNothingSaved;
    p.meta.name = sanitiseName (storedName.isNotEmpty() ? storedName : p.meta.name);
    auto b = makeInitBank (schema); // 64 Init programs (the contract's "blank")
    b.name = sanitiseName (name.isNotEmpty() ? name : file.getFileNameWithoutExtension());
    b.programs[static_cast<size_t> (slot)] = p;
    std::string text;
    Bank asRead;
    if (auto e = bankAsWritten (b, file, text, asRead); e.isNotEmpty())
        return e;
    if (auto e = writeBankFile (file, text); e.isNotEmpty())
        return e; // nothing changed
    return showUserBank (std::move (asRead), file, slot, seen);
}

juce::String PresetManager::storeInBankFile (const juce::File& file, int slot, const juce::String& name, std::optional<std::uint32_t> expectedEpoch)
{
    if (slot < 0 || slot >= bankSize())
        return "No such slot.";
    std::string data;
    if (auto e = readPresetFile (file, schema.instrument().fileCap(), true, data); e.isNotEmpty())
        return e;
    auto parsed = parseBank (schema, data); // the strict reader: a file that is no bank of this instrument is refused whole
    if (! parsed.ok)
        return errorFor (file, parsed.error);
    auto [p, seen, refused] = captureForSave (expectedEpoch); // after the file is read (no file I/O under `writer`); see restores
    if (refused)
        return kProgramChangedNothingSaved;
    p.meta.name = sanitiseName (name.isNotEmpty() ? name : p.meta.name);
    auto updated = std::move (parsed.value);
    updated.programs.resize (static_cast<size_t> (bankSize()), makeInitProgram (schema));
    updated.programs[static_cast<size_t> (slot)] = p;
    std::string text;
    Bank asRead;
    if (auto e = bankAsWritten (updated, file, text, asRead); e.isNotEmpty())
        return e;
    if (auto e = writeBankFile (file, text); e.isNotEmpty())
        return e; // nothing changed
    return showUserBank (std::move (asRead), file, slot, seen);
}

juce::String PresetManager::storeInBank (int i, const juce::String& name, std::optional<std::uint32_t> expectedEpoch)
{
    if (i < 0 || i >= bankSize())
        return "No such slot.";
    auto [p, seen, refused] = captureForSave (expectedEpoch); // see restores
    if (refused)
        return kProgramChangedNothingSaved;
    p.meta.name = sanitiseName (name.isNotEmpty() ? name : p.meta.name);
    Bank updated;
    std::uint32_t gen = 0;
    juce::File file;
    bool followSymlinks = true;
    {
        const juce::ScopedLock sl (lock);
        // The program changed since the capture (a host's restore on its own thread, which can also leave no user bank
        // shown): nothing is written and the refusal says so, never a factory error about a bank the click did not see.
        if (expectedEpoch.has_value() && *expectedEpoch != epoch.load (std::memory_order_acquire))
            return kProgramChangedNothingSaved;
        if (status != BankStatus::User)
            return "Factory programs cannot be changed. Use Save to keep your version as your own program.";
        updated = bank;
        gen = generation;
        file = userBankFile;
        followSymlinks = ! bankFoundByName;
    }
    if (file == juce::File())
        return "The bank has no file.";
    updated.programs[static_cast<size_t> (i)] = p;
    std::string text;
    Bank asRead;
    if (auto e = bankAsWritten (updated, file, text, asRead); e.isNotEmpty())
        return e;
    if (auto e = writeBankFile (file, text, followSymlinks); e.isNotEmpty())
        return e; // memory unchanged: the slot still holds what the file holds
    {
        // One scope under both locks, as in showUserBank.
        const juce::ScopedLock w (writer);
        const juce::ScopedLock sl (lock);
        if (restores.load (std::memory_order_acquire) != seen)
            return restoredMeanwhile (file);
        if (gen != generation || userBankFile != file)
            return "The bank changed while it was being written.";
        bank = std::move (asRead);
        ++generation;
        setCurrent (i, bank.programs[static_cast<size_t> (i)].meta, false, false);
    }
    notifyHost();
    broadcastIfMessageThread();
    return {};
}

juce::String PresetManager::renameProgram (int i, const juce::String& name)
{
    // Any thread, no lock held here; takes `lock` only, never `writer` (see renameSlot). Also a refused rename
    // tells the host: it shows the name it was given until it asks again (R20).
    auto result = renameSlot (i, name);
    notifyHost();
    if (result.isEmpty())
        broadcastIfMessageThread();
    return result;
}

juce::String PresetManager::renameSlot (int i, const juce::String& name)
{
    if (i < 0 || i >= bankSize())
        return "No such slot.";
    const auto n = sanitiseName (name);
    Bank updated;
    std::uint32_t gen = 0;
    juce::File file;
    bool followSymlinks = true;
    {
        const juce::ScopedLock sl (lock);
        if (status != BankStatus::User)
            return "Factory programs cannot be renamed."; // the factory bank never changes
        updated = bank;
        gen = generation;
        file = userBankFile;
        followSymlinks = ! bankFoundByName;
    }
    if (file == juce::File())
        return "The bank has no file.";
    updated.programs[static_cast<size_t> (i)].meta.name = n;
    if (auto e = writeBankFile (file, toJson (schema, updated), followSymlinks); e.isNotEmpty())
        return e; // nothing renamed
    {
        // The slot and the current program's name change in one scope under `lock`, which a state save also
        // holds while it reads the bank, the link and the name (createSessionInfo): it sees both renamed or
        // neither. Never under `writer`: a host may call this on its own thread while holding a lock of its own
        // that the message thread, applying a program under `writer`, waits for in a parameter callback. A
        // restore meanwhile advanced the generation: then nothing is renamed in memory.
        const juce::ScopedLock sl (lock);
        if (gen != generation || userBankFile != file)
            return "The bank changed while it was being written.";
        bank = std::move (updated);
        ++generation;
        if (! detached.load (std::memory_order_relaxed) && i == index.load (std::memory_order_relaxed))
            current.name = n;
    }
    return {};
}

// ---------------------------------------------------------------------------------------------
// Session
// ---------------------------------------------------------------------------------------------
juce::ValueTree PresetManager::createSessionInfo() const
{
    juce::ValueTree t (kInfoType);
    const juce::ScopedLock sl (lock);
    juce::String reference;
    if (status == BankStatus::User)
        reference = userBankFile.getParentDirectory() == locations.banks() ? userBankFile.getFileName() : juce::String(); // a plain name, never a path
    else if (status == BankStatus::Pending || status == BankStatus::Missing)
        reference = bankReference;
    const bool isUser = status != BankStatus::Factory;
    t.setProperty ("bankKind", isUser ? "user" : "factory", nullptr);
    t.setProperty ("bank", reference, nullptr);
    t.setProperty ("bankName", isUser && status != BankStatus::User ? bankDisplayName : bank.name, nullptr);
    t.setProperty ("program", detached.load (std::memory_order_relaxed) ? -1 : index.load (std::memory_order_relaxed), nullptr);
    t.setProperty ("name", current.name, nullptr);
    t.setProperty ("category", current.category, nullptr);
    t.setProperty ("author", current.author, nullptr);
    t.setProperty ("modified", modified.load (std::memory_order_relaxed), nullptr);
    return t;
}

juce::ValueTree PresetManager::createTablesInfo() const
{
    if (! hasTables())
        return {};
    juce::ValueTree t (kTablesInfoType);
    const juce::ScopedLock sl (lock);
    for (int tone = 0; tone < schema.numTones(); ++tone)
    {
        const auto text = joinTableLines (tables[static_cast<size_t> (tone)]);
        t.setProperty (juce::Identifier (schema.toneKey (tone)), juce::String::fromUTF8 (text.data(), static_cast<int> (text.size())), nullptr);
    }
    return t;
}

PresetManager::PreparedTables PresetManager::prepareTablesInfo (const juce::ValueTree& info) const
{
    PreparedTables out;
    if (! hasTables())
        return out;
    const auto& inst = schema.instrument();
    out.items.resize (static_cast<size_t> (schema.numTones()));
    for (int tone = 0; tone < schema.numTones(); ++tone)
    {
        auto& item = out.items[static_cast<size_t> (tone)];
        item.tone = tone;
        if (! info.isValid() || ! info.hasType (kTablesInfoType))
            continue; // a session saved before tables existed, or without any: no table
        const juce::Identifier key (schema.toneKey (tone));
        if (! info.hasProperty (key))
            continue;
        const auto value = info.getProperty (key);
        const auto context = juce::String ("The session's ") + partLabel (tone).toLowerCase();
        if (! value.isString())
        {
            item.error = context + " is not text.";
            continue;
        }
        std::vector<std::string> lines;
        if (auto e = splitTableText (inst, value.toString(), lines); e.isNotEmpty())
        {
            item.error = context + ": " + e;
            continue;
        }
        auto u = prepareTable (tone, lines, context);
        item.lines = std::move (u.lines);
        item.error = std::move (u.error);
        item.prepared = std::move (u.prepared);
    }
    return out;
}

void PresetManager::restoreTables (PreparedTables&& prepared)
{
    if (! hasTables())
        return;
    // Called inside the hold: the updates are complete (one per tone, made by prepareTablesInfo), so only swaps happen here.
    if (prepared.items.size() == static_cast<size_t> (schema.numTones()))
        commitTables (prepared.items);
}

void PresetManager::restoreSessionInfo (const juce::ValueTree& info)
{
    // The sound itself came with the parameters; this only restores what the preset bar and the
    // host program list show. No file is touched here: a user bank is looked up later, on the
    // message thread (resolvePendingBank). Every value is untrusted and parsed with bounds.
    const juce::ScopedLock w (writer);
    // The bank, link, name and flag are replaced (see restores). Also advanced here, not only in withParametersHeld:
    // this step may run alone (the shell holds `writer` across both). The epoch advances below, last, in the one
    // `lock` scope that replaces everything a reader sees.
    restores.fetch_add (1, std::memory_order_acq_rel);
    Meta meta;
    int slot = 0;
    bool wasModified = true;
    bool userBank = false;
    juce::String reference, displayName;

    if (info.isValid() && info.hasType (kInfoType))
    {
        slot = json::parseBoundedInt (info.getProperty ("program", 0).toString().toStdString(), -1, bankSize() - 1, 0);
        meta.name = sanitiseName (info.getProperty ("name", "Untitled").toString());
        meta.category = sanitiseText (info.getProperty ("category", "").toString(), kMaxCategoryChars);
        meta.author = sanitiseText (info.getProperty ("author", "").toString(), kMaxAuthorChars);
        wasModified = parseFlag (info.getProperty ("modified", true), true);
        userBank = info.getProperty ("bankKind", "factory").toString() == "user";
        // Only a plain file name is ever used (checked again when it is resolved); an absolute
        // "bankPath" from an earlier development build is ignored.
        reference = info.getProperty ("bank", "").toString().substring (0, 256);
        displayName = sanitiseName (info.getProperty ("bankName", "").toString());
    }
    else
    {
        meta.name = "Untitled"; // a session saved before presets existed: the sound is not any known program
    }

    // A factory session is linked to its slot only if its name is that slot's: sessions saved before the
    // factory bank was protected may hold another name there (docs/architecture.md 6b.6, R9).
    if (! userBank && slot >= 0 && meta.name != factory.programs[static_cast<size_t> (slot)].meta.name)
        slot = -1;

    {
        // One step for every reader (B-7): the bank, its status, reference and name, the generation, the link (index,
        // detached flag), the current name and meta, the modified flag and the queued program all change in this one
        // `lock` scope, and the epoch advances LAST in it. So whoever reads the new epoch and then reads under `lock`
        // waits for this scope to end and sees only the restored program; the atomics read without `lock` (index,
        // detached, modified, queuedProgram) were stored before the epoch's release, so a reader that loads the new
        // epoch (acquire) sees them too. Whoever read the old epoch fails the counter check of its save. Save in place
        // reads the epoch first, so a restore during its click ends in R25's message, never a factory error.
        const juce::ScopedLock sl (lock);
        ++generation;
        bank = factory;
        userBankFile = juce::File();
        bankFoundByName = false;
        status = userBank ? BankStatus::Pending : BankStatus::Factory;
        bankReference = userBank ? reference : juce::String();
        bankDisplayName = userBank ? displayName : juce::String();
        setCurrent (slot, meta, wasModified, slot < 0); // `lock` is re-entrant: setCurrent's own scope nests in this one
        queuedProgram.store (-1, std::memory_order_relaxed);
        epoch.fetch_add (1, std::memory_order_acq_rel);
    }
    if (userBank)
        resolvePending.store (true, std::memory_order_release);
    // The host and the bar are told by sessionRestored(), after the caller released the writer lock.
}

void PresetManager::sessionRestored()
{
    notifyHost();
    broadcastIfMessageThread();
}

void PresetManager::resolvePendingBank()
{
    jassert (onMessageThread());
    juce::String reference;
    std::uint32_t gen = 0;
    juce::File folder;
    {
        const juce::ScopedLock sl (lock);
        if (status != BankStatus::Pending)
            return;
        reference = bankReference;
        gen = generation;
        folder = locations.banks();
    }
    const auto& inst = schema.instrument();
    Bank loaded;
    bool ok = false;
    const auto file = resolveBankFile (folder, reference, inst.bankExtension);
    if (file != juce::File())
    {
        std::string data;
        if (readPresetFile (file, schema.instrument().fileCap(), false, data).isEmpty())
        {
            auto parsed = parseBank (schema, data);
            if (parsed.ok)
            {
                loaded = std::move (parsed.value);
                ok = true;
            }
        }
    }
    {
        // R36: `writer` is taken after the file was read, never during it, and held across the bank's arrival, the
        // comparison and the mark: a restore on another thread lands wholly before (the generation check below
        // drops this result) or wholly after (it replaces the mark with its own).
        const juce::ScopedLock w (writer);
        std::optional<Program> slotProgram; // the slot of a session that came back unchanged, linked to it
        {
            const juce::ScopedLock sl (lock);
            if (gen != generation || status != BankStatus::Pending)
                return; // something else changed the bank meanwhile
            ++generation;
            if (ok)
            {
                status = BankStatus::User;
                bank = std::move (loaded);
                bank.programs.resize (static_cast<size_t> (bankSize()), makeInitProgram (schema));
                userBankFile = file;
                bankFoundByName = true;
                bankReference.clear();
                const int slot = index.load (std::memory_order_relaxed);
                if (! modified.load (std::memory_order_relaxed) && ! detached.load (std::memory_order_relaxed) && slot >= 0
                    && slot < bankSize() && applying.load (std::memory_order_acquire) == 0)
                    slotProgram = bank.programs[static_cast<size_t> (slot)]; // a copy: a host rename changes names under `lock` only
            }
            else
            {
                // Not found (or unreadable, or refused): the restored sound and its name stay, but it
                // belongs to no slot; the factory bank is shown, and the bar says the bank is missing.
                status = BankStatus::Missing;
                bank = factory;
                index.store (0, std::memory_order_relaxed);
                detached.store (true, std::memory_order_relaxed);
            }
        }
        // Outside `lock` (table comparisons parse; host threads read names under it), under `writer`: nothing else
        // writes the parameters or the tables meanwhile. The epoch does not advance: the program is not replaced.
        if (! ok || (slotProgram.has_value() && soundDiffersFrom (*slotProgram)))
            modified.store (true, std::memory_order_relaxed);
    }
    notifyHost();
    broadcaster.sendSynchronousChangeMessage();
}
} // namespace vs::presets
