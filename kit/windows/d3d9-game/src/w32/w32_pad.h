#pragma once
/* host-side game pad state shared by dinput.c, devctl.c and the Android layer */
#include <stdint.h>
#define W32_MAX_PADS 4
enum { W32_PAD_UP = 1 << 16, W32_PAD_DOWN = 1 << 17, W32_PAD_LEFT = 1 << 18, W32_PAD_RIGHT = 1 << 19 };
typedef struct {
    float axis[4];      /* left x, left y, right x, right y; -1..1, down is positive */
    uint32_t buttons;   /* bit n = DirectInput button n, plus the W32_PAD_* directions */
} W32Pad;
extern W32Pad w32_pads[W32_MAX_PADS];
extern int w32_npads;
