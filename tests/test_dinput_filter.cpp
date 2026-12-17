// Native tests for the DirectInput filter used while the COTW SDK menu is open.
#include <cassert>
#include <cstdio>
#include "overlay/dinput_filter.h"

int main() {
    // immediate state: mouse (c_dfDIMouse 16 / c_dfDIMouse2 20 bytes) and keyboard (256) are blanked, others not
    assert(hx_di_blank_state(16));
    assert(hx_di_blank_state(20));
    assert(hx_di_blank_state(256));
    assert(!hx_di_blank_state(80));   // c_dfDIJoystick
    assert(!hx_di_blank_state(272));  // c_dfDIJoystick2
    // buffered events while open: movement/presses dropped, releases kept (nothing stays held after closing)
    assert(!hx_di_keep_event(HX_DI_MOUSE, 0, 15));        // X axis
    assert(!hx_di_keep_event(HX_DI_MOUSE, 4, 0xFFFFFFF0u)); // Y axis
    assert(!hx_di_keep_event(HX_DI_MOUSE, 8, 120));       // wheel
    assert(!hx_di_keep_event(HX_DI_MOUSE, 12, 0x80));     // left button down
    assert(hx_di_keep_event(HX_DI_MOUSE, 12, 0x00));      // left button up
    assert(hx_di_keep_event(HX_DI_MOUSE, 13, 0x00));      // right button up
    assert(!hx_di_keep_event(HX_DI_KEYBOARD, 0x11, 0x80)); // W down
    assert(hx_di_keep_event(HX_DI_KEYBOARD, 0x11, 0x00));  // W up
    assert(hx_di_keep_event(HX_DI_OTHER, 0, 12345));       // gamepads untouched
    // compaction keeps order
    HxDiEvent ev[5] = {{0, 7, HX_DI_MOUSE}, {12, 0x00, HX_DI_MOUSE}, {4, 3, HX_DI_MOUSE}, {13, 0x80, HX_DI_MOUSE},
                       {14, 0x00, HX_DI_MOUSE}};
    unsigned n = hx_di_filter_events(ev, 5);
    assert(n == 2 && ev[0].ofs == 12 && ev[1].ofs == 14);
    std::puts("all tests passed");
    return 0;
}
