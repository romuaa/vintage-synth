#pragma once

// Preset manager: the current bank, program and "modified" state, file load/save, applying
// programs and tones to the parameters, MIDI Program Change requests and the host program list.
// Generic over the instrument (PresetModel.h Schema and Instrument). Nothing here runs on the
// audio thread; the audio thread is reached only through ApplyGate (atomics).
//
// Threads:
//   - Every write of parameters (applying a program or tone, a state restore) runs under one
//     mutex, writerLock(), and inside a hold of the ApplyGate. The mutex is never taken on the
//     audio thread. Holding it across a host's get/setStateInformation makes a saved state never
//     half an apply, and a restore never interleave with an apply on another thread.
//   - Files are read and written on the message thread only, never from setStateInformation
//     (hosts call it on any thread): a session names its user bank, and the bank is looked up and
//     read later by pollRequests() on the message thread (a timer calls it). The sound restored
//     from a session never depends on the bank file.
//   - Names, the bank and the flags can be read from any thread (copies, under a small lock).
//
// Patch tables (an instrument whose Instrument has validateTable; docs/architecture.md 8.8): each
// tone has an optional table, held here as validated, canonical text lines. Applying a program or
// tone, setTable and a state restore replace tables inside the same ApplyGate hold as the
// parameters, and hand each changed table to the TableSink the instrument supplied (which compiles
// and publishes it for the audio thread). A table that does not validate never gets that far: a file
// is rejected whole, a session gives that part an empty table and an error (tableError) for the
// editor. Instruments without tables: all of this is inert (no state child, no sink call).
//
// User files live under <documents>/Exitium/<product>/{Programs,Tones,Banks}/. Directories are
// created by the first save into them, never earlier, and nothing is ever written anywhere else
// (a save writes exactly the file it is given, through a temporary file next to it; a file that exists
// and is read-only is refused, never replaced: on macOS and Linux before anything is written, on Windows where
// the system refuses to replace it). All three
// directories are overridable (Locations), so tests never touch the real user directory.
// A session stores its user bank as a plain file name inside Banks/ (never a path); a bank
// loaded from elsewhere is used, but a session saved with it reports it as not found later.

