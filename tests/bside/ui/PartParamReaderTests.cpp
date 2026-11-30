// PartParamReader (ui/PageSupport.h): one part's parameters from the editor's mirror equal the processor's own read of them
// (PartParamBinding::read, what the engine gets), field by field, for defaults and for random parameter sets of both parts.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "bside/ui/PageSupport.h"

#include <random>

using namespace bs::itest;

namespace
{
/** Names the first differing field, or an empty string. */
std::string firstDifference (const bs::PartParams& a, const bs::PartParams& b)
{
#define BS_CMP_FLOAT(member, id, name, mn, mx, def, kind) \
    if (std::memcmp (&a.member, &b.member, sizeof (float)) != 0) \
        return id;
#define BS_CMP_INT(member, id, name, mn, mx, def, kind) \
    if (a.member != b.member) \
        return id;
#define BS_CMP_CHOICE(member, id, name, labels, def) \
    if (a.member != b.member) \
        return id;
    BS_PART_PARAMS (BS_CMP_FLOAT, BS_CMP_CHOICE, BS_CMP_INT)
#undef BS_CMP_FLOAT
#undef BS_CMP_INT
#undef BS_CMP_CHOICE
    return {};
}
} // namespace

TEST_CASE ("PartParamReader: the mirror's parameters equal the processor's own read, for both parts", "[ui][editor][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    bs::PartParamBinding binding[2];
    binding[0].bind (rig.proc.getState(), bs::kLowerPrefix);
    binding[1].bind (rig.proc.getState(), bs::kUpperPrefix);
    bs::ui::PartParamReader reader[2] { { rig.editor->getMirror(), 0 }, { rig.editor->getMirror(), 1 } };

    std::mt19937 rng (11);
    std::uniform_real_distribution<float> uni (0.0f, 1.0f);
    for (int round = 0; round < 40; ++round)
    {
        if (round > 0)
            for (int i = 0; i < rig.editor->getMirror().size(); ++i)
                hostWrite (rig.editor->getMirror().parameter (i), round == 1 ? 0.0f : (round == 2 ? 1.0f : uni (rng)));
        rig.tick();
        for (int part = 0; part < 2; ++part)
        {
            bs::PartParams engine;
            binding[part].read (engine);
            INFO ("round " << round << " part " << part << " field " << firstDifference (reader[part].read(), engine));
            CHECK (firstDifference (reader[part].read(), engine).empty());
        }
    }
}
