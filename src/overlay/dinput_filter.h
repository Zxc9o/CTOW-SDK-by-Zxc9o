#pragma once
// What the game may still see from DirectInput while the menu is open (pure logic, tested natively).
enum HxDiKind { HX_DI_OTHER = 0, HX_DI_MOUSE = 1, HX_DI_KEYBOARD = 2 };
struct HxDiEvent { unsigned ofs; unsigned data; HxDiKind kind; };
bool hx_di_blank_state(unsigned cb_data);
bool hx_di_keep_event(HxDiKind kind, unsigned ofs, unsigned data);
unsigned hx_di_filter_events(HxDiEvent* ev, unsigned n);
