#include "common/presets/PresetManager.h"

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
    setOrigin (bank.programs[0]);
    userBank.bank = makeInitBank (schema);
    userBank.bank.name = kUserBankName;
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
    // Another folder, another User bank: nothing is known of it until the next refresh.
    const auto next = userBank.generation + 1;
    userBank = UserBank();
    userBank.bank = makeInitBank (schema);
    userBank.bank.name = kUserBankName;
    userBank.generation = next;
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
    return status == BankStatus::User ? shownBankFile : juce::File();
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

void PresetManager::setOrigin (std::optional<Program> from)
{
    origin = std::move (from);
    ++originSerial;
}

void PresetManager::setCurrent (int i, const Meta& meta, bool nowModified, bool nowDetached, std::optional<Program> from)
{
    {
        const juce::ScopedLock sl (lock);
        index.store (nowDetached ? 0 : std::clamp (i, 0, bankSize() - 1), std::memory_order_relaxed);
        detached.store (nowDetached, std::memory_order_relaxed);
        current = meta;
        setOrigin (nowDetached ? std::optional<Program>() : std::move (from));
        // In the same scope: a host's refused rename may mark the program changed on its own thread (takeIn).
        modified.store (nowModified, std::memory_order_relaxed);
    }
}

// ---------------------------------------------------------------------------------------------
// The User bank (docs/ui/user-bank-design.md)
// ---------------------------------------------------------------------------------------------
juce::File PresetManager::userBankFile() const
{
    return getLocations().banks().getChildFile (kUserBankName + schema.instrument().bankExtension);
}

bool PresetManager::isUserBankFile (const juce::File& file) const
{
    const auto user = userBankFile();
    return file == user || (file != juce::File() && ! isLinkFile (user) && isSameFilePath (file, user));
}

UserBankState PresetManager::userBankState() const { const juce::ScopedLock sl (lock); return userBank.state; }
juce::String PresetManager::userBankError() const { const juce::ScopedLock sl (lock); return userBank.error; }
bool PresetManager::isUserBankShown() const { const juce::ScopedLock sl (lock); return userShownLocked(); }
std::uint32_t PresetManager::userBankGeneration() const { const juce::ScopedLock sl (lock); return userBank.generation; }

Meta PresetManager::userSlotMeta (int slot) const
{
    const juce::ScopedLock sl (lock);
    if (slot < 0 || slot >= bankSize() || userBank.state == UserBankState::Unreadable)
        return { {}, {}, {} };
    return userBank.bank.programs[static_cast<size_t> (slot)].meta;
}

std::optional<Program> PresetManager::userSlotProgram (int slot) const
{
    const juce::ScopedLock sl (lock);
    if (slot < 0 || slot >= bankSize() || userBank.state == UserBankState::Unreadable)
        return {};
    return userBank.bank.programs[static_cast<size_t> (slot)];
}

std::optional<Program> PresetManager::slotProgram (int slot) const
{
    const juce::ScopedLock sl (lock);
    if (slot < 0 || slot >= bankSize())
        return {};
    return bank.programs[static_cast<size_t> (slot)];
}

bool PresetManager::isUserSlotEmpty (int slot) const
{
    const juce::ScopedLock sl (lock);
    return slot >= 0 && slot < bankSize() && userBank.state != UserBankState::Unreadable
           && isEmptyProgram (schema, userBank.bank.programs[static_cast<size_t> (slot)]);
}

bool PresetManager::isSlotEmpty (int slot) const
{
    const juce::ScopedLock sl (lock);
    return slot >= 0 && slot < bankSize() && status == BankStatus::User && isEmptyProgram (schema, bank.programs[static_cast<size_t> (slot)]);
}

int PresetManager::nextEmptySlot (const Bank& b, int from) const
{
    const int n = std::min (bankSize(), static_cast<int> (b.programs.size()));
    for (int k = 0; k < n; ++k)
    {
        const int slot = (std::max (0, from) + k) % n;
        if (isEmptyProgram (schema, b.programs[static_cast<size_t> (slot)]))
            return slot;
    }
    return -1;
}

int PresetManager::firstEmptySlot() const
{
    const juce::ScopedLock sl (lock);
    return userBank.state == UserBankState::Unreadable ? -1 : nextEmptySlot (userBank.bank, 0);
}

