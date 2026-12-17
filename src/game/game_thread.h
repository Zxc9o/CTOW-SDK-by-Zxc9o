#pragma once
// Game-thread pump: a hook on the game's per-frame post-physics function (sig GameThreadPump).
bool hx_game_thread_install();          // worker thread, after hx_game_resolve()
bool hx_on_game_thread();
void hx_game_post(void (*fn)(void*), void* user, void (*drop)(void*) = nullptr);  // next game tick; dropped (drop called) if the reserve changes first
void hx_game_on_tick(const void* owner, void (*fn)(void*), void* user);  // every game tick, after queued jobs
void hx_game_drop_owner(const void* owner);  // removes that owner's tick callbacks (failed mod init)
unsigned hx_reserve_gen();              // changes whenever the loaded reserve changes
bool hx_game_pump_running();            // a tick has happened in the last ~2 s
void hx_game_on_reserve_loaded(const void* owner, void (*fn)(void*), void* user);  // once per loaded reserve, game thread
