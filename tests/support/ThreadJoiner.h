// Test helper: stops and joins a worker thread on every way out of a test scope.
//
// A joinable std::thread that is destroyed (for example by an exception from the code under test, or by a failed
// REQUIRE) ends the process. Put the guard right after the thread is started; it sets the stop flag and joins.
// Joining the thread yourself earlier is fine: the guard then does nothing.
#pragma once

#include <atomic>
#include <thread>

namespace vs::tsupport
{
class ThreadJoiner
{
public:
    ThreadJoiner (std::atomic<bool>& stopFlagToSet, std::thread& workerToJoin) noexcept : stopFlag (stopFlagToSet), worker (workerToJoin) {}
    ~ThreadJoiner()
    {
        stopFlag = true;
        if (worker.joinable())
            worker.join();
    }
    ThreadJoiner (const ThreadJoiner&) = delete;
    ThreadJoiner& operator= (const ThreadJoiner&) = delete;

private:
    std::atomic<bool>& stopFlag;
    std::thread& worker;
};
} // namespace vs::tsupport