juce::String PresetManager::suggestedUserName (const juce::String& wanted) const
{
    auto name = sanitiseText (wanted, kMaxNameChars);
    if (name.isEmpty() || name == kInitName)
        name = "My program"; // "Init" would leave an untouched blank program an empty slot
    const juce::ScopedLock sl (lock);
    const auto taken = [this] (const juce::String& n)
    {
        return std::any_of (userBank.bank.programs.begin(), userBank.bank.programs.end(), [&n] (const Program& p) { return p.meta.name == n; });
    };
    if (! taken (name))
        return name;
    // "Copper Fanfare 2" is followed by "Copper Fanfare 3", not by "Copper Fanfare 2 2".
    auto stem = name;
    int number = 2;
    const auto last = name.fromLastOccurrenceOf (" ", false, false);
    if (name.containsChar (' ') && last.isNotEmpty() && last.length() <= 3 && last.containsOnly ("0123456789") && last.getIntValue() >= 2)
    {
        stem = name.upToLastOccurrenceOf (" ", false, false).trimEnd();
        number = last.getIntValue() + 1;
    }
    for (;; ++number) // ends: the bank holds a bounded number of names
    {
        const auto tail = " " + juce::String (number);
        const auto candidate = stem.substring (0, kMaxNameChars - tail.length()).trimEnd() + tail;
        if (! taken (candidate))
            return candidate;
    }
}

void PresetManager::holdUserBank (Bank b, const FileStamp& stamp)
{
    b.name = kUserBankName;
    b.programs.resize (static_cast<size_t> (bankSize()), makeInitProgram (schema));
    userBank.bank = std::move (b);
    userBank.held = true;
    userBank.state = UserBankState::Ready;
    userBank.error.clear();
    userBank.stamp = stamp;
    userBank.tryAgain = false;
    ++userBank.generation;
}

void PresetManager::showBankLocked (Bank b, const juce::File& file, bool foundByName, const FileStamp& stamp)
{
    ++generation;
    status = BankStatus::User;
    shownBankFile = file;
    shownStamp = stamp;
    shownTryAgain = false;
    bankFoundByName = foundByName;
    bankReference.clear();
    bank = std::move (b);
    bank.programs.resize (static_cast<size_t> (bankSize()), makeInitProgram (schema));
    if (userShownLocked())
    {
        bank.name = kUserBankName;
        bankFoundByName = true; // never written through a link (R45)
    }
}

PresetManager::FileBank PresetManager::readBank (const juce::File& file, bool followSymlinks) const
{
    FileBank r;
    r.stamp = stampOf (file); // before the read: a change meanwhile is seen by the next refresh
    std::string data;
    r.state = readPresetFileState (file, schema.instrument().fileCap(), followSymlinks, data, r.error);
    if (r.state != FileState::Ok)
    {
        r.tryAgain = r.state == FileState::Unreadable;
        return r;
    }
    auto parsed = parseBank (schema, data); // the strict reader: a file that is no bank of this instrument is refused whole
    if (! parsed.ok)
    {
        r.state = FileState::Unreadable;
        r.error = errorFor (file, parsed.error);
        return r;
    }
    r.bank = std::move (parsed.value);
    r.bank.programs.resize (static_cast<size_t> (bankSize()), makeInitProgram (schema));
    return r;
}

PresetManager::Refreshed PresetManager::refreshBank (const juce::File& file, bool user, bool always)
{
    jassert (onMessageThread());
    Refreshed out;
    FileStamp last;
    bool again = false, follow = false;
    Generations seen;
    {
        const juce::ScopedLock sl (lock);
        last = user ? userBank.stamp : shownStamp;
        again = user ? userBank.tryAgain : shownTryAgain;
        follow = ! user && ! bankFoundByName;
        seen = { generation, userBank.generation };
    }
    // Without an ordinary file the stamp cannot tell "nothing" from a cloud placeholder or a folder: then always read (R45).
    if (! always && ! again && last.known && last.exists && stampOf (file) == last)
        return out;
    return takeIn (file, user, readBank (file, follow), seen);
}

