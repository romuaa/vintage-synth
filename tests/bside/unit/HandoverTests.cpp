// The hand-over of a compiled patch program to the audio thread (docs/architecture.md 8.6.7,
// program/ProgramHandover.h): single-thread behaviour and a two-thread stress test. The version that
// also checks "parameters and table are one consistent set" through the real ApplyGate is in
// tests/bside/integration/TablePresetTests.cpp.
#include <catch2/catch_test_macros.hpp>

#include "bside/program/ProgramHandover.h"
#include "../../support/ThreadJoiner.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <thread>

using namespace vs::bside::program;

namespace
{
/** A program whose every command carries `tag`: a copy that mixes two programs shows two tags. */
Program stamped (std::uint32_t tag)
{
    Program p = emptyProgram();
    p.numCmds = kMaxCommands;
    for (auto& c : p.cmds)
    {
        c.op = static_cast<std::uint8_t> (tag);
        c.u0 = static_cast<std::uint8_t> (tag >> 8);
        c.a = static_cast<std::int16_t> (tag);
        c.b = static_cast<std::int16_t> (tag >> 16);
        c.c = static_cast<std::int16_t> (tag * 7u);
    }
    return p;
}

/** The tag of a stamped program (0 for the initial empty program), or -1 if its commands do not all
    agree (a torn or mixed copy). */
long long tagOf (const Program& p)
{
    if (p == emptyProgram())
        return 0;
    const auto& c0 = p.cmds[0];
    const std::uint32_t tag = static_cast<std::uint32_t> (c0.op) | static_cast<std::uint32_t> (c0.u0) << 8
                              | static_cast<std::uint32_t> (static_cast<std::uint16_t> (c0.b)) << 16;
    const Program expected = stamped (tag);
    return std::memcmp (&expected, &p, sizeof (Program)) == 0 ? static_cast<long long> (tag) : -1;
}
} // namespace

TEST_CASE ("handover: starts with the empty program, published and in use", "[bside][handover]")
{
    auto h = std::make_unique<ProgramHandover>();
    CHECK (h->inUse() == emptyProgram());
    CHECK (h->inUseGeneration() == 0);
    CHECK (h->publishes() == 0);
    const Program* p = h->beginAcquire();
    REQUIRE (p != nullptr);
    CHECK (*p == emptyProgram());
    h->commit();
    CHECK (h->inUse() == emptyProgram());
}

TEST_CASE ("handover: a published program becomes the one in use at the next commit, not before", "[bside][handover]")
{
    auto h = std::make_unique<ProgramHandover>();
    h->publish (stamped (11));
    CHECK (h->publishes() == 1);
    CHECK (tagOf (h->inUse()) == 0); // still the empty program
    CHECK (h->inUse() == emptyProgram());

    const Program* p = h->beginAcquire();
    REQUIRE (p != nullptr);
    CHECK (tagOf (*p) == 11);
    CHECK (h->inUse() == emptyProgram()); // claimed, not committed
    h->commit();
    CHECK (tagOf (h->inUse()) == 11);
    CHECK (h->inUseGeneration() == 1);

    // Nothing new: the same table again, commit changes nothing.
    p = h->beginAcquire();
    REQUIRE (p != nullptr);
    CHECK (p == &h->inUse());
    h->commit();
    CHECK (tagOf (h->inUse()) == 11);
}

TEST_CASE ("handover: an aborted read keeps the previous table", "[bside][handover]")
{
    auto h = std::make_unique<ProgramHandover>();
    h->publish (stamped (1));
    REQUIRE (h->beginAcquire() != nullptr);
    h->commit();
    h->publish (stamped (2));
    REQUIRE (h->beginAcquire() != nullptr);
    h->abort(); // a hold began: the block keeps the old parameters and the old table
    CHECK (tagOf (h->inUse()) == 1);
    REQUIRE (h->beginAcquire() != nullptr); // the next block gets the newer one
    h->commit();
    CHECK (tagOf (h->inUse()) == 2);
    h->abort(); // abort without a claim is harmless
    h->commit();
    CHECK (tagOf (h->inUse()) == 2);
}

