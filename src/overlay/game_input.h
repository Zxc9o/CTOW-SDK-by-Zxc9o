#pragma once
#include "overlay/cursor_gate.h"
extern HxCursorGate g_cursor_gate;
// Redirects GetCursorPos / SetCursorPos / ClipCursor in the game exe's import table (only the game's calls).
void hx_game_input_install();
// Redirects the game exe's own exit imports so the log gets its "game closing" line on every kind of exit.
void hx_game_exit_watch_install();
// Called on the window thread when our menu opens/closes: freezes/unfreezes the cursor the game sees.
void hx_game_input_menu(bool open);
// Every frame and on focus changes: with a menu open the mouse is locked to the game only while the game is in front.
void hx_game_input_focus();