PresetManager::Refreshed PresetManager::takeIn (const juce::File& file, bool user, FileBank r, Generations seen)
{
    Refreshed out;
    out.state = r.state;
    if (user)
        r.bank.name = kUserBankName;

    // What is compared is copied, then compared outside `lock` (tables are parsed), then taken only if nothing moved.
    Bank had;
    std::optional<Program> own; // the version an unchanged current program is, when it is in a slot of this bank
    int slot = 0;
    std::uint32_t serial = 0;
    bool shown = false;
    {
        const juce::ScopedLock sl (lock);
        shown = status == BankStatus::User && shownBankFile == file;
        if (! user && ! shown)
            return out; // another bank is shown by now
        had = user ? userBank.bank : bank;
        serial = originSerial;
        slot = index.load (std::memory_order_relaxed);
        if (shown && ! detached.load (std::memory_order_relaxed) && ! modified.load (std::memory_order_relaxed))
            own = origin;
    }
    const bool newPrograms = r.state == FileState::Ok && toJson (schema, had) != toJson (schema, r.bank);
    const bool moved = newPrograms && own.has_value() && ! sameProgramSound (schema, *own, r.bank.programs[static_cast<size_t> (slot)]);
    const auto reason = user && r.state == FileState::Unreadable
                            ? file.getFileName() + ": " + r.error.upToLastOccurrenceOf (" (" + file.getFileName() + ")", false, false)
                            : juce::String();
    out.error = user ? reason : r.error;
    {
        const juce::ScopedLock sl (lock);
        if (user)
        {
            if (seen.user != userBank.generation)
                return out; // written by this instance since the read began: the next refresh reads that file
            const auto stateBefore = userBank.state;
            const bool otherReason = userBank.error != reason;
            if (r.state == FileState::Ok)
            {
                if (newPrograms)
                    userBank.bank = r.bank;
                userBank.held = true;
            }
            // A file that has gone: the programs held stay, and the next save writes them back.
            userBank.state = r.state == FileState::Unreadable ? UserBankState::Unreadable
                                                              : (userBank.held ? UserBankState::Ready : UserBankState::Absent);
            userBank.error = reason;
            userBank.stamp = r.stamp;
            userBank.tryAgain = r.tryAgain;
            if (newPrograms || otherReason || userBank.state != stateBefore)
            {
                ++userBank.generation;
                out.userChanged = true;
            }
        }
        if (shown && seen.shown == generation)
        {
            shownStamp = r.stamp;
            shownTryAgain = r.tryAgain;
            if (newPrograms)
            {
                bank = std::move (r.bank);
                ++generation;
                out.bankChanged = true;
            }
            if (moved && serial == originSerial)
            {
                modified.store (true, std::memory_order_relaxed); // R10, R36: the slot no longer holds this sound
                out.marked = true;
            }
        }
    }
    return out;
}

void PresetManager::tellRefreshed (const Refreshed& r)
{
    if (r.bankChanged || r.marked)
        apvts.processor.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withProgramChanged (true).withNonParameterStateChanged (r.marked));
    if (r.any())
        broadcaster.sendSynchronousChangeMessage();
}

bool PresetManager::refreshUserBank()
{
    const auto user = userBankFile();
    auto r = refreshBank (user, true, false);
    if (const auto shown = bankFile(); shown != juce::File() && shown != user)
    {
        const auto other = refreshBank (shown, false, false);
        r.bankChanged = other.bankChanged;
        r.marked = other.marked;
    }
    tellRefreshed (r);
    return r.any();
}

juce::String PresetManager::showUser()
{
    jassert (onMessageThread());
    const auto r = refreshBank (userBankFile(), true, false);
    tellRefreshed (r);
    Bank b;
    FileStamp stamp;
    {
        const juce::ScopedLock sl (lock);
        if (userBank.state == UserBankState::Unreadable)
            return userBank.error;
        b = userBank.bank;
        stamp = userBank.stamp;
    }
    const bool keepSound = isModified();
    if (! keepSound)
        dropPendingRequests(); // R32: as showFactoryBankFirstProgram
    switchBank (std::move (b), userBankFile(), stamp, false);
    if (! keepSound)
        applySlot (0, true);
    return {};
}

