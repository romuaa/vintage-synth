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
    dialog). A dialog does not want the focus for Tab's sake, so it wants it from here on; it gives that up in focusLost(). */
inline void focusSurface (juce::Component& surface)
{
    if (! surface.isShowing())
        return;
    surface.setWantsKeyboardFocus (true);
    surface.grabKeyboardFocus();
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
} // namespace vs::ui
