#pragma once

// B-Side's editor pages (docs/architecture.md 9.9.2), in rail order. JUCE-free: the processor uses the
// names to save the editor's UI state by name (9.1.3).

#include <array>

namespace bs::ui
{
enum class BSidePage
{
    Oscillators, // part pages
    Filter,
    Table,
    Play, // global pages
    ArpSeq,
    Effects,
    Browser
};

inline constexpr std::array<const char*, 7> kBSidePageNames { "oscillators", "filter", "table", "play", "arpseq", "effects", "browser" };
} // namespace bs::ui
