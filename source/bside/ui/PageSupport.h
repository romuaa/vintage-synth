#pragma once

// What B-Side's pages share (docs/architecture.md 9.9): the services every part page receives, the base class that
// subscribes a page to the parameters its display rules read, and the neutral placeholder that stands where a later
// step draws a picture. Message thread only.

#include "bside/params/PartParamList.h"
#include "bside/ui/TableDrafts.h"
#include "common/params/Mappings.h"
#include "common/engine/UiFeed.h"
#include "common/presets/PresetManager.h"
#include "common/ui/controls/BoundComponent.h"
#include "common/ui/controls/Panel.h"
#include "common/ui/PaintFonts.h"

#include <array>
#include <functional>
#include <initializer_list>
#include <vector>

namespace bs::ui
{
/** "lower." or "upper.". */
inline juce::String prefixOf (int part) { return part == 0 ? "lower." : "upper."; }

/** Everything a part page may need beyond the control context (the pages of later steps read it; no page changes the
    signature of its constructor, because BSideEditor.cpp is not edited after E1c). Owned by the editor. */
struct PageServices
{
    vs::presets::PresetManager& presets;
    TableDrafts& drafts;
    const vs::UiFeed& feed;
    /** Shows a page for a part as the rail and the part switch do (page index as BSidePage, part 0 or 1; writes UI state).
        Set by BSideEditor. The table text editor (E6) uses it for Cmd/Ctrl + 1 ... 7, which it must handle itself. */
    std::function<void (int page, int part)> selectPage;
};

/** One part's parameters as the editor's mirror holds them, converted as the engine reads them (PartParamBinding::read:
    physical values, a non-finite or out-of-range value made safe): what the pictures of E3, E4, E5 and E7 compute from.
    Built once per page (the indices), read on a mirror tick; message thread. Tested against the processor's own read. */
class PartParamReader
{
public:
    PartParamReader (vs::ui::ParamMirror& mirrorToRead, int part) : mirror (mirrorToRead)
    {
        const auto prefix = prefixOf (part);
        int k = 0;
#define BS_PR_INDEX(member, id, ...) index[static_cast<size_t> (k++)] = mirror.indexOf (prefix + id);
        BS_PART_PARAMS (BS_PR_INDEX, BS_PR_INDEX, BS_PR_INDEX)
#undef BS_PR_INDEX
    }

    PartParams read() const noexcept
    {
        PartParams out;
        int k = 0;
        const auto raw = [this, &k] {
            const int i = index[static_cast<size_t> (k++)];
            return mirror.parameter (i).convertFrom0to1 (mirror.value (i));
        };
#define BS_PR_FLOAT(member, id, name, mn, mx, def, kind) out.member = vs::map::sanitiseParam (raw(), mn, mx, def);
#define BS_PR_INT(member, id, name, mn, mx, def, kind) out.member = vs::map::sanitiseIndex (raw(), mn, mx, def);
#define BS_PR_CHOICE(member, id, name, labels, def) out.member = vs::map::sanitiseIndex (raw(), 0, static_cast<int> (labels.size()) - 1, def);
        BS_PART_PARAMS (BS_PR_FLOAT, BS_PR_CHOICE, BS_PR_INT)
#undef BS_PR_FLOAT
#undef BS_PR_INT
#undef BS_PR_CHOICE
        return out;
    }

private:
    vs::ui::ParamMirror& mirror;
    std::array<int, kPartParamCount> index {};
};

/** The page content area: 1360 x 784 less the rail, the top bar and the help line. */
inline constexpr int kPageWidth = vs::ui::metrics::kDesignWidth - vs::ui::metrics::kRail;
inline constexpr int kPageHeight = vs::ui::metrics::kDesignHeight - vs::ui::metrics::kTopBar - vs::ui::metrics::kHelpLine;

/** Ends the open gesture of every bound control below `root`. */
inline void cancelAllBelow (juce::Component& root)
{
    for (auto* child : root.getChildren())
    {
        if (auto* bound = dynamic_cast<vs::ui::BoundComponent*> (child))
            bound->cancelInteraction();
        cancelAllBelow (*child);
    }
}

/** A page: a component that follows some parameters to show its display-only rules (inactive controls, captions). */
class PageBase : public juce::Component, public vs::ui::InteractiveContent, protected vs::ui::ParamMirror::Listener
{
public:
    PageBase (vs::ui::UiContext& context, int partIndex) : ctx (context), part (partIndex) {}
    ~PageBase() override { ctx.mirror.unsubscribe (this); }
    int getPart() const noexcept { return part; }
    void cancelInteraction() override { cancelAllBelow (*this); }
    void paint (juce::Graphics& g) override { g.fillAll (vs::ui::colour (vs::ui::Tok::BgWindow)); }

protected:
    /** Mirror index of a parameter, subscribed (call from the constructor). */
    int watch (const juce::String& paramId)
    {
        const int index = ctx.mirror.indexOf (paramId);
        jassert (index >= 0);
        ctx.mirror.subscribe (index, this);
        return index;
    }
    /** The choice or step shown now by the mirror, of `count`. */
    int stepOf (int mirrorIndex, int count) const noexcept { return vs::ui::model::stepIndex (ctx.mirror.value (mirrorIndex), count); }
    void mirrorChanged (int, bool valueChanged) override
    {
        if (valueChanged)
            updateStates();
    }
    /** The display-only rules (9.3.9): called after a watched parameter changed, and once by the page's constructor. */
    virtual void updateStates() {}

    vs::ui::UiContext& ctx;
    int part;
};

/** A neutral box with a caption where a later step draws a picture or places a component (E1c). Not a control: no
    mouse, no focus, hidden from accessibility. */
class PicturePlaceholder : public juce::Component
{
public:
    PicturePlaceholder (const vs::ui::Theme& theme, const juce::String& captionText, const juce::String& name)
        : font (theme.font (vs::ui::metrics::kText)), caption (captionText)
    {
        setTitle (name);
        setInterceptsMouseClicks (false, false);
        setAccessible (false);
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (vs::ui::colour (vs::ui::Tok::BgTrack));
        g.fillRoundedRectangle (r, vs::ui::metrics::kRadiusControl);
        g.setColour (vs::ui::colour (vs::ui::Tok::TextDisabled));
        g.setFont (font);
        g.drawText (caption, r.reduced (8.0f), juce::Justification::centred, true);
    }

private:
    juce::Font font;
    juce::String caption;
};
} // namespace bs::ui
