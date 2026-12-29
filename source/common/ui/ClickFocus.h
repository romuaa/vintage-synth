#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Where the keyboard focus goes on a mouse click (task T-28: the space bar belongs to the host unless a text field has the
    focus). A control that uses the space bar never takes the focus from a click: it sets
    setMouseClickGrabsKeyboardFocus (false), keeps wanting the focus (Tab reaches it, and then space or Return activates it)
    and calls focusSurfaceOf (*this) in mouseDown. The click still takes the focus off whatever had it (an open text field
    closes, a slider stops taking the arrows), and Esc still reaches the dialog or popover around the control. */
namespace vs::ui
{
/** Gives the focus to `surface` itself: something that does not use the space bar (the editor, the output popover, a
    dialog). A dialog does not want the focus for Tab's sake, so it wants it from here on, if it got it; it gives that up in
    focusLost(). (It does not get it while the plugin window is without the system's focus.) */
inline void focusSurface (juce::Component& surface)
{
    if (! surface.isShowing())
        return;
    const bool wantedIt = surface.getWantsKeyboardFocus();
    surface.setWantsKeyboardFocus (true);
    surface.grabKeyboardFocus();
    if (! wantedIt && ! surface.hasKeyboardFocus (false))
        surface.setWantsKeyboardFocus (false);
}

/** focusSurface() on the nearest parent of `c` that takes the focus (the popover, the editor) or keeps it inside (a dialog). */
inline void focusSurfaceOf (juce::Component& c)
{
    for (auto* p = c.getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (p->getWantsKeyboardFocus() || p->isKeyboardFocusContainer())
        {
            focusSurface (*p);
            return;
        }
}

/** For mouseDown of an empty area whose first control uses the space bar (the page rail). JUCE offers a click there to that
    control, which refuses it, so an open text field elsewhere would stay open. As with every other empty area, the focus
    stays where it is when it is inside the area. */
inline void focusSurfaceUnlessInside (juce::Component& area)
{
    if (! area.hasKeyboardFocus (true))
        focusSurfaceOf (area);
}
} // namespace vs::ui