#include "common/presets/ApplyGate.h"
#include "common/presets/PresetFormat.h"
#include "common/presets/PresetModel.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace vs::presets
{
/** What a save that names the program it expects (an `expectedEpoch`, see PresetManager::programEpoch) returns when
    another program is current by the time it captures the sound: nothing was written (docs/ui/save-design.md, R25
    made exact). The editor shows it as R25's message. */
inline constexpr const char* kProgramChangedNothingSaved = "The program changed; nothing was saved.";

/** The child of a session's state tree that holds the tables (createTablesInfo). */
inline constexpr const char* kTablesInfoType = "Tables";

struct Locations
{
    juce::File root; // contains Programs/, Tones/, Banks/
    juce::File programs() const { return root.getChildFile ("Programs"); }
    juce::File tones() const { return root.getChildFile ("Tones"); }
    juce::File banks() const { return root.getChildFile ("Banks"); }
    /** <user documents>/Exitium/<product>: nothing is created. */
    static Locations userDefault (const juce::String& product);
};

/** A table made ready for the audio thread by TableSink::prepareTable (the sink's own type). */
struct PreparedTable
{
    virtual ~PreparedTable() = default;
};

/** The instrument's side of a table change, in two steps so that nothing that can fail or allocate runs
    inside the ApplyGate hold.
      prepareTable   BEFORE the hold, on the message thread or a host's state thread: builds whatever the
                     audio thread will use (B-Side: the compiled program) from validated lines (empty =
                     no table). May allocate; may throw or return nullptr when the table cannot be used,
                     in which case the table counts as rejected (an empty table and an error).
      publishTable   INSIDE the hold and under writerLock(): hands the prepared table over. Must not
                     allocate, wait, take the manager's locks or fail. The audio thread never calls either. */
class TableSink
{
public:
    virtual ~TableSink() = default;
    virtual std::unique_ptr<PreparedTable> prepareTable (int tone, const std::vector<std::string>& lines) = 0;
    virtual void publishTable (int tone, PreparedTable& prepared) noexcept = 0;
    /** The prepared "no table", ready in advance (used when a table is rejected). */
    virtual PreparedTable& emptyTable (int tone) noexcept = 0;
};

enum class BankStatus
{
    Factory, // the built-in bank
    User,    // a user bank file, loaded
    Pending, // a session named a user bank; it is looked up on the message thread soon
    Missing  // a session named a user bank that could not be loaded: the factory bank is shown
};

class PresetManager final : private juce::Timer, private juce::AudioProcessorParameter::Listener
{
public:
    /** The bank the instrument starts with is `factoryBank`: read-only; user banks are files. */
    PresetManager (juce::AudioProcessorValueTreeState& state, Schema schema, Bank factoryBank, ApplyGate& gate,
                   Locations locations, std::unique_ptr<TableSink> tableSink = nullptr);
    ~PresetManager() override;

    const Schema& getSchema() const noexcept { return schema; }
    int bankSize() const noexcept { return schema.bankSize(); }
    ApplyGate& getGate() noexcept { return gate; }
    void setLocations (Locations l);
    Locations getLocations() const;
    /** Serialises every parameter write (applies and state restores) and state saves. Never take it
        on the audio thread, and never while holding anything that the message thread waits for. */
    juce::CriticalSection& writerLock() noexcept { return writer; }

    // ---- State (any thread; text values are copies) ----
    /** The slot the HOST sees as current: the slot of a program the host asked for from another thread
        (requestProgram) and pollRequests() has not applied yet, else linkedIndex(). For the host's
        getCurrentProgram only. Never for "what am I editing or saving" nor for stepping to the next or previous
        program (R32: they step from linkedIndex()): while a request is queued, the name, sound and modified flag
        are still those of the program in linkedIndex() (docs/ui/save-design.md, R31). A program that is in
        no slot (detached, see isDetached) reports slot 0: the host program list needs an index. */
    int currentIndex() const noexcept;
    /** The slot the current sound is linked to: the applied program's slot, ignoring a queued host request
        (R31). For the save flow (Save in place, the Save window's "your bank" slot and its "will replace"
        text), Init's slot, next and previous (R32) and the editor's displays of the current program (position,
        the grid's mark), which pair it with currentName() and isModified(). Changes only when a program is applied, stored
        or restored, or when the sound leaves its slot (then 0). Meaningful only while ! isDetached(). One atomic load; any thread. */
    int linkedIndex() const noexcept { return index.load (std::memory_order_relaxed); }
    /** True when the sound belongs to no slot of the bank shown (docs/architecture.md 6b.6): after loading or
        saving a program file, after Init in the factory bank, after a changed sound was kept across a bank
        switch (setBank), for a session restored in the factory bank whose name is not that slot's, and when a
        session's bank was not found. Saved as program -1. */
    bool isDetached() const noexcept { return detached.load (std::memory_order_relaxed); }
    juce::String currentName() const;
    juce::String currentCategory() const;
    juce::String currentAuthor() const;
    bool isModified() const noexcept { return modified.load (std::memory_order_relaxed); }
    juce::String bankName() const;
    /** The name of the bank whose programs the grid shows: the user's bank while it is shown, else "Factory". Unlike
        bankName() it is never the name a session gave to a bank that is still pending or was not found (R28: the grid
        shows the factory programs then). A copy under the manager's small lock. */
    juce::String gridBankName() const;
    bool isFactoryBank() const;
    BankStatus bankStatus() const;
    /** The file of the user bank shown (status User); juce::File() in the factory bank and while a session's bank is
        pending or missing. A copy under the manager's small lock; message thread or any non-audio thread. */
    juce::File bankFile() const;
    /** The stored name of a slot of the bank shown, in every bank and also for the current slot (the current
        program's own name is currentName()). */
    juce::String programName (int index) const;
    juce::String positionName (int slot) const { return schema.instrument().positionName (slot); }
    /** The stored metadata of a slot of the bank that is shown (a copy; any thread), also for the current
        slot: the factory bank never shows anything but the factory programs. A slot out of range gives an
        empty Meta (no name). */
    Meta slotMeta (int slot) const;
    /** Changes whenever the bank shown changes (another bank, a stored or renamed program, a session's bank
        resolved): a view that caches slotMeta refreshes when it differs from the value it saw. Any thread. */
    std::uint32_t bankGeneration() const;
    /** Advances whenever the current program is REPLACED or its link to a slot is changed by something other than a
        save: choosing a program (the grid, the bar, a host or MIDI program change), Init, loading a program file, a
        bank switch (setBank, so also loading a bank file) and a session restore (withParametersHeld and
        restoreSessionInfo, any thread). Always advanced while `writer` is held, so a save that captures the sound
        under `writer` compares it exactly (the `expectedEpoch` of the save functions). restoreSessionInfo and setBank
        advance it last, in their one scope under the manager's small lock: restoreSessionInfo's replaces the bank, the
        link, the current name and meta and the modified flag; setBank's replaces the bank and (for a changed sound) the
        link, not the name or meta. The rule for callers: read this value FIRST, then the bank, link, names and flags it guards; then a
        program replaced between the reads leaves the caller with the old value and its save or discard is refused,
        never applied to names of another program. The Save window and the discard question read it first. It does
        NOT advance for an edit of a parameter, for loading a tone file or a table, for a save that keeps the program current
        (storeInBank, storeInBankFile, createBankFile, saveProgramFile, saveBankCopy, saveToneFile), for a rename,
        nor when a pending session bank is found or reported missing (the sound stays; see resolvePendingBank). The
        Save window and the discard question remember it and give up when it differs (R25). One atomic load: any
        thread except that nothing on the audio thread uses it. */
    std::uint32_t programEpoch() const noexcept { return epoch.load (std::memory_order_acquire); }
    /** The stored value (plain, in the parameter's own unit) of schema parameter `paramIndex` in a slot of the
        bank that is shown; NaN if the slot or index is out of range. For display only (the Browser marks
        a tone that a Whole-mode program does not play); a copy, any thread. */
    float slotValue (int slot, int paramIndex) const;

    // ---- Selecting and applying (message thread) ----
    // R32, the later action wins: everything here that replaces the program on the editor's or the user's behalf
    // (selectProgram, selectNext, selectPrevious, initialise, loadProgramFile, loadBankFile, showFactoryBankFirstProgram)
    // drops what is waiting for the next pollRequests(): a host program request queued from another thread
    // (requestProgram) and a MIDI Program Change the audio thread received and the poll has not applied yet (the gate's
    // takeMidiProgram). Both are dropped at one point (dropPendingRequests), once, right before the replacement starts,
    // also when it begins with a bank switch (a bank file, the Browser's "Factory"), and only when it does replace the
    // program: a request or Program Change stored after that moment, even while the program is still being applied,
    // stays and the next poll applies it. What drops nothing: a call out of range, a failed load, a discard question
    // answered "keep" (the action never runs), a save, a tone, a bank switch that keeps a changed sound (setBank alone;
    // a request still queued then is applied by its number in the bank shown). The poll's own applies and a host's
    // request on the message thread are the host's, not the user's: they drop no MIDI Program Change, and the poll
    // drops nothing. The host is told the new program (getCurrentProgram reads currentIndex()).
    /** Loads program `index` of the current bank into the instrument: the user's or the editor's choice (R32). False if
        out of range. The host is always told (the host's own request, which it knows already, goes through
        requestProgram). */
    bool selectProgram (int index);
    /** Step from linkedIndex(), the slot the editor shows, never from a queued host request (R32). */
    bool selectNext() { return selectProgram ((linkedIndex() + 1) % bankSize()); }
    bool selectPrevious() { return selectProgram ((linkedIndex() + bankSize() - 1) % bankSize()); }
    /** All parameters at their defaults, named "Init"; the program counts as modified. In a user bank it keeps
        its slot (Save stores the blank program there); in the factory bank it belongs to no slot (isDetached).
        Drops a queued host request and a pending MIDI Program Change (R32). */
    void initialise();
    /** The Browser's "Factory" for a sound that is not changed: the factory bank is shown and its first program loaded,
        in one action that drops a queued host request and a pending MIDI Program Change once, before the bank switch
        (R32). A changed sound that is kept is setBank alone (nothing is dropped). */
    void showFactoryBankFirstProgram();
    /** The host's setCurrentProgram. On the message thread it is applied at once and drops an older request queued
        from another thread (the newer, direct one wins); a pending MIDI Program Change is left alone (it is not the
        user's action) and the next poll applies it. On any other thread it is queued for pollRequests(): one
        atomic store, nothing else (a host may call it on the audio thread); a later request replaces it. */
    void requestProgram (int index);

    // ---- Files (message thread). Each returns an empty string on success, else a message. ----
    // `expectedEpoch` (the saves that capture the current sound): the programEpoch() the caller's choice belongs to
    // (the Save window's, R25). It is compared in the same `writer` scope that captures the sound; when another
    // program is current, nothing is written and the message is kProgramChangedNothingSaved. Empty: not checked.
    // A host may restore a session on another thread while a save writes its file. saveProgramFile,
    // createBankFile, storeInBankFile and storeInBank then still write the file, but change nothing else: the
    // bank (also a pending one), link, name and flag stay as the restore set them, and the message says that
    // the file was written but a session was restored meanwhile. That is the one case where a message follows
    // a file that was written. What a save changes in the manager changes in one step for a state saved on any
    // thread (under writerLock() and the manager's lock together).
    /** True for the message of a save whose file was written while a session was restored (nothing else changed). */
    static bool isRestoredMeanwhile (const juce::String& message);
    /** The file's program becomes the current one, unmodified and in no slot (isDetached). Drops a queued host request
        and a pending MIDI Program Change (R32) when the file is loaded, not when it cannot be. */
    juce::String loadProgramFile (const juce::File& file);
    /** Writes the current program. Afterwards it is the file's program: in no slot, unmodified, named `name`
        (or the program's own name), and the host is told (its current program is 0 now). The bank shown and
        the slot it came from are unchanged. */
    juce::String saveProgramFile (const juce::File& file, const juce::String& name = {}, std::optional<std::uint32_t> expectedEpoch = {});
    juce::String loadToneFile (const juce::File& file, int part);
    juce::String saveToneFile (const juce::File& file, int part, const juce::String& name = {}, std::optional<std::uint32_t> expectedEpoch = {});
    /** The file's bank is shown and its first program loaded. Drops a queued host request and a pending MIDI Program
        Change (R32) once, before the bank switch, when the file is loaded, not when it cannot be. */
    juce::String loadBankFile (const juce::File& file);
    /** Writes a copy of the bank shown: its 64 STORED programs (not the current, unsaved changes), named `name`
        in the file if given. Changes nothing else: not the bank shown, its name, the link, the current name,
        the modified flag or bankGeneration. Refused onto the file of the user bank shown (that is Save). It does
        not capture the current sound, so it names no program it expects. */
    juce::String saveBankCopy (const juce::File& file, const juce::String& name = {});
    /** Whether a save onto `file` writes the file of the user bank shown (`shown`: bankFile(), juce::File() when
        none is): the same path, or the same existing file reached through links or another spelling. */
    static bool isShownBankFile (const juce::File& file, const juce::File& shown);
    /** Writes a new bank file named `name` (or after the file): the current sound in `slot`, named `storedName`
        if given (else its own name), Init programs in the other slots. Afterwards that file is the bank shown
        (a user bank) and the program is linked to `slot`, unmodified. Nothing changes if the file cannot be
        written. The bank shown after this, storeInBankFile and storeInBank is the file as it reads back (the
        parameters that are not part of a program at their defaults), bit for bit. Refused onto the file of the user
        bank shown (it would replace all its programs), as are saveProgramFile and saveToneFile (a link can lead one
        there). */
    juce::String createBankFile (const juce::File& file, const juce::String& name, int slot, const juce::String& storedName = {},
                                 std::optional<std::uint32_t> expectedEpoch = {});
    /** Stores the current sound into `slot` of the bank file `file` (read with the strict reader and the size
        cap; a file that is not a bank of this instrument is refused and nothing changes) and writes it back
        atomically. Afterwards that file is the bank shown and the program is linked to `slot`, unmodified. */
    juce::String storeInBankFile (const juce::File& file, int slot, const juce::String& name = {}, std::optional<std::uint32_t> expectedEpoch = {});
    /** Stores the current sound (named `name` if given) into slot `index` of the current user bank and writes
        the bank file at once. In the factory bank it is refused (the factory bank is never written). If the
        file cannot be written nothing changes (and the message says why). */
    juce::String storeInBank (int index, const juce::String& name = {}, std::optional<std::uint32_t> expectedEpoch = {});
    /** Renames slot `index` of the current user bank (written to the bank file at once; if that fails nothing
        changes) and the current program's name if it is linked to that slot. In the factory bank (also while
        a session's bank is pending or missing) it changes nothing and says so: a host cannot rename factory
        programs. The host is told afterwards also when the rename is refused (it shows the name it was given
        until it asks again). Any thread: it takes the manager's small lock only, never writerLock(), so a host
        that calls it while holding a lock of its own cannot deadlock with an apply on the message thread. */
    juce::String renameProgram (int index, const juce::String& name);

    /** Loads a program from in-memory values. slot < 0: the program belongs to no slot (detached). */
    void applyProgram (const Program& program, int slot, bool markModified, bool tellHost = true);
    void applyTone (const Tone& tone, int part);
    /** Puts tone `sourceTone` of the stored program in `slot` of the bank that is shown into part `targetPart`:
        applyTone (toneOf (schema, program, sourceTone), targetPart). Message thread. Returns "" on success,
        else the reason (nothing changed). */
    juce::String applyToneFromSlot (int slot, int sourceTone, int targetPart);
    /** The current sound, name and tables. Both take writerLock() (so the sound is never half a state restore
        or an apply): any thread but the audio thread, and never while holding anything the message thread
        waits for (as writerLock()). */
    Program captureProgram() const;
    Tone captureTone (int part) const;
    /** Replaces the bank shown (no sound change). userFile: the bank's file, or juce::File() for the factory
        bank. A changed (modified) sound that is kept becomes unlinked (isDetached): it is not stored in any slot
        of the new bank. A caller that does not keep the sound selects a program afterwards. Takes `writer` (then
        `lock`): never call it while holding `lock`. */
    void setBank (Bank bank, const juce::File& userFile);

    // ---- Requests from other threads; call regularly on the message thread (a timer does) ----
    /** Applies a queued host or MIDI program request and resolves a session's user bank. */
    void pollRequests();

    // ---- Session state (host state blob; call both under writerLock()) ----
    juce::ValueTree createSessionInfo() const;
    /** The session's tables: a child "Tables" with one text property per tone (the tone key, e.g.
        "lower"): the lines, verbatim, joined by LF. An invalid tree for an instrument without tables. */
    juce::ValueTree createTablesInfo() const;
    /** One tone's table, checked and prepared, ready to commit. */
    struct TableUpdate
    {
        int tone = 0;
        std::vector<std::string> lines;          // verbatim
        juce::String error;
        std::shared_ptr<PreparedTable> prepared; // from the sink; null for no table or a rejected one
    };
    /** The tables of a session, checked and prepared, ready to commit: one update per tone (empty for an
        instrument without tables). */
    struct PreparedTables
    {
        std::vector<TableUpdate> items;
    };
    /** Does the checking and preparing of a session's tables (any thread, no locks, no I/O).
        `info` may be invalid (a session without tables: every tone gets no table). Never throws; an
        unusable table becomes "no table" plus an error. Do this before withParametersHeld. */
    PreparedTables prepareTablesInfo (const juce::ValueTree& info) const;
    /** Replaces every tone's table with the prepared ones. Only inside withParametersHeld's `restore`. */
    void restoreTables (PreparedTables&& prepared);
    /** After the parameters were restored by the caller. `info` may be invalid (state saved before
        presets existed). Any thread; does no file I/O (the bank is resolved by pollRequests()). */
    void restoreSessionInfo (const juce::ValueTree& info);
    /** Tells the host and the bar about a restore; call after releasing writerLock() (a host
        callback must not run while another thread may be waiting for that lock). */
    void sessionRestored();
    /** Runs `restore` (which replaces the parameter values) under writerLock() with the audio
        thread holding its parameter values. */
    void withParametersHeld (const std::function<void()>& restore);

    // ---- Patch tables (any thread; only for an instrument with tables, else empty and inert) ----
    bool hasTables() const noexcept { return schema.instrument().hasTables(); }
    /** The table of tone `part`: validated lines exactly as given (empty = no table). */
    std::vector<std::string> currentTable (int part) const;
    /** The table of tone `part` and its generation (see tableGeneration), read together under the manager's
        lock, so the two always belong to each other even while a host restores state on another thread.
        Any thread except the audio thread (it takes a lock and copies). Out of range: empty and 0. */
    std::vector<std::string> currentTable (int part, std::uint32_t& tableGen) const;
    /** Changes whenever tone `part`'s table is replaced: by a program, a tone, setTable, Init or a session
        restore, also when the new lines equal the old ones. Always 0 for an instrument without tables or a
        part out of range. One atomic load: any thread (docs/architecture.md 9.9.1). */
    std::uint32_t tableGeneration (int part) const noexcept;
    /** Whether the stored program in `slot` of the bank that is shown has a table for tone `tone` (as
        slotValue: the stored program, also for the current slot). False out of range or for an instrument
        without tables. Any thread except the audio thread (under the manager's lock). */
    bool slotHasTable (int slot, int tone) const;
    /** Why the part has no table although the session saved one ("" = nothing wrong). Set by a state
        restore, cleared by the next apply or setTable that replaces that part's table. */
    juce::String tableError (int part) const;
    /** Replaces tone `part`'s table (message thread; the editor's way in). Returns "" on success;
        otherwise the message, and nothing changed. The lines are kept verbatim. A table is program
        content: the program counts as modified unless the canonical form is unchanged. The host is told
        that non-parameter state changed when the text changed. */
    juce::String setTable (int part, const std::vector<std::string>& lines);

    // ---- Observers (message thread) ----
    juce::ChangeBroadcaster& changes() noexcept { return broadcaster; }
    /** Test hook: whether the last apply got the audio thread's acknowledgement. */
    bool lastApplyWasAcknowledged() const noexcept { return lastAcknowledged.load (std::memory_order_relaxed); }

    /** Test hook: whether the poll timer runs (it is started by the constructor, on any thread). */
    bool isPolling() const noexcept { return isTimerRunning(); }

    /** Test hook (nothing in the plugin sets it): called by every save that captures the current sound right before
        it takes `writer` for the capture, on the thread of the save. A test restores a session from there (on
        another thread, joined) to reach the moment a host's restore can come between a caller's own check and the
        capture. Empty: one test of an empty function per such save. */
    void setBeforeCaptureHookForTest (std::function<void()> hook) { beforeCaptureHook = std::move (hook); }

    /** Test hook (nothing in the plugin sets it): called by every save that captured the current sound right after it
        released `writer`, on the thread of the save. A test restores a session from there to reach the moment between
        the capture and the save's own check of the bank. Empty: one test of an empty function per such save. */
    void setAfterCaptureHookForTest (std::function<void()> hook) { afterCaptureHook = std::move (hook); }

    /** Test hook (message thread; nothing in the plugin sets it): called right after a save has written its
        file, before the manager takes in what the save changes. A test restores a session from there to reach
        the moment a host's restore can come between the two. Empty: one test of an empty function per
        written file, never on the audio thread. */
    void setAfterWriteHookForTest (std::function<void()> hook) { afterWriteHook = std::move (hook); }

    static constexpr int kPollMs = 30;

private:
    // juce::AudioProcessorParameter::Listener (any thread: atomics only)
    void parameterValueChanged (int parameterIndex, float newValue) override;
    void parameterGestureChanged (int, bool) override {}
    void timerCallback() override { pollRequests(); }

    /** Validates `lines` and has the sink prepare them; on failure the lines are empty and `error` says why (prefixed by `context`). */
    TableUpdate prepareTable (int tone, const std::vector<std::string>& lines, const juce::String& context) const;
    /** Writes the parameters and commits the tables. False when it stopped because a whole replacement nested in one
        of its notifications advanced `replacements` (R35): then no table was committed and the caller links nothing. */
    bool applyIndices (const std::vector<int>& indices, const std::vector<float>& values, std::vector<TableUpdate>* tableUpdates = nullptr);
    /** Stores and publishes the tables, inside a gate hold and under writer. Swaps the updates' contents
        with the held ones (the old tables are freed by whoever destroys `updates`, after the hold) and
        calls the sink's publishTable: nothing in here allocates, copies a string or can throw. */
    void commitTables (std::vector<TableUpdate>& updates) noexcept;
    juce::String partLabel (int tone) const;
    /** True if the two tables are the same (identical lines, or the same canonical form). */
    bool sameTable (const std::vector<std::string>& a, const std::vector<std::string>& b) const;
    /** R36 (docs/ui/save-design.md): true when the current sound is not `stored` (a slot's program): a parameter a
        program stores differs by more than 2^-16 of the larger magnitude of its range ends, or a table differs in
        canonical form. False when it cannot be compared (a restored or stored table did not check out). Names, category
        and author do not count. Call with `writer` held and `lock` not held (tables are parsed). Message thread. */
    bool soundDiffersFrom (const Program& stored) const;
    /** Tells the host that state that is not a parameter changed (message thread only: a call from another thread is skipped). */
    void notifyNonParameterState();
    void resyncLastValues();
    void notifyHost();
    void broadcastIfMessageThread();
    void setCurrent (int slot, const Meta& meta, bool nowModified, bool nowDetached);
    void resolvePendingBank();
    /** selectProgram without R32's drop: the host's own apply on the message thread (requestProgram) and the callers
        that dropped already. */
    bool applySlot (int slot, bool tellHost) { return applyTaken ([slot] { return slot; }, true, tellHost); }
    /** R34: under `writer` (then `lock`), takes a slot from `take` and applies that slot's program from the bank in force,
        in one scope. `endsWait`: a pending session bank is given up for the factory bank shown (a choice by the user or
        by the host on the message thread); otherwise (the poll) nothing is taken or applied while it is pending. A
        missing bank's report ends either way. False if nothing was applied. Host and bar are told after `writer`. */
    bool applyTaken (const std::function<int()>& take, bool endsWait, bool tellHost);
    /** applyProgram's work, `writer` held by the caller: tables prepared, counters advanced, parameters written,
        linked (not when a nested whole replacement stopped it, R35). */
    void applyHeld (const Program& program, int slot, bool markModified);
    /** Forgets a host request queued before now (one atomic exchange). Message thread. */
    void dropQueuedRequest() noexcept { queuedProgram.exchange (-1, std::memory_order_acq_rel); }
    /** R32's single drop point: forgets a queued host request and a MIDI Program Change the audio thread posted and the
        poll has not taken (the gate's takeMidiProgram, the same exchange the poll does on this thread; the audio thread
        only ever stores). Message thread, right before an action that replaces the program on the user's behalf; what
        is stored after it stays for the next poll. */
    void dropPendingRequests() noexcept
    {
        dropQueuedRequest();
        gate.takeMidiProgram();
    }
    static bool onMessageThread() noexcept { return juce::MessageManager::existsAndIsCurrentThread(); }
    /** The one place a user file is written (temporary file, then renamed over it). A symbolic link is written
        through, or refused with followSymlinks false (R37, resolveSaveTarget). */
    juce::String writeFile (const juce::File& file, const std::string& text, bool followSymlinks = true) const;
    /** writeFile for a bank file: also refused onto a link directly in the Banks folder, which no song can
        open (R37). Every write of a bank goes through here. */
    juce::String writeBankFile (const juce::File& file, const std::string& text, bool followSymlinks = true) const;
    /** `text`: the file `b` is written as; `asRead`: what this instrument's reader makes of that text, i.e. what a
        reload of the file shows (the bank in memory after a store is always that, R2). Message if it would not read back. */
    juce::String bankAsWritten (const Bank& b, const juce::File& file, std::string& text, Bank& asRead) const;
    /** `b` (already written to `file`) becomes the bank shown, and the program is linked to `slot` (named as that
        slot), unmodified: all of it in one scope under `writer` and `lock`, and only if no state was restored since
        `restoresSeen` (else nothing changes and the message says so). */
    juce::String showUserBank (Bank&& b, const juce::File& file, int slot, std::uint32_t restoresSeen);
    /** The message of a save whose file was written while a session was restored: nothing else changed. */
    static juce::String restoredMeanwhile (const juce::File& file);
    /** "" unless `file` is the file of the user bank shown (also through a link or another spelling), else the
        refusal of a save that would replace that file whole: `what` names the save, `instead` what to do. Takes
        `lock` for the copy of the file and name only. */
    juce::String refusedOverShownBank (const juce::File& file, const juce::String& what, const juce::String& instead) const;
    /** captureProgram for a caller that holds `writer`. */
    Program captureHeld() const;
    /** What a save writes and the restore counter it follows, read in one `writer` scope (see restores). `refused`:
        the program current then was not the expected one (nothing was captured; nothing may be written). */
    struct Captured
    {
        Program program;
        std::uint32_t restoresSeen = 0;
        bool refused = false;
    };
    Captured captureForSave (std::optional<std::uint32_t> expectedEpoch) const;
    /** renameProgram without telling anyone (it tells the host whatever the outcome). */
    juce::String renameSlot (int slot, const juce::String& name);

    juce::AudioProcessorValueTreeState& apvts;
    Schema schema;
    Bank factory;
    ApplyGate& gate;

    std::vector<juce::RangedAudioParameter*> params;   // by schema index
    std::vector<std::atomic<float>*> raw;              // by schema index
    std::vector<int> processorIndexToSpec;
    std::unique_ptr<std::atomic<float>[]> lastNormalised; // by schema index
    std::atomic<int> applying { 0 };                   // writes in progress (nested): not user edits
    std::atomic<bool> modified { false }, detached { false }, resolvePending { false };
    std::atomic<int> index { 0 };
    // A host's program request from another thread (requestProgram: one store), -1 for none. Taken by pollRequests.
    // Dropped by a user's replacement (dropPendingRequests, R32), before its apply, and by a host's request on the
    // message thread, before its apply. Also dropped by a session restore, but not before the sound is replaced:
    // restoreSessionInfo clears it in the restore's second step, after the parameters were replaced
    // (withParametersHeld), so a request stored while a restore replaces the parameters is dropped by it (R31).
    std::atomic<int> queuedProgram { -1 };
    std::atomic<bool> lastAcknowledged { true };
    // Advanced (under `writer`) by everything that replaces the sound or the bank, link, name and flag from
    // another thread: a host's state restore, i.e. withParametersHeld and restoreSessionInfo. A save reads it and
    // captures the program in one `writer` scope (captureForSave: the file then holds wholly one sound, and the
    // value read is the one that sound followed) and, after writing its file, changes the manager only if it is
    // unchanged.
    // (Program requests from other threads are queued and applied on the message thread, so they cannot come
    // between; a rename from a host thread only renames a slot and advances `generation` (under `lock` only),
    // which storeInBank and renameProgram check.)
    std::atomic<std::uint32_t> restores { 0 };
    // Advanced wherever the current program is replaced (see programEpoch()): applyProgram, setBank, and the two
    // restore steps, so on any thread a host calls on; always under `writer`, so captureForSave compares it exactly.
    // restoreSessionInfo and setBank advance it as the last write of their single `lock` scope that replaces what
    // readers see: both bank, status, userBankFile, bankReference, generation, index and detached (setBank: index and
    // detached only for a changed, linked sound); restoreSessionInfo also bankDisplayName, current, modified and
    // queuedProgram. applyHeld advances it first: it and every reader run on the message thread.
    // Read on the message thread. Never touched by the audio thread.
    std::atomic<std::uint32_t> epoch { 0 };
    // R35: advanced by every replacement of the whole sound (applyHeld, withParametersHeld). Guarded by `writer` alone.
    std::uint32_t replacements = 0;

    mutable juce::CriticalSection writer; // serialises parameter writers (see writerLock()); also taken by the captures
    mutable juce::CriticalSection lock; // names, bank, locations and tables: host threads read them
    Locations locations;
    Bank bank;
    BankStatus status = BankStatus::Factory;
    juce::File userBankFile;         // status User
    bool bankFoundByName = false;    // userBankFile was found by a session's name: its link is not followed (R37)
    juce::String bankReference;  // status Pending / Missing: the file name the session named
    juce::String bankDisplayName; // status Pending / Missing: the bank's name as the session had it
    std::uint32_t generation = 0; // bumped by every bank change: a stale lookup result is dropped
    Meta current;

    std::unique_ptr<TableSink> sink;
    std::vector<std::vector<std::string>> tables; // by tone (lock); empty vectors for an instrument without tables
    std::vector<juce::String> tableErrors;        // by tone (lock)
    // By tone; bumped under `lock` by commitTables, so currentTable (part, gen) reads lines and generation as one.
    // Sized numTones() for every instrument (stays 0 without tables). Made in the constructor, never resized.
    std::unique_ptr<std::atomic<std::uint32_t>[]> tableGenerations;
    int numTableGenerations = 0;

    std::function<void()> afterWriteHook;    // setAfterWriteHookForTest
    std::function<void()> beforeCaptureHook; // setBeforeCaptureHookForTest
    std::function<void()> afterCaptureHook;  // setAfterCaptureHookForTest

    juce::ChangeBroadcaster broadcaster;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetManager)
};
} // namespace vs::presets