TEST_CASE ("handover: the buffer in use and a claimed buffer are never overwritten, however often the writer publishes", "[bside][handover]")
{
    auto h = std::make_unique<ProgramHandover>();
    h->publish (stamped (100));
    REQUIRE (h->beginAcquire() != nullptr);
    h->commit();
    const Program* inUse = &h->inUse();

    // Publish many times with no audio activity: the in-use buffer keeps its bytes.
    for (std::uint32_t i = 0; i < 50; ++i)
    {
        h->publish (stamped (200 + i));
        REQUIRE (tagOf (*inUse) == 100);
        REQUIRE (&h->inUse() == inUse);
    }
    // Claim the newest, then publish more: the claimed buffer keeps its bytes too, and so does the one in use.
    const Program* claimed = h->beginAcquire();
    REQUIRE (claimed != nullptr);
    const auto claimedTag = tagOf (*claimed);
    REQUIRE (claimedTag == 249);
    for (std::uint32_t i = 0; i < 50; ++i)
    {
        h->publish (stamped (300 + i));
        REQUIRE (tagOf (*claimed) == claimedTag);
        REQUIRE (tagOf (*inUse) == 100);
    }
    h->commit();
    CHECK (&h->inUse() == claimed);
    for (std::uint32_t i = 0; i < 50; ++i)
    {
        h->publish (stamped (400 + i));
        REQUIRE (tagOf (h->inUse()) == claimedTag);
    }
}

TEST_CASE ("handover: with the writer publishing flat out, the reader only ever sees whole programs, in order", "[bside][handover][threads][slow][serial]")
{
    auto h = std::make_unique<ProgramHandover>();
    std::atomic<bool> stop { false };
    std::atomic<std::int64_t> written { 0 }; // 64-bit: the writer may publish for as long as the time limit
    std::thread writer ([&] {
        std::uint32_t tag = 1;
        while (! stop.load (std::memory_order_relaxed))
        {
            h->publish (stamped (tag));
            written.fetch_add (1, std::memory_order_release);
            ++tag;
            if ((tag & 63u) == 0u)
                std::this_thread::yield();
        }
    });

    vs::tsupport::ThreadJoiner writerGuard { stop, writer }; // joins the writer on every way out of the test

    // Scheduling: the test never assumes the writer got its turn. The reader first waits for the writer's first
    // publish, then reads for at least 1.5 s (sustained concurrency) and on until the writer has published more than
    // kMinWrites programs and the reader has done more than kMinReads reads; the time limit ends a stuck test with a
    // failure and a message, not a hang.
    using Clock = std::chrono::steady_clock;
    constexpr std::int64_t kMinReads = 1000, kMinWrites = 1000;
    constexpr auto kMinDuration = std::chrono::milliseconds (1500);
    constexpr auto kLimit = std::chrono::seconds (10);
    const auto deadline = Clock::now() + kLimit;
    bool timedOut = false;
    while (written.load (std::memory_order_acquire) == 0 && ! timedOut)
    {
        std::this_thread::yield();
        timedOut = Clock::now() > deadline;
    }

    std::int64_t torn = 0, reads = 0, regressions = 0, failedClaims = 0;
    long long lastTag = 0;
    const auto start = Clock::now();
    while (! timedOut && (Clock::now() - start < kMinDuration || reads <= kMinReads || written.load() <= kMinWrites))
    {
        if (Clock::now() > deadline)
        {
            timedOut = true;
            break;
        }
        const Program* p = h->beginAcquire();
        if (p == nullptr)
        {
            ++failedClaims;
            continue;
        }
        // Read the claimed program while the writer goes on, as the block does at note-on.
        const long long first = tagOf (*p);
        std::this_thread::yield();
        const long long second = tagOf (*p);
        if (first < 0 || second != first)
            ++torn;
        if (((reads++) & 3) != 0)
        {
            h->commit();
            const long long t = tagOf (h->inUse());
            if (t < 0)
                ++torn;
            if (t != 0 && t < lastTag)
                ++regressions;
            if (t > 0)
                lastTag = t;
        }
        else
            h->abort();
    }
    stop = true;
    writer.join(); // the guard does the same if an exception gets here first, and does nothing once the thread is joined
    INFO ("reads " << reads << ", failed claims " << failedClaims << ", writer published " << written.load() << ", limit "
                   << kLimit.count() << " s");
    // The checks that catch a defect come first, so a defect is reported as that also when the time limit was hit.
    CHECK (torn == 0);
    CHECK (regressions == 0);
    if (timedOut)
        FAIL ("the writer and the reader did not both make enough progress within the time limit (a scheduling problem or a stuck test): reads "
              << reads << " of " << kMinReads + 1 << ", writer published " << written.load() << " of " << kMinWrites + 1
              << (written.load() == 0 ? " (the writer never ran)" : ""));
    // No check on reads or written: they are the loop's exit condition. What can fail here: the time-limit FAIL (the writer
    // or the reader made too little progress), torn == 0 (a claimed program with mixed tags, or one that changed while
    // claimed) and regressions == 0 (the program in use went back to an older tag).
}
