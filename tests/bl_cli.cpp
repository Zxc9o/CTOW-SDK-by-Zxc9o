// Reads "mass diameter drag energy gravity rho range pitch yaw  ox oy oz  tx ty tz  dist" lines, prints where the bullet is
// after `dist` horizontal metres and the launch direction.
#include <cstdio>
#include "game/ballistics.h"
int main() {
    BlShot s{}; float o[3], t[3], want;
    while (std::scanf("%f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f", &s.mass, &s.diameter, &s.drag, &s.energy, &s.gravity,
                      &s.air_density, &s.max_range, &s.zero_pitch, &s.zero_yaw, &o[0], &o[1], &o[2], &t[0], &t[1], &t[2], &want) == 16) {
        float aim[3] = {t[0] - o[0], t[1] - o[1], t[2] - o[2]}, d[3] = {}, r[3] = {};
        bl_launch_dir(s, aim, d);
        float gone = 0;
        bl_fly(s, o, aim, [&](const BlState& a, const BlState& b) {
            float dx = b.pos[0] - a.pos[0], dz = b.pos[2] - a.pos[2], h = std::sqrt(dx * dx + dz * dz);
            float k = gone + h >= want ? (want - gone) / h : 1.f;
            for (int i = 0; i < 3; i++) r[i] = a.pos[i] + (b.pos[i] - a.pos[i]) * k;
            gone += h;
            return gone < want;
        });
        std::printf("%.5f %.5f %.5f  %.7f %.7f %.7f\n", r[0], r[1], r[2], d[0], d[1], d[2]);
    }
}
