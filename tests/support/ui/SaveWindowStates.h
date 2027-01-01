#pragma once

// A Save window in each of its states (docs/ui/user-bank-design.md, section 3) without making the files that lead to it:
// the question is made up and handed over as a reopened window's. For tests that sweep the window's controls and texts.

#include "common/presets/PresetActions.h"

namespace vs::tsupport
{
inline presets::PresetActions::SaveChoices saveChoicesFor (ui::model::SaveAsk ask, const presets::PresetManager& pm)
{
    presets::PresetActions::SaveChoices c;
    auto held = presets::makeInitProgram (pm.getSchema());
    held.meta.name = "Old Pad";
    c.question.ask = ask;
    c.epoch = pm.programEpoch();
    if (ask == ui::model::SaveAsk::OtherVersion)
    {
        c.question.slot = 10;
        c.question.place = { "B3", true, "User" };
        c.question.held = held;
    }
    else if (ask == ui::model::SaveAsk::Full)
        c.question.programs = std::make_shared<std::vector<presets::Program>> (static_cast<size_t> (pm.bankSize()), held);
    else if (ask == ui::model::SaveAsk::Unreadable)
        c.question.error = "User.vsbank: not a bank file.";
    return c;
}

inline constexpr ui::model::SaveAsk kSaveAsks[] { ui::model::SaveAsk::NewProgram, ui::model::SaveAsk::OtherVersion, ui::model::SaveAsk::Full,
                                                  ui::model::SaveAsk::Unreadable };
inline const char* nameOf (ui::model::SaveAsk ask)
{
    switch (ask)
    {
        case ui::model::SaveAsk::NewProgram: return "a new program";
        case ui::model::SaveAsk::OtherVersion: return "another version";
        case ui::model::SaveAsk::Full: return "User is full";
        case ui::model::SaveAsk::Unreadable: break;
    }
    return "User cannot be read";
}
} // namespace vs::tsupport