PresetManager::SaveInPlace PresetManager::checkSaveInPlace()
{
    jassert (onMessageThread());
    SaveInPlace answer;
    const auto file = bankFile();
    if (file == juce::File() || isDetached())
        return answer;
    const auto r = refreshBank (file, isUserBankShown(), true); // the file as it is now
    tellRefreshed (r);
    Program held;
    std::optional<Program> own;
    {
        const juce::ScopedLock sl (lock);
        if (status != BankStatus::User || shownBankFile != file || detached.load (std::memory_order_relaxed))
            return answer; // a session was restored meanwhile
        answer.slot = index.load (std::memory_order_relaxed);
        held = bank.programs[static_cast<size_t> (answer.slot)];
        own = origin;
    }
    answer.held = held.meta;
    answer.heldProgram = held;
    if (r.state == FileState::Unreadable)
    {
        answer.answer = SaveInPlace::Answer::CannotRead;
        answer.error = r.error;
    }
    else if (isEmptyProgram (schema, held) || (own.has_value() && sameProgramVersion (schema, *own, held)))
        answer.answer = SaveInPlace::Answer::Writes; // (also with the file gone: the store writes the bank in memory back)
    else
        answer.answer = SaveInPlace::Answer::OtherVersion;
    return answer;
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

PresetManager::SoundMatch PresetManager::compareSoundWith (const Program& stored) const
{
    // R36. Caller holds `writer`, not `lock`. Tables first: when either side's table did not check out, the two
    // cannot be compared and nothing is marked, whatever the parameters say.
    Program now;
    if (hasTables())
    {
        {
            const juce::ScopedLock sl (lock);
            for (const auto& e : tableErrors)
                if (e.isNotEmpty())
                    return SoundMatch::Unknown; // a restored table was rejected
            now.data = tables;
        }
        for (int t = 0; t < schema.numTones(); ++t)
            if (static_cast<size_t> (t) < stored.data.size() && validateTableLines (schema.instrument(), stored.data[static_cast<size_t> (t)]).isNotEmpty())
                return SoundMatch::Unknown; // the slot's table does not check out
    }
    if (stored.values.size() != static_cast<size_t> (schema.numParams()))
        return SoundMatch::Unknown;
    for (const auto* value : raw)
        now.values.push_back (value->load (std::memory_order_relaxed));
    return sameProgramSound (schema, now, stored) ? SoundMatch::Same : SoundMatch::Different;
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
        contentChanged = ! sameTable (schema.instrument(), old, u.lines); // two parses, outside `lock` (host threads read names under it)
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
        setCurrent (slot, program.meta, markModified, slot < 0, program);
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

bool PresetManager::selectStep (int direction)
{
    int target = -1;
    {
        const juce::ScopedLock sl (lock);
        const int n = bankSize(), from = index.load (std::memory_order_relaxed);
        if (! userShownLocked())
            target = (from + direction + n) % n;
        else
        {
            // R39: empty User slots are skipped. A program in no slot may also go to the slot it counts from.
            const int steps = detached.load (std::memory_order_relaxed) ? n : n - 1;
            for (int k = 1; k <= steps && target < 0; ++k)
            {
                const int slot = (from + direction * k + n * 2) % n;
                if (! isEmptyProgram (schema, bank.programs[static_cast<size_t> (slot)]))
                    target = slot;
            }
        }
    }
    return target >= 0 && selectProgram (target);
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
        // R7: in no slot, whatever bank is shown: Save must not put the blank program over the one it started from.
        const juce::ScopedLock w (writer);
        applyHeld (makeInitProgram (schema), -1, true);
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
    switchBank (std::move (b), userFile, {}, true); // no stamp: the next refresh reads the file
}

void PresetManager::switchBank (Bank b, const juce::File& userFile, const FileStamp& stamp, bool hold)
{
    {
        // Under `writer` too: the epoch advances where a save's capture compares it (captureForSave), so the change of
        // link is ordered against every save on any thread, not only through the message thread.
        const juce::ScopedLock w (writer);
        const juce::ScopedLock sl (lock);
        if (userFile == juce::File())
        {
            ++generation;
            bankReference.clear();
            bankFoundByName = false;
            status = BankStatus::Factory;
            shownBankFile = juce::File();
            bank = factory;
        }
        else
        {
            if (hold && userFile == userBankFile())
                holdUserBank (b, stamp);
            showBankLocked (std::move (b), userFile, false, stamp);
        }
        // A changed sound that stays loaded is stored in no slot of the new bank (a sound that is not
        // modified is the caller's to replace, by selecting a program).
        if (modified.load (std::memory_order_relaxed) && ! detached.load (std::memory_order_relaxed))
        {
            index.store (0, std::memory_order_relaxed);
            detached.store (true, std::memory_order_relaxed);
            setOrigin ({});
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
juce::String PresetManager::writeFile (const juce::File& file, const std::string& text, bool followSymlinks, FileStamp* written) const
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
#else
    // The attribute alone is asked (see above), only to say what is wrong.
    if (isMarkedReadOnly (target))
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
    // The temporary file's: it becomes the target. Asked after the move, it could be another instance's later file,
    // and that change would never be seen.
    const auto stamp = stampOf (tmp.getFile());
    if (! tmp.overwriteTargetFileWithTemporary())
        return errorFor (file, "The file could not be replaced");
    if (written != nullptr)
        *written = stamp;
    if (afterWriteHook)
        afterWriteHook();
    return {};
}

juce::String PresetManager::refusedLink (const juce::File& file, bool followSymlinks) const
{
    if (! isLinkFile (file))
        return {};
    if (! followSymlinks) // found by a session's name, or User
        return errorFor (file, "The file is a link: not saved");
    // A session names a bank of the Banks folder and resolveBankFile refuses a link there.
    if (file.getParentDirectory() == getLocations().banks())
        return errorFor (file, "Songs cannot open a bank through a link in the Banks folder: choose another file name");
    return {};
}

juce::String PresetManager::writeBankFile (const juce::File& file, const std::string& text, bool followSymlinks, FileStamp* written) const
{
    if (auto e = refusedLink (file, followSymlinks); e.isNotEmpty())
        return e;
    return writeFile (file, text, followSymlinks, written);
}

bool PresetManager::isShownBankFile (const juce::File& file, const juce::File& shown)
{
    return shown != juce::File() && (file == shown || isSameFilePath (file, shown));
}

juce::String PresetManager::refusedOverShownBank (const juce::File& file, const juce::String& what, const juce::String& instead) const
{
    juce::File shown;
    juce::String name;
    {
        const juce::ScopedLock sl (lock);
        if (status == BankStatus::User)
        {
            shown = shownBankFile;
            name = bank.name;
        }
    }
    if (! isShownBankFile (file, shown))
    {
        // User's file also while another bank is shown or there is no file yet: only a slot of it is ever written.
        if (isUserBankFile (file))
            return "\"" + file.getFileName() + "\" is the file of your User bank: " + what + " would replace all its programs. Choose another name.";
        return {};
    }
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
        if (! detached.load (std::memory_order_relaxed))
            return {}; // R6: a program in a slot stays there, with its name and changed mark; the file is a copy
        current.name = sanitiseName (p.meta.name);
        modified.store (false, std::memory_order_relaxed);
    }
    notifyHost(); // the program's name and state changed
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

juce::String PresetManager::loadBankFile (const juce::File& chosen)
{
    const bool user = isUserBankFile (chosen);
    const auto file = user ? userBankFile() : chosen; // User by any spelling is User: songs find it by that name
    auto r = readBank (file, ! user);
    if (r.state != FileState::Ok)
        return r.error;
    dropPendingRequests(); // R32: the bank switch and its first program replace the sound; once, before both
    switchBank (std::move (r.bank), file, r.stamp, true);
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
    if (bankStatus() == BankStatus::User)
        refreshUserBank(); // the copy holds what the bank's file holds now, also another instance's programs (R44)
    Bank b;
    juce::File shown;
    {
        const juce::ScopedLock sl (lock);
        if (status == BankStatus::User)
            shown = shownBankFile;
        b = bank; // the stored programs: never the current, unsaved changes
    }
    // A copy written onto the bank's own file would leave the name shown different from the file's.
    if (isShownBankFile (file, shown))
        return "That is the file of the bank shown. Choose another file name for the copy.";
    if (auto e = refusedOverShownBank (file, "a copy of another bank", {}); e.isNotEmpty())
        return e;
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

juce::String PresetManager::showStoredBank (Bank&& b, const juce::File& file, bool foundByName, const FileStamp& stamp, int slot,
                                            std::uint32_t restoresSeen, std::optional<std::uint32_t> generationSeen)
{
    {
        // One scope under both locks: a state saved meanwhile sees the old bank with the old link, name and
        // flag, or the new bank with the new ones, never half of each.
        const juce::ScopedLock w (writer);
        const juce::ScopedLock sl (lock);
        if (restores.load (std::memory_order_acquire) != restoresSeen)
            return restoredMeanwhile (file); // the restored session's bank (also a pending one), link and name stay
        if (generationSeen.has_value() && *generationSeen != generation)
            return "The bank changed while it was being written.";
        if (file == userBankFile())
            holdUserBank (b, stamp);
        showBankLocked (std::move (b), file, foundByName, stamp);
        const auto& stored = bank.programs[static_cast<size_t> (slot)];
        setCurrent (slot, stored.meta, false, false, stored); // `lock` is re-entrant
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
                                       "Choose another name, or use \"Save\" to store this program in a slot.");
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
    FileStamp stamp;
    if (auto e = writeBankFile (file, text, true, &stamp); e.isNotEmpty())
        return e; // nothing changed
    return showStoredBank (std::move (asRead), file, false, stamp, slot, seen);
}

juce::String PresetManager::storeSlot (const StoreRequest& request, int& storedIn, bool* replaced)
{
    jassert (onMessageThread());
    auto [p, seen, refused] = captureForSave (request.expectedEpoch); // see restores; no file I/O under `writer`
    if (refused)
        return kProgramChangedNothingSaved;
    p.meta.name = sanitiseName (request.name.isNotEmpty() ? request.name : p.meta.name);

    const bool intoShown = request.file == juce::File();
    bool user = ! intoShown && isUserBankFile (request.file);
    juce::File file;
    bool follow = true;
    std::optional<Bank> memory;       // written back when the file has gone
    std::optional<std::uint32_t> gen; // the bank shown must still be this one when it is replaced
    std::optional<Program> own;       // R41
    {
        const juce::ScopedLock sl (lock);
        if (intoShown)
        {
            // The program changed since the capture (a host's restore on its own thread, which can also leave no user bank
            // shown): nothing is written and the refusal says so, never a factory error about a bank the click did not see.
            if (request.expectedEpoch.has_value() && *request.expectedEpoch != epoch.load (std::memory_order_acquire))
                return kProgramChangedNothingSaved;
            if (status != BankStatus::User)
                return "Factory programs cannot be changed. Use Save to keep your version as your own program.";
            user = userShownLocked();
            file = shownBankFile;
            follow = ! bankFoundByName;
            memory = bank;
            gen = generation;
            if (! detached.load (std::memory_order_relaxed) && index.load (std::memory_order_relaxed) == request.slot)
                own = origin;
        }
        else if (user)
        {
            file = userBankFile();
            follow = false;
            memory = userBank.bank; // without a file so far: 64 empty slots
        }
        else
            file = request.file;
    }
    if (file == juce::File())
        return "The bank has no file.";

    // R43: the file as it is now, one slot of it replaced. Another instance may have stored into it since.
    if (auto e = refusedLink (file, follow); e.isNotEmpty())
    {
        refreshUserBank(); // as for a file that cannot be read, below: it may have become a link just now
        return e;
    }
    auto now = readBank (file, follow);
    if (now.state == FileState::Unreadable || (now.state == FileState::Absent && ! memory.has_value()))
    {
        if (user)
            refreshUserBank(); // the editor learns that User cannot be read (R45)
        return now.error;
    }
    auto updated = now.state == FileState::Ok ? std::move (now.bank) : *memory;
    const int slot = request.nextEmpty ? nextEmptySlot (updated, request.slot) : request.slot;
    if (slot < 0)
    {
        refreshUserBank();
        return kUserBankFull;
    }
    auto& target = updated.programs[static_cast<size_t> (slot)];
    const bool wasEmpty = isEmptyProgram (schema, target);
    if (request.over != StoreOver::Anything && ! wasEmpty)
    {
        // Shown: what the caller's question named, never the bank in memory, which a refresh may have changed since.
        const auto& allowed = request.over == StoreOver::OwnVersion ? own : request.shown;
        if (! allowed.has_value() || ! sameProgramVersion (schema, *allowed, target))
        {
            refreshUserBank(); // what sits there is shown now, for the question that follows
            return kSlotHoldsAnother;
        }
    }
    target = std::move (p);
    std::string text;
    Bank asRead;
    if (auto e = bankAsWritten (updated, file, text, asRead); e.isNotEmpty())
        return e;
    FileStamp stamp;
    if (auto e = writeBankFile (file, text, follow, &stamp); e.isNotEmpty())
        return e; // memory unchanged: the slot still holds what the file holds
    if (auto e = showStoredBank (std::move (asRead), file, ! follow, stamp, slot, seen, gen); e.isNotEmpty())
        return e;
    storedIn = slot;
    if (replaced != nullptr)
        *replaced = ! wasEmpty;
    return {};
}

juce::String PresetManager::storeInBankFile (const juce::File& file, int slot, const juce::String& name, std::optional<std::uint32_t> expectedEpoch,
                                             StoreOver over, const std::optional<Program>& shown)
{
    if (slot < 0 || slot >= bankSize())
        return "No such slot.";
    if (file == juce::File())
        return "No file was given.";
    int storedIn = -1;
    return storeSlot ({ file, slot, false, over, name, expectedEpoch, shown }, storedIn);
}

juce::String PresetManager::storeInBank (int i, const juce::String& name, std::optional<std::uint32_t> expectedEpoch, StoreOver over,
                                         const std::optional<Program>& shown, bool* replaced)
{
    if (i < 0 || i >= bankSize())
        return "No such slot.";
    int storedIn = -1;
    return storeSlot ({ juce::File(), i, false, over, name, expectedEpoch, shown }, storedIn, replaced);
}

juce::String PresetManager::storeInUser (int& slot, const juce::String& name, std::optional<std::uint32_t> expectedEpoch)
{
    if (slot < -1 || slot >= bankSize())
        return "No such slot.";
    return storeSlot ({ userBankFile(), std::max (0, slot), true, StoreOver::Anything, name, expectedEpoch, {} }, slot);
}

juce::String PresetManager::replaceInUser (int slot, const std::optional<Program>& shown, const juce::String& name,
                                           std::optional<std::uint32_t> expectedEpoch, bool* replaced)
{
    if (slot < 0 || slot >= bankSize())
        return "No such slot.";
    int storedIn = -1;
    return storeSlot ({ userBankFile(), slot, false, StoreOver::Shown, name, expectedEpoch, shown }, storedIn, replaced);
}

juce::String PresetManager::renameProgram (int i, const juce::String& name)
{
    // Any thread, no lock held here; takes `lock` only, never `writer` (see renameSlot). Also a refused rename
    // tells the host: it shows the name it was given until it asks again (R20).
    bool bankChanged = false;
    auto result = renameSlot (i, name, bankChanged);
    notifyHost();
    if (bankChanged)
        broadcastIfMessageThread();
    return result;
}

juce::String PresetManager::renameSlot (int i, const juce::String& name, bool& bankChanged)
{
    if (i < 0 || i >= bankSize())
        return "No such slot.";
    const auto n = sanitiseName (name);
    Bank memory;
    Generations seen;
    std::uint32_t serial = 0;
    juce::File file;
    bool followSymlinks = true, user = false;
    std::optional<Program> own; // the version the current program is, when it is linked to this slot
    {
        const juce::ScopedLock sl (lock);
        if (status != BankStatus::User)
            return "Factory programs cannot be renamed."; // the factory bank never changes
        memory = bank;
        seen = { generation, userBank.generation };
        file = shownBankFile;
        followSymlinks = ! bankFoundByName;
        user = userShownLocked();
        serial = originSerial;
        if (! detached.load (std::memory_order_relaxed) && i == index.load (std::memory_order_relaxed))
            own = origin;
    }
    if (file == juce::File())
        return "The bank has no file.";
    // R43: the file as it is now; its slot keeps its sound and gets the name.
    if (auto e = refusedLink (file, followSymlinks); e.isNotEmpty())
        return e;
    auto now = readBank (file, followSymlinks);
    if (now.state == FileState::Unreadable)
        return now.error;
    // The new name is meant for the program shown there. Another instance's is not renamed: it is shown instead.
    if (now.state == FileState::Ok
        && ! sameProgramVersion (schema, memory.programs[static_cast<size_t> (i)], now.bank.programs[static_cast<size_t> (i)]))
    {
        bankChanged = takeIn (file, user, std::move (now), seen).any();
        return kRenameSlotHoldsAnother;
    }
    auto updated = now.state == FileState::Ok ? std::move (now.bank) : memory;
    auto& target = updated.programs[static_cast<size_t> (i)];
    if (user && isEmptyProgram (schema, target))
        return "There is no program in " + positionName (i) + " to rename."; // a name would make a program of an empty slot
    const bool ownVersion = own.has_value() && sameProgramVersion (schema, *own, target);
    if (user)
        memory.name = updated.name; // its file may hold another name than the one shown: no difference
    const bool otherSlotsMoved = toJson (schema, updated) != toJson (schema, memory);
    target.meta.name = n;
    FileStamp stamp;
    if (auto e = writeBankFile (file, toJson (schema, updated), followSymlinks, &stamp); e.isNotEmpty())
        return e; // nothing renamed
    {
        // The slot and the current program's name change in one scope under `lock`, which a state save also
        // holds while it reads the bank, the link and the name (createSessionInfo): it sees both renamed or
        // neither. Never under `writer`: a host may call this on its own thread while holding a lock of its own
        // that the message thread, applying a program under `writer`, waits for in a parameter callback. A
        // restore meanwhile advanced the generation: then nothing is renamed in memory.
        const juce::ScopedLock sl (lock);
        if (seen.shown != generation || shownBankFile != file)
            return "The bank changed while it was being written.";
        // This slot only, and the old stamp when others changed too: those are the message thread's to take in (R44).
        bank.programs[static_cast<size_t> (i)] = target;
        ++generation;
        if (! otherSlotsMoved)
            shownStamp = stamp;
        if (user)
        {
            userBank.bank.programs[static_cast<size_t> (i)] = target;
            userBank.held = true;
            userBank.state = UserBankState::Ready;
            userBank.error.clear();
            ++userBank.generation;
            if (! otherSlotsMoved)
                userBank.stamp = stamp;
        }
        if (! detached.load (std::memory_order_relaxed) && i == index.load (std::memory_order_relaxed))
        {
            current.name = n;
            if (serial == originSerial && ownVersion && origin.has_value())
                origin->meta.name = n; // R41: a rename made here is not another version
        }
    }
    bankChanged = true;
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
        reference = shownBankFile.getParentDirectory() == locations.banks() ? shownBankFile.getFileName() : juce::String(); // a plain name, never a path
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
    bool namesUserBank = false;
    juce::String reference, displayName;

    if (info.isValid() && info.hasType (kInfoType))
    {
        slot = json::parseBoundedInt (info.getProperty ("program", 0).toString().toStdString(), -1, bankSize() - 1, 0);
        meta.name = sanitiseName (info.getProperty ("name", "Untitled").toString());
        meta.category = sanitiseText (info.getProperty ("category", "").toString(), kMaxCategoryChars);
        meta.author = sanitiseText (info.getProperty ("author", "").toString(), kMaxAuthorChars);
        wasModified = parseFlag (info.getProperty ("modified", true), true);
        namesUserBank = info.getProperty ("bankKind", "factory").toString() == "user";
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
    if (! namesUserBank && slot >= 0 && meta.name != factory.programs[static_cast<size_t> (slot)].meta.name)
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
        shownBankFile = juce::File();
        bankFoundByName = false;
        status = namesUserBank ? BankStatus::Pending : BankStatus::Factory;
        bankReference = namesUserBank ? reference : juce::String();
        bankDisplayName = namesUserBank ? displayName : juce::String();
        setCurrent (slot, meta, wasModified, slot < 0, {}); // no origin until the bank is read (R41); `lock` is re-entrant: setCurrent's own scope nests in this one
        queuedProgram.store (-1, std::memory_order_relaxed);
        epoch.fetch_add (1, std::memory_order_acq_rel);
    }
    if (namesUserBank)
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
    Bank loaded;
    FileStamp stamp;
    bool ok = false;
    const auto& extension = schema.instrument().bankExtension;
    auto file = folder.getChildFile (isSafeBankFileName (reference, extension) ? reference : juce::String());
    const bool user = file == userBankFile();
    if (user)
    {
        // R28: User without a file is an empty User bank, not a missing one.
        refreshBank (file, true, true); // told below, with the session's own change
        const juce::ScopedLock sl (lock);
        ok = userBank.state != UserBankState::Unreadable;
        loaded = userBank.bank;
        stamp = userBank.stamp;
    }
    else if (file = resolveBankFile (folder, reference, extension); file != juce::File())
    {
        auto r = readBank (file, false);
        ok = r.state == FileState::Ok;
        loaded = std::move (r.bank);
        stamp = r.stamp;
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
            if (ok)
            {
                showBankLocked (std::move (loaded), file, true, stamp);
                const int slot = index.load (std::memory_order_relaxed);
                if (! modified.load (std::memory_order_relaxed) && ! detached.load (std::memory_order_relaxed) && slot >= 0
                    && slot < bankSize() && applying.load (std::memory_order_acquire) == 0)
                    slotProgram = bank.programs[static_cast<size_t> (slot)]; // a copy: a host rename changes names under `lock` only
            }
            else
            {
                // Not found (or unreadable, or refused): the restored sound and its name stay, but it
                // belongs to no slot; the factory bank is shown, and the bar says the bank is missing.
                ++generation;
                status = BankStatus::Missing;
                bank = factory;
                index.store (0, std::memory_order_relaxed);
                detached.store (true, std::memory_order_relaxed);
            }
        }
        // Outside `lock` (table comparisons parse; host threads read names under it), under `writer`: nothing else
        // writes the parameters or the tables meanwhile. The epoch does not advance: the program is not replaced.
        const auto match = slotProgram.has_value() ? compareSoundWith (*slotProgram) : SoundMatch::Unknown;
        if (! ok || match == SoundMatch::Different)
            modified.store (true, std::memory_order_relaxed);
        else if (match == SoundMatch::Same)
        {
            const juce::ScopedLock sl (lock);
            setOrigin (std::move (slotProgram)); // R41: the slot holds this song's program
        }
    }
    notifyHost();
    broadcaster.sendSynchronousChangeMessage();
}
} // namespace vs::presets
