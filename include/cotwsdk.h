/* COTW SDK by Zxc9o - mod API for theHunter: Call of the Wild.
 *
 * A mod is a DLL in <game>\cotwsdk_mods\<id>\ next to a mod.json:
 *   { "id": "hello", "name": "Hello", "version": "1.0.0", "author": "you", "dll": "hello.dll", "api": 1 }
 * It exports:
 *   COTWSDK_EXPORT int  cotwsdk_mod_init(const CotwHost* host, CotwMod* mod);   // return 0 = ok
 *   (cotwsdk_mod_shutdown is reserved for a later API version; API 1 never unloads mods.)
 *
 * Rules of this header: plain C, the CotwHost table only ever grows at the end. Before using a function added in a
 * later API version, check host->api_version (or host->size).
 *
 * Rules for mods (the game crashes itself after 10 s without a new frame):
 *  - cotwsdk_mod_init, frame callbacks and hotkey callbacks must return quickly: no SendMessage to the game window,
 *    no waiting on other threads, no long loops (do pattern_scan once and keep the result).
 *  - Callbacks must not throw C++ exceptions out to the SDK.
 *  - A hotkey can fire before cotwsdk_mod_init has returned: set your state up before add_hotkey.
 */
#ifndef COTWSDK_H
#define COTWSDK_H

#include <stdint.h>

#define COTWSDK_API_VERSION 1

