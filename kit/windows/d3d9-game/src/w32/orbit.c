/* orbit.c - native shims for the Ubisoft Orbit / Uplay DRM loaders (ubiorbitapi_r2_loader.dll, uplay_r1_loader.dll).
 * The shipped loaders are tiny DRM stubs; FC3 only needs a present, non-failing OrbitClient and a "not running the
 * Uplay launcher" answer so it starts offline. Thiscall functions read `this` from ecx and pop their stack args. */
#include <stdint.h>
#include "w32.h"

extern __thread volatile uint32_t ecx;

int32_t orbit_ctor(void) {
    uint32_t self = ecx;
    if (self) *(uint32_t *)(uintptr_t)self = 0;   /* inner client pointer (unused by these shims) */
    return (int32_t)self;
}
int32_t orbit_dtor(void) { return 0; }
int32_t orbit_get_install_error_num(void) { return 0; }
int32_t orbit_get_install_error_string(int32_t lang) { (void)lang; return 0; }
int32_t orbit_start_launcher(int32_t a, int32_t b, int32_t c, int32_t d) {
    (void)a; (void)b; (void)c; (void)d;
    return 0;   /* false: no external Uplay launcher, continue booting the game */
}
int32_t orbit_update(void) { return 0; }
int32_t orbit_nop(void) { return 0; }
int32_t orbit_get_size(void) { return 0; }
int32_t orbit_get_savegame_id(void) { return 0; }
int32_t orbit_get_name(void) { return 0; }
int32_t orbit_savegame_write(int32_t a, int32_t b, int32_t c, int32_t d) {
    (void)a; (void)b; (void)c; (void)d; return 0;
}
int32_t orbit_savegame_set_name(int32_t n) { (void)n; return 0; }
int32_t orbit_get_savegame_list(int32_t a, int32_t b, int32_t c) {
    (void)a; (void)b; (void)c; return 0;
}
int32_t orbit_get_savegame_writer(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) {
    (void)a; (void)b; (void)c; (void)d; (void)e; return 0;
}
int32_t orbit_get_savegame_reader(int32_t a, int32_t b, int32_t c, int32_t d) {
    (void)a; (void)b; (void)c; (void)d; return 0;
}
int32_t orbit_savegame_read(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) {
    (void)a; (void)b; (void)c; (void)d; (void)e; return 0;
}
int32_t w32_ret_zero(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f,
                     int32_t g, int32_t h, int32_t i, int32_t j, int32_t k, int32_t l) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; (void)j; (void)k; (void)l;
    return 0;
}
