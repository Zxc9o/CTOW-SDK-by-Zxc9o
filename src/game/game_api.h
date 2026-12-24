#pragma once
#include <cstdint>
#include "cotwsdk.h"
uint64_t hx_api_game_base();
void* hx_api_game_global(const char* name);
int hx_api_game_ok(const char* name);
int hx_api_in_reserve();
CotwSession hx_api_session_kind();
int hx_api_camera_get(CotwVec3* pos, float vp[16]);
int hx_api_camera_get_view(CotwCameraView* out);
int hx_api_world_to_screen(const CotwVec3* world, float* x, float* y);
int hx_api_weapon_get(CotwWeapon* out);
int hx_api_shot_at(const CotwWeapon* w, const CotwVec3* from, const CotwVec3* dir, float distance, CotwShotPoint* out);
int hx_api_shot_path(const CotwWeapon* w, const CotwVec3* from, const CotwVec3* dir, CotwShotPoint* out, int max, int* count);
int hx_api_shot_to_screen(const CotwWeapon* w, float distance, float* x, float* y);
int hx_api_equipment_name(uint32_t id, char* name, uint32_t cap);
void hx_weapon_tick();  // game thread, every tick
int hx_api_player_get_pos(CotwVec3* pos);
int hx_api_player_teleport(const CotwVec3* p);
int hx_api_player_teleport_ground(float x, float z);
int hx_api_player_set_god_mode(int on);
int hx_api_player_set_fly_mode(int on);
int hx_api_player_heal();
int hx_api_player_set_no_fall_damage(int on);
int hx_api_player_set_no_recoil(int on);
int hx_api_player_set_no_sway(int on);
int hx_api_player_add_money(int32_t a);
int hx_api_player_add_skill_points(int32_t a);
int hx_api_player_add_perk_points(int32_t a);
int hx_api_player_reset_skills();
int hx_api_world_get_time(float* h);
int hx_api_world_set_time(float h);
int hx_api_world_get_time_speed(float* s);
int hx_api_world_set_time_speed(float s);
int hx_api_world_get_waypoint(CotwVec3* p, int* has);
int hx_api_world_set_waypoint(float x, float z);
int hx_api_world_clear_waypoint();
int hx_api_world_reveal_map();
int hx_api_world_raycast(const CotwVec3* from, const CotwVec3* to, CotwVec3* hit, int* did_hit);
void hx_api_game_tick();  // game thread, every tick (called by the pump)
int hx_api_player_set_unlimited_ammo(int on);
int hx_api_player_set_infinite_breath(int on);
int hx_api_ui_screen_open(const char* name);
int hx_api_dog_list(CotwDog* out, int max, int* count);
int hx_api_dog_add_xp(int32_t xp);
int hx_api_dog_send_home();
int hx_api_dog_bring_out(uint32_t id);
uintptr_t hx_api_player_char();  // local player character while a reserve runs, else 0
