#pragma once

// The X error handler a host would install, for test processes that open real windows on Linux (T-27).
//
// On Linux the tests run side by side on ONE virtual display (`xvfb-run -a ctest --parallel`). JUCE installs its own
// X error handler only in a standalone app; in a plugin the handler is the host's, and a test process plays the host.
// Without one, Xlib's default handler prints "X Error of failed request" and exits the process on any error.
//
// The error that ended tests: whenever a window takes the focus, JUCE asks the server which window has the focus
// (XGetInputFocus) and then walks that window's parents (XQueryTree, XWindowSystem::isParentWindowOf). On a shared
// display the focused window can belong to ANOTHER test process, and that process can destroy it between the two
// requests: XQueryTree then fails with BadWindow. JUCE handles the failed walk (a result of 0 at every XQueryTree
// call); only the default handler turns it into an exit.
//
// So this handler ignores exactly that error, BadWindow on XQueryTree, and passes every other error to the handler it
// replaced (the default one: print and exit), as before. Installed once per process; elsewhere than Linux it does nothing.
// No X headers here: their macros (None, Bool, Status, ...) would collide with JUCE and the tests in every file that
// includes a rig. The two codes are fixed by the X11 protocol and the event layout by Xlib's public ABI (X11/Xlib.h).

#if defined(__linux__)
 #include <dlfcn.h>
#endif

namespace vs::tsupport
{
#if defined(__linux__)
namespace sharedDisplayDetail
{
struct XErrorEventAbi // XErrorEvent of X11/Xlib.h
{
    int type;
    void* display;
    unsigned long resourceid;
    unsigned long serial;
    unsigned char error_code;
    unsigned char request_code;
    unsigned char minor_code;
};
using Handler = int (*) (void*, XErrorEventAbi*);
using SetHandler = Handler (*) (Handler);
constexpr unsigned char kBadWindow = 3;   // X.h
constexpr unsigned char kXQueryTree = 15; // Xproto.h

inline Handler replaced = nullptr;

inline int handle (void* display, XErrorEventAbi* event)
{
    if (event->error_code == kBadWindow && event->request_code == kXQueryTree)
        return 0; // a window walk that met a window destroyed meanwhile, possibly another process's: JUCE handles it
    return replaced != nullptr ? replaced (display, event) : 0;
}
} // namespace sharedDisplayDetail

inline void installSharedDisplayXErrorHandler()
{
    static const bool installed = [] {
        auto* lib = dlopen ("libX11.so.6", RTLD_NOW | RTLD_GLOBAL); // the library JUCE loads; kept loaded
        if (lib == nullptr)
            return false;
        auto set = reinterpret_cast<sharedDisplayDetail::SetHandler> (dlsym (lib, "XSetErrorHandler"));
        if (set == nullptr)
            return false;
        sharedDisplayDetail::replaced = set (&sharedDisplayDetail::handle);
        return true;
    }();
    (void) installed;
}
#else
inline void installSharedDisplayXErrorHandler() {}
#endif
} // namespace vs::tsupport
