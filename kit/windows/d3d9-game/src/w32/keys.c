/* keys.c - keyboard layout calls with a real US layout. Games build their key NAME table at start with
 * MapVirtualKeyEx + ToAsciiEx; a stub that returns 0 leaves every one-character name ("w", "f", "1") unknown, and
 * bindings to those names are dropped without a message while "spacebar" or "lctrl" go on working. */
#include <stdint.h>
#include <string.h>
#define G(t, a) ((t *)(uintptr_t)(uint32_t)(a))
extern int w32_key_override[256], w32_key_hold[256];   /* dinput.c */

/* scan code (set 1, no E0) -> virtual key; numpad codes give the navigation keys, as Windows does */
static const uint8_t sc_vk[0x59] = {
    0, 0x1B, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0xBD, 0xBB, 8, 9,
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', 0xDB, 0xDD, 13, 0x11, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', 0xBA, 0xDE, 0xC0, 0x10, 0xDC, 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', 0xBC, 0xBE, 0xBF, 0x10, 0x6A, 0x12, 0x20, 0x14, 0x70, 0x71, 0x72, 0x73, 0x74,
    0x75, 0x76, 0x77, 0x78, 0x79, 0x90, 0x91, 0x24, 0x26, 0x21, 0x6D, 0x25, 0x0C, 0x27, 0x6B, 0x23,
    0x28, 0x22, 0x2D, 0x2E, 0x2C, 0, 0xE2, 0x7A, 0x7B};
/* E0-prefixed keys: DirectInput numbers them scan | 0x80 */
static const uint8_t ext_vk[][2] = {{0x1C, 13}, {0x1D, 0xA3}, {0x35, 0x6F}, {0x37, 0x2C}, {0x38, 0xA5}, {0x47, 0x24}, {0x48, 0x26},
    {0x49, 0x21}, {0x4B, 0x25}, {0x4D, 0x27}, {0x4F, 0x23}, {0x50, 0x28}, {0x51, 0x22}, {0x52, 0x2D}, {0x53, 0x2E}, {0x5B, 0x5B},
    {0x5C, 0x5C}, {0x5D, 0x5D}};
static const struct { uint8_t vk; char lo, up; } oem[] = {{0xBA, ';', ':'}, {0xBB, '=', '+'}, {0xBC, ',', '<'}, {0xBD, '-', '_'},
    {0xBE, '.', '>'}, {0xBF, '/', '?'}, {0xC0, '`', '~'}, {0xDB, '[', '{'}, {0xDC, '\\', '|'}, {0xDD, ']', '}'}, {0xDE, '\'', '"'},
    {0xE2, '\\', '|'}};

