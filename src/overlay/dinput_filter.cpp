#include "overlay/dinput_filter.h"

// c_dfDIMouse = 16 bytes, c_dfDIMouse2 = 20, c_dfDIKeyboard = 256. Joysticks (80/272) are left alone:
// a zeroed joystick state would read as "stick full left / POV up", not "nothing pressed".
bool hx_di_blank_state(unsigned cb) { return cb == 16 || cb == 20 || cb == 256; }

// Mouse: offsets 0/4/8 = X/Y/wheel, 12.. = buttons. Keyboard: offset = scan code. Button/key data bit 0x80 = down.
bool hx_di_keep_event(HxDiKind kind, unsigned ofs, unsigned data) {
    if (kind == HX_DI_OTHER) return true;
    if (kind == HX_DI_MOUSE && ofs < 12) return false;  // movement and wheel
    return (data & 0x80) == 0;                           // only releases
}

unsigned hx_di_filter_events(HxDiEvent* ev, unsigned n) {
    unsigned k = 0;
    for (unsigned i = 0; i < n; ++i)
        if (hx_di_keep_event(ev[i].kind, ev[i].ofs, ev[i].data)) ev[k++] = ev[i];
    return k;
}
