/* Compiles as C99 and C++17: the public header must stay plain C. */
#include <assert.h>
#include <stddef.h>
#include "cotwsdk.h"

int main(void) {
    /* the table is append-only: dog_bring_out is the last member of 0.9.0 */
    assert(offsetof(CotwHost, remove_hotkey) == offsetof(CotwHost, animal_fur) + sizeof(void*));
    assert(offsetof(CotwHost, camera_get_view) == offsetof(CotwHost, dog_bring_out) + sizeof(void*));
    assert(offsetof(CotwHost, weapon_get) == offsetof(CotwHost, world_to_screen) + sizeof(void*));
    assert(sizeof(CotwHost) == offsetof(CotwHost, equipment_name) + sizeof(void*));
    assert(sizeof(CotwWeapon) == 152 && offsetof(CotwWeapon, zoom_levels) == 40 && offsetof(CotwWeapon, fire_pos) == 96);
    assert(sizeof(CotwShotPoint) == 64 && offsetof(CotwShotPoint, distance) == 24);
    assert(sizeof(CotwCameraView) == 80 && offsetof(CotwCameraView, vfov) == 48 && offsetof(CotwCameraView, screen_w) == 56);
    assert(COTWSDK_API_VERSION == 1);
    assert(sizeof(CotwVec3) == 12 && COTW_QUEUED == 1 && COTW_ERR_THREAD == -4);
    assert(sizeof(CotwAnimal) == 96 && offsetof(CotwAnimal, pos) == 60);
    assert(sizeof(CotwDog) == 64 && offsetof(CotwDog, xp) == 16 && offsetof(CotwDog, name) == 28 && sizeof(((CotwDog*)0)->name) == 32);
    return 0;
}
