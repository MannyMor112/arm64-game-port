/* tmnt_modes.c - TMNT only: delete it in any other project. */
#include <stdint.h>
#include "w32.h"
extern __thread volatile uint32_t esp;

/* The game lists modes above 1024x768 only when its graphics device object has the high-resolution flag (+0x34)
 * set, and nothing in the PC build sets it. The object is not published yet while it counts display modes, so
 * find it on the caller's stack. */
void w32_before_modes(void) {
    uint32_t low = w32_guest_alloc(16);     /* the arena grows down: everything above is mapped */
    for (uint32_t a = esp; a < esp + 1024; a += 4) {
        uint32_t o = *(uint32_t *)(uintptr_t)a;
        if (o < low || o >= 0x70000000u || (o & 3)) continue;
        if (*(uint32_t *)(uintptr_t)o == 0x663d40u) { *(uint32_t *)(uintptr_t)(o + 0x34) = 1; return; }
    }
}
