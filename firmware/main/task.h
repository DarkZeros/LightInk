#pragma once

#include <atomic>
#include <functional>
#include <future>

// Asks a long running job to end early. The job reads it only when it is awake anyway,
// and each read also runs the owner's check (e.g. a touch poll), so nothing has to wake
// the chip just to look for a cancel. Once true it stays true
class Cancel {
public:
    Cancel() = default;
    explicit Cancel(std::function<bool()> check) : mCheck(std::move(check)) {}

    explicit operator bool() const {
        if (!mCancelled && mCheck && mCheck())
            mCancelled = true;
        return mCancelled;
    }
    void set() { mCancelled = true; }

private:
    mutable std::atomic<bool> mCancelled{false};
    std::function<bool()> mCheck;
};

namespace Task {
// Runs the job in a thread of its own, get() waits for its end. Not inline: std::async
// compiles its ~600 bytes again for each lambda it is given
[[gnu::noinline]] inline std::future<void> run(std::function<void()> job) {
    return std::async(std::launch::async, std::move(job));
}
} // namespace Task