static int vk_char(int vk, int shift, int caps) {
    if (vk >= 'A' && vk <= 'Z') return shift ^ caps ? vk : vk + 32;
    if (vk >= '0' && vk <= '9') return shift ? ")!@#$%^&*("[vk - '0'] : vk;
    if (vk >= 0x60 && vk <= 0x69) return vk - 0x60 + '0';
    switch (vk) { case 8: case 9: case 13: case 27: case 32: return vk;
        case 0x6A: return '*'; case 0x6B: return '+'; case 0x6D: return '-'; case 0x6E: return '.'; case 0x6F: return '/'; }
    for (unsigned i = 0; i < sizeof oem / sizeof *oem; i++) if (oem[i].vk == vk) return shift ? oem[i].up : oem[i].lo;
    return 0;
}
/* character for a key with the given 256-byte state (NULL: nothing held); 0 = the key makes none */
static int key_char(int vk, const uint8_t *st) {
    int shift = st && ((st[0x10] | st[0xA0] | st[0xA1]) & 0x80), ctrl = st && ((st[0x11] | st[0xA2] | st[0xA3]) & 0x80);
    int alt = st && ((st[0x12] | st[0xA4] | st[0xA5]) & 0x80);
    if (ctrl) return !alt && vk >= 'A' && vk <= 'Z' ? vk - 64 : 0;
    return vk_char(vk & 255, shift, st && (st[0x14] & 1));
}
int32_t MapVirtualKeyExA(int32_t c, int32_t type, int32_t lay) {
    (void)lay;
    if (type == 2) { int k = vk_char(c & 255, 0, 0); return k >= 'a' && k <= 'z' ? k - 32 : k; }
    if (type == 1 || type == 3) {
        int vk = 0;
        if ((c & 0xFF00) == 0xE000) { for (unsigned i = 0; i < sizeof ext_vk / sizeof *ext_vk; i++) if (ext_vk[i][0] == (c & 255)) vk = ext_vk[i][1]; }
        else if (c >= 0 && c < (int32_t)sizeof sc_vk) vk = sc_vk[c];
        if (type == 1) return vk == 0xA3 ? 0x11 : vk == 0xA5 ? 0x12 : vk;
        return vk == 0x10 ? (c == 0x36 ? 0xA1 : 0xA0) : vk == 0x11 ? 0xA2 : vk == 0x12 ? 0xA4 : vk;
    }
    if (type != 0 && type != 4) return 0;
    if (c == 0xA1) return 0x36;
    if (c >= 0xA0 && c <= 0xA5) c = 0x10 + (c - 0xA0) / 2;
    if (c == 0x6F) return 0x35;
    if (c >= 0x60 && c <= 0x69) return "\x52\x4F\x50\x51\x4B\x4C\x4D\x47\x48\x49"[c - 0x60];
    if (c == 0x6E) return 0x53;
    for (unsigned i = 1; c && i < sizeof sc_vk; i++) if (sc_vk[i] == c) return (int32_t)i;
    for (unsigned i = 0; c && i < sizeof ext_vk / sizeof *ext_vk; i++) if (ext_vk[i][1] == c) return ext_vk[i][0];
    return 0;
}
int32_t MapVirtualKeyA(int32_t c, int32_t type) { return MapVirtualKeyExA(c, type, 0); }
int32_t ToAsciiEx(int32_t vk, int32_t sc, int32_t st, int32_t out, int32_t flags, int32_t lay) {
    (void)flags; (void)lay; int c = sc & 0x8000 ? 0 : key_char(vk, st ? G(uint8_t, st) : 0);
    if (!c || !out) return 0;
    *G(uint16_t, out) = (uint16_t)c; return 1;
}
int32_t ToUnicodeEx(int32_t vk, int32_t sc, int32_t st, int32_t out, int32_t n, int32_t flags, int32_t lay) {
    if (n < 1) return 0;
    if (out) *G(uint16_t, out) = 0;
    return ToAsciiEx(vk, sc, st, out, flags, lay);
}
/* held keys: the DIK-indexed levels DirectInput also reports */
static void vk_state(uint8_t *vk) {
    memset(vk, 0, 256);
    for (int i = 1; i < 256; i++) if (w32_key_override[i] | w32_key_hold[i]) { int v = MapVirtualKeyExA(i & 0x80 ? 0xE000 | (i & 0x7F) : i, 3, 0); if (v) vk[v] = 0x80; }
    vk[0x10] = vk[0xA0] | vk[0xA1]; vk[0x11] = vk[0xA2] | vk[0xA3]; vk[0x12] = vk[0xA4] | vk[0xA5];
}
int32_t GetAsyncKeyState(int32_t vk) { uint8_t s[256]; vk_state(s); return s[vk & 255] ? (int32_t)0xFFFF8000 : 0; }
int32_t GetKeyState(int32_t vk) { return GetAsyncKeyState(vk); }
int32_t GetKeyboardState(int32_t buf) { if (buf) vk_state(G(uint8_t, buf)); return 1; }
/* the character a DirectInput key types with what is held now; 0 = none */
int w32_key_char(int dik) {
    uint8_t st[256] = {0};
    if (w32_key_hold[0x2A] | w32_key_hold[0x36] | w32_key_override[0x2A] | w32_key_override[0x36]) st[0x10] = 0x80;
    if (w32_key_hold[0x1D] | w32_key_hold[0x9D] | w32_key_override[0x1D] | w32_key_override[0x9D]) st[0x11] = 0x80;
    return key_char(MapVirtualKeyExA(dik & 0x80 ? 0xE000 | (dik & 0x7F) : dik, 1, 0), st);
}
