#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include "core/input_state.h"
#include "core/toast.h"

extern HxInputState g_input;
extern HxToasts g_toasts;

// One row of the SDK window's mod list.
struct HxModRow { std::string id, version, author, status; bool ok; };
std::vector<HxModRow> hx_mod_rows();

// Scans <game>/cotwsdk_mods and loads every valid mod (worker thread, after the overlay is ready).
void hx_load_mods(const std::filesystem::path& game_dir);

// Calls every mod's frame callback (render thread, inside the ImGui frame, overlay lock held).
void hx_mods_frame();
bool hx_mods_have_frame_callbacks();

// Input blocking: SDK window open OR any mod capturing. Updates g_menu_open (the "blocked" flag the game-input hooks
// read) and freezes/unfreezes the game's cursor on transitions. Safe from any thread.
void hx_set_sdk_window(bool open);
bool hx_sdk_window_open();
void hx_update_block();

std::vector<std::string> hx_capturing_mods();  // ids of mods with input capture on
void hx_release_all_input();                  // SDK window button: clear every capture, close the SDK window

// Overlay lock for code outside overlay.cpp (mod init runs under it so it never overlaps a frame).
void hx_overlay_lock();
void hx_overlay_unlock();
void* hx_overlay_imgui_context();
bool hx_overlay_ready();
