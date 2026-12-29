// A separate, read-only X connection. Never grab the pointer or select keys.
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>

static Display *display;
static int opcode;

int listen_buttons(void) {
    display = XOpenDisplay(NULL);
    int event, error, major = 2, minor = 0;
    if (!display || !XQueryExtension(display, "XInputExtension", &opcode, &event, &error)
        || XIQueryVersion(display, &major, &minor) != Success) return -1;
    unsigned char bits[XIMaskLen(XI_RawButtonRelease)] = {0};
    XISetMask(bits, XI_RawButtonPress);
    XISetMask(bits, XI_RawButtonRelease);
    XIEventMask mask = {XIAllMasterDevices, sizeof(bits), bits};
    if (XISelectEvents(display, DefaultRootWindow(display), &mask, 1) != Success) return -1;
    XFlush(display);
    return ConnectionNumber(display);
}

int next_button(void) {
    while (XPending(display)) {
        XEvent event;
        XNextEvent(display, &event);
        XGenericEventCookie *cookie = &event.xcookie;
        if (event.type != GenericEvent || cookie->extension != opcode ||
            !XGetEventData(display, cookie)) continue;
        int button = 0;
        if (cookie->evtype == XI_RawButtonPress || cookie->evtype == XI_RawButtonRelease) {
            button = ((XIRawEvent *)cookie->data)->detail;
            if (cookie->evtype == XI_RawButtonRelease) button = -button;
        }
        XFreeEventData(display, cookie);
        if (button) return button;
    }
    return 0;
}