#ifdef __cplusplus
#define COTWSDK_EXPORT extern "C" __declspec(dllexport)
extern "C" {
#else
#define COTWSDK_EXPORT __declspec(dllexport)
#endif

typedef struct CotwMod CotwMod;          /* opaque handle, one per loaded mod */
typedef struct CotwVec3 { float x, y, z; } CotwVec3;  /* game world: y is up */
typedef void (*CotwJobFn)(void* user);   /* runs on the game thread */

typedef struct CotwAnimal {
    uint64_t record;    /* animal record (stable while the animal exists) */
    uint64_t character; /* its character while spawned near you, else 0 */
    uint32_t id;        /* unique id */
    char species[32];   /* e.g. "wild_boar" */
    int32_t cls;        /* class 1..9 */
    int32_t female;     /* 1 female, 0 male */
    CotwVec3 pos;       /* spawned: exact; otherwise the record's position (height can be off) */
    float weight_kg, trophy_score, health, health_max;
    int32_t state;      /* record state byte */
    uint32_t fur;       /* fur variation id */
} CotwAnimal;
typedef int (*CotwAnimalFn)(const CotwAnimal* animal, void* user); /* return 0 to stop */

/* The game camera as it is this frame (added in 0.10.0). Directions are unit vectors in the world (y up).
   vfov / hfov are the full vertical / horizontal field of view in radians, scope zoom included: a scope at 8x
   makes them about 8 times narrower than the normal view. screen_w / screen_h: the game window's size in pixels,
   the space world_to_screen answers in. */
typedef struct CotwCameraView {
    CotwVec3 pos, forward, right, up;
    float vfov, hfov;
    uint32_t screen_w, screen_h;
    uint32_t reserved[4]; /* 0 */
} CotwCameraView;

/* The gun in your hands (weapon_get, added in 0.10.0). Ids are the game's item hashes: equipment_name turns them into
   "equipment_weapon_...". The shot_ functions take this struct, so a mod can also change a value (another zero, another
   ammo) and see what the bullet would do. */
typedef struct CotwWeapon {
    uint32_t weapon_id;     /* 0 = no gun or bow in your hands: everything else is 0 */
    uint32_t ammo_id;       /* 0 = nothing loaded: no bullet values */
    uint32_t scope_id;      /* 0 = no scope */
    int32_t aiming;         /* 0 no, 1 aiming, 2 aiming through the scope */
    float zero_distance;    /* metres, 0 = this weapon has no zero */
    int32_t zero_index;     /* which of the weapon's zero settings is used */
    int32_t zero_count;     /* how many it has (the player may not have unlocked them all) */
    float zero_pitch, zero_yaw; /* what that zero does to the shot, degrees: + up, + right */
    float zoom;             /* how much bigger things look than without aiming (more than the number printed on the
                               scope), 1 = not zoomed, 0 = not known yet */
    float zoom_levels[5];   /* the scope's zoom steps as the game stores them, 0 = unused (new, not confirmed
                               in the game yet) */
    float muzzle_speed;     /* m/s */
    float energy;           /* J, weapon + ammo */
    float mass, diameter, drag; /* kg, m, drag coefficient */
    float gravity, air_density; /* m/s2, kg/m3 */
    float max_range;        /* metres, the bullet is removed after that */
    int32_t projectiles;    /* per shot, more than 1 for shot shells */
    CotwVec3 fire_pos;      /* where the bullet starts */
    CotwVec3 aim_point;     /* the world point the gun is aimed at */
    uint32_t reserved[8];   /* 0 */
} CotwWeapon;

/* A bullet on its way (added in 0.10.0). drop and drift are measured from the straight line of aim. */
typedef struct CotwShotPoint {
    CotwVec3 pos, velocity;
    float distance;         /* metres along the line of aim */
    float drop;             /* metres below the line of aim (negative = above it) */
    float drift;            /* metres to the right of it */
    float time;             /* seconds after the shot */
    float speed, energy;    /* m/s, J */
    uint32_t reserved[4];   /* 0 */
} CotwShotPoint;

typedef struct CotwDog {
    uint32_t id;        /* dog id (1..) */
    int32_t active;     /* 1 = the dog you have out / picked at the kennel */
    int32_t level, max_level;
    float xp;
    uint32_t breed;     /* breed id (a hash of the game's breed name) */
    uint32_t job;       /* main job: 0x141200C8 companion, 0x85B7AAE6 tracker, 0xCB986C43 retriever, 0x776A027E pointer */
    char name[32];      /* the name you gave it (UTF-8, always ends with 0) */
    uint32_t reserved;  /* 0 */
} CotwDog;

/* Results of the game functions */
#define COTW_OK 0
#define COTW_QUEUED 1                /* called off the game thread: will run on the next game tick */
#define COTW_ERR_ARGS (-1)
#define COTW_ERR_UNAVAILABLE (-2)    /* the game code for this wasn't found (game update?) - see the F7 Game check */
#define COTW_ERR_NOT_IN_RESERVE (-3) /* no reserve loaded (main menu, loading) */
#define COTW_ERR_THREAD (-4)         /* only works on the game thread (use game_thread_post) */

typedef enum CotwSession {
    COTW_SESSION_UNKNOWN = 0,
    COTW_SESSION_SOLO = 1,
    COTW_SESSION_HOST = 2,
    COTW_SESSION_CLIENT = 3
} CotwSession;
typedef void (*CotwFrameFn)(void* user); /* render thread, inside the shared ImGui frame, every frame */
typedef void (*CotwKeyFn)(void* user);   /* window thread, on key down (not on auto-repeat) */

#pragma pack(push, 8)
typedef struct CotwHost {
    uint32_t size;        /* sizeof(CotwHost) of the running SDK */
    uint32_t api_version; /* COTWSDK_API_VERSION of the running SDK */
    const char* sdk_version; /* e.g. "0.1.0" */
    const char* game_build;  /* e.g. "3413561", "" if unknown */

    /* Writes "[<mod id>] text" to cotwsdk.log. */
    void (*log)(CotwMod* mod, const char* text);
    /* Small message in the corner of the screen. seconds is clamped to 1..15. */
    void (*toast)(CotwMod* mod, const char* text, float seconds);

    /* Shared Dear ImGui. Call COTWSDK_IMGUI_CHECK(host, mod) first: 1 = same ImGui version AND build settings as the
       SDK (1.93.1 = 19310, default imconfig), 0 = different (logged; don't use ImGui then). Then:
         ImGui::SetAllocatorFunctions((ImGuiMemAllocFunc)a, (ImGuiMemFreeFunc)f, u);
         ImGui::SetCurrentContext((ImGuiContext*)host->imgui_context()); */
    /* Textures are sampled with WRAP: UVs past 1 repeat the image (tiled backgrounds), like TheHunterSDK's overlay. */
    void* (*imgui_context)(void);
    int (*imgui_check)(CotwMod* mod, int version_num, uint32_t sz_io, uint32_t sz_style, uint32_t sz_vec2,
                       uint32_t sz_vec4, uint32_t sz_drawvert, uint32_t sz_drawidx);
    void (*imgui_allocators)(void** alloc_fn, void** free_fn, void** user);
    /* Called every frame inside the SDK's ImGui frame (draw windows, HUD). Do ImGui setup here (first call), not in
       cotwsdk_mod_init. Mouse clicks only reach ImGui while some mod has capture_input on. */
    void (*on_frame)(CotwMod* mod, CotwFrameFn fn, void* user);

    /* Virtual-key hotkey (VK_* code 1..254). Returns 0 ok, -1 bad key. Several mods may share a key. */
    int (*add_hotkey)(CotwMod* mod, int vk, CotwKeyFn fn, void* user);
    /* While any mod has capture on, the game gets no mouse/keyboard and the SDK draws the cursor. */
    void (*capture_input)(CotwMod* mod, int on);

    /* UTF-8 folder of this mod (configs, assets). */
    const char* (*mod_dir)(CotwMod* mod);

    /* Finds a byte pattern in the game exe, e.g. "48 8B 05 ?? ?? ?? ?? 48 85 C0". Returns the address of the only
       match, or 0 if there is none or more than one. Use this instead of fixed addresses: game updates move code. */
    void* (*pattern_scan)(const char* pattern);
    /* Inline hook (MinHook). 0 ok; -1 bad args; -2 another COTW SDK mod hooks this target; -3 hook failed. */
    int (*hook_install)(CotwMod* mod, void* target, void* detour, void** original);
    int (*hook_remove)(CotwMod* mod, void* target);

    /* ---- game thread ---- */
    /* Runs fn on the game thread at the next game tick (only while in a reserve; dropped if the reserve changes). */
    int (*game_thread_post)(CotwMod* mod, CotwJobFn fn, void* user);
    int (*on_game_thread)(void);                                    /* 1 when called on the game thread */
    void (*on_game_tick)(CotwMod* mod, CotwJobFn fn, void* user);   /* every game tick, game thread */

    /* ---- game info ---- */
    uint64_t (*game_base)(void);                /* load address of theHunterCotW_F.exe */
    /* Engine objects by name (pointer value, null if not available / not loaded): "profile", "tod", "map_ui",
       "player_manager", "player_controller", "player_character", "camera", "world_scene", "reserve_world", "net_mgr",
       "animal_manager", "ui_manager". */
    void* (*game_global)(const char* name);
    int (*game_ok)(const char* feature);         /* 1 if that game check row (F7 window name) was found */
    CotwSession (*session_kind)(void);
    int (*in_reserve)(void);

    /* ---- camera / player ---- */
    int (*camera_get)(CotwVec3* pos, float view_proj[16]);  /* either may be null; view_proj is row-vector */
    int (*player_get_pos)(CotwVec3* pos);
    int (*player_teleport)(const CotwVec3* pos);
    int (*player_teleport_ground)(float x, float z);         /* lands on the ground (raycast down) */
    int (*player_set_god_mode)(int on);
    int (*player_heal)(void);
    int (*player_set_no_fall_damage)(int on);
    int (*player_set_no_recoil)(int on);
    int (*player_set_no_sway)(int on);
    int (*player_set_fly_mode)(int on);
    int (*player_add_money)(int32_t amount);
    int (*player_add_skill_points)(int32_t amount);
    int (*player_add_perk_points)(int32_t amount);
    int (*player_reset_skills)(void);

    /* ---- world ---- */
    int (*world_get_time)(float* hours);                     /* 0..24 */
    int (*world_set_time)(float hours);
    int (*world_get_time_speed)(float* speed);               /* 0 = frozen, 1 = normal */
    int (*world_set_time_speed)(float speed);
    int (*world_get_waypoint)(CotwVec3* pos, int* has_waypoint);
    int (*world_set_waypoint)(float x, float z);
    int (*world_clear_waypoint)(void);
    int (*world_reveal_map)(void);
    /* Game thread only (COTW_ERR_THREAD elsewhere). did_hit = 1 and hit = first static/terrain hit. */
    int (*world_raycast)(const CotwVec3* from, const CotwVec3* to, CotwVec3* hit, int* did_hit);

    /* ---- animals ---- */
    /* Every living animal of the reserve (no 512 limit), any thread. Copies are handed to fn one by one. */
    int (*animals_enum)(CotwAnimalFn fn, void* user);

    /* ---- more player switches ---- */
    int (*player_set_unlimited_ammo)(int on);   /* kept on through respawns and reserve loads */
    /* Holding your breath no longer raises your heart rate, so it never runs out (a racing heart from sprinting must
       still calm down first, as in the game). Kept on through respawns and reserve loads.
       All player_set_* switches: "on" needs a reserve; "off" works anywhere, also in the main menu. */
    int (*player_set_infinite_breath)(int on);

    /* ---- UI ---- */
    /* 1 if the game's UI layer with this name is switched on ("map", "hud", "dog_kennel", ...), 0 if not, < 0 error. */
    int (*ui_screen_open)(const char* name);

    /* ---- dogs ---- */
    int (*dog_list)(CotwDog* out, int max, int* count);  /* owned dogs, any thread */
    int (*dog_add_xp)(int32_t xp);  /* active dog, like a real award; COTW_ERR_UNAVAILABLE if no active dog or max level */
    int (*dog_send_home)(void);                          /* active dog back to the kennel (the game's own send-home) */

    /* ---- events ---- */
    /* fn runs once on the game thread each time a reserve has finished loading (player present). */
    void (*on_reserve_loaded)(CotwMod* mod, CotwJobFn fn, void* user);

    /* ---- game data (read only) ---- */
    /* path: archive path ("settings/hp_settings/equipment_data.bin"); "container.ee::inner.ammotunec" reads a file
       inside a container (any depth). Loose files in the game folder win over the archives, as in the game.
       0 ok (*size = bytes); COTW_ERR_ARGS with *size = needed bytes when cap is too small (buf may be null to ask);
       COTW_ERR_UNAVAILABLE when the file isn't there or a container is damaged.
       Any thread. It reads from disk (MBs for big containers): call it from your own thread, not every frame.
       Asking the size (buf null) does the whole read too: read straight into a big enough buffer when you can. */
    int (*data_read)(const char* path, void* buf, uint32_t cap, uint32_t* size);
    /* Values from an ADF file in memory (a data_read result). query: "a.b[2].c".
       adf_number: 0 ok; COTW_ERR_UNAVAILABLE not found / not a number. adf_count: elements of an array (or members of
       a struct). */
    int (*adf_number)(const void* adf, uint32_t size, const char* query, double* out);
    int (*adf_count)(const void* adf, uint32_t size, const char* query, uint32_t* count);

    /* ---- animal fur ---- */
    /* Fur of an animal from animals_enum (CotwAnimal.record): name ("Dark Brown", "" if unknown), the game's text key
       ("animal_visual_variation_dark_brown") and rarity (0 common, 1 uncommon, 2 rare, 3 very rare as the game marks
       them; -1 unknown). name/key may be null. The game's animal type data (~14 MB) is read once, on the first call:
       make that call from your own thread (any record, even 0). While it loads, other calls return
       COTW_ERR_UNAVAILABLE at once instead of waiting. Any thread. */
    int (*animal_fur)(uint64_t record, char* name, uint32_t name_cap, char* key, uint32_t key_cap, int* rarity);

    /* ---- added in 0.9.0 ---- */
    /* Removes a hotkey this mod added with the same key, callback and user pointer. 0 ok, -1 not found. To move an
       action to another key: remove_hotkey, then add_hotkey. A key press that is being handled at that moment can still
       call the callback one last time. */
    int (*remove_hotkey)(CotwMod* mod, int vk, CotwKeyFn fn, void* user);
    /* Brings one of your dogs out next to you, the way picking it at the kennel does: it becomes the active dog and
       replaces the dog that was out. id is CotwDog.id from dog_list. COTW_ERR_ARGS: not one of your dogs;
       COTW_ERR_UNAVAILABLE: the dog system isn't ready. The game can still refuse (multiplayer rules), and for a dog
       whose DLC is missing it sends the current dog home instead: the log says what happened, and dog_list shows
       which dog is active afterwards. */
    int (*dog_bring_out)(uint32_t id);

    /* ---- added in 0.10.0: camera / aiming (read only) ---- */
    /* The camera this frame: position, directions, field of view (scope zoom included) and window size.
       COTW_ERR_NOT_IN_RESERVE outside a reserve. Any thread; values are from the last rendered frame. */
    int (*camera_get_view)(CotwCameraView* out);
    /* World point to game-window pixels (0,0 = top left; can be outside the window). COTW_ERR_UNAVAILABLE when the
       point is behind the camera. Same frame as camera_get_view: call both in one draw callback. */
    int (*world_to_screen)(const CotwVec3* world, float* x, float* y);

    /* ---- added in 0.10.0: weapon and ballistics (read only) ---- */
    /* The gun in your hands with its ammo, scope, zero and zoom. Any thread; updated every game tick (on the game
       thread: read fresh). The very first
       call only starts the updates and returns COTW_ERR_UNAVAILABLE: ask again next frame. */
    int (*weapon_get)(CotwWeapon* out);
    /* Where the bullet is `distance` metres out, with the game's own flight model (drag, gravity, zero; no wind and no
       random spread). from / dir: where the shot starts and the direction of aim; both null = the gun as it is pointed
       now. COTW_ERR_UNAVAILABLE: no ammo values, or the bullet never gets that far. */
    int (*shot_at)(const CotwWeapon* w, const CotwVec3* from, const CotwVec3* dir, float distance, CotwShotPoint* out);
    /* The whole flight, one point every 1/30 s (the game's own step) starting at the muzzle. *count = points written. */
    int (*shot_path)(const CotwWeapon* w, const CotwVec3* from, const CotwVec3* dir, CotwShotPoint* out, int max, int* count);
    /* For drop marks on a reticle: the pixel where the bullet hits when something `distance` metres away is in the
       middle of the screen. Scope zoom is included. Call it from a draw callback. */
    int (*shot_to_screen)(const CotwWeapon* w, float distance, float* x, float* y);
    /* The game's name of an item id, like "equipment_weapon_ba_rifle_243". The first call reads a
       game file: make it from your own thread (any id, even 0). COTW_ERR_UNAVAILABLE: unknown id. */
    int (*equipment_name)(uint32_t id, char* name, uint32_t cap);
} CotwHost;
#pragma pack(pop)

typedef int (*CotwModInitFn)(const CotwHost* host, CotwMod* mod);

/* C++ mods: checks the ImGui version and data layout the mod was built with against the SDK's. */
#define COTWSDK_IMGUI_CHECK(host, mod)                                                                        \
    (host)->imgui_check((mod), IMGUI_VERSION_NUM, (uint32_t)sizeof(ImGuiIO), (uint32_t)sizeof(ImGuiStyle),     \
                        (uint32_t)sizeof(ImVec2), (uint32_t)sizeof(ImVec4), (uint32_t)sizeof(ImDrawVert),      \
                        (uint32_t)sizeof(ImDrawIdx))

#ifdef __cplusplus
}
#endif
#endif
