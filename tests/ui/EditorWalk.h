#pragma once

// Walks the whole component tree of Vintage's editor (every page, both parts). Test only. The
// instrument-free part (forEachVisible, typeNameOf, classNameOf) is tests/support/ui/ComponentWalk.h.

#include "../support/ui/ComponentWalk.h"
#include "EditorRig.h"

#include <vector>

namespace vs::itest
{
/** Every page and part the editor shows, in rail order: { page index, edited part }. */
inline std::vector<std::pair<int, int>> allPages()
{
    return { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 2, 0 }, { 2, 1 }, { 3, 0 }, { 4, 0 }, { 5, 0 }, { 6, 0 } };
}

/** Selects a page the way the rail does and lets the editor catch up. */
inline void showPage (EditorRig& rig, int page, int part)
{
    rig.editor->selectPage (page, part);
    rig.tick();
    rig.tick();
}
} // namespace vs::itest
