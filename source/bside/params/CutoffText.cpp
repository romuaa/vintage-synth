#include "bside/params/CutoffText.h"

// E1c: nothing to compile yet. E2 puts the text functions of CutoffParameter here (docs/architecture.md 9.9.5).
namespace bs
{
static_assert (std::atomic<const std::atomic<float>*>::is_always_lock_free, "the cutoff text is read from any thread");
} // namespace bs
