#pragma once

// The port's stand-in for the C# tools' CancellationToken: a shared flag a
// background job (HiresJob) sets, checked at the pipeline's steps.

#include <atomic>
#include <stdexcept>

namespace skynet::upscale {

/// The work was cancelled (the C# OperationCanceledException).
class Cancelled : public std::runtime_error {
public:
    Cancelled() : std::runtime_error("cancelled") {}
};

/// Throws Cancelled when `cancel` is set (null: never).
inline void throw_if_cancelled(const std::atomic<bool>* cancel) {
    if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) {
        throw Cancelled();
    }
}

}  // namespace skynet::upscale
