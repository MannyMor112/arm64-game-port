/* bink.c - minimal stateful Bink video API shim.
 *
 * Far Cry 3 passes BINKFROMMEMORY (0x04000000) | BINKNOFRAMEBUFFERS (0x400) to
 * BinkOpen: the first argument is a pointer to an in-memory .bik image rather than
 * a path.  We do not decode video; we return a fake HBINK with a valid BINK
 * header subset and advance FrameNum on BinkNextFrame so the engine's cinematic
 * player reaches its end-of-movie path and releases the initial-screens
 * operation.  A video is clamped to at most 30 frames so tests run quickly. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "w32.h"

extern uint32_t w32_guest_alloc(uint32_t n);

#define H_W        0x00u
#define H_H        0x04u
#define H_FRAMES   0x08u
#define H_FRAMENUM 0x0cu
#define H_LAST     0x10u
#define H_FPS      0x14u
#define H_FPSDIV   0x18u
#define H_READERR  0x1cu
#define H_FLAGS    0x20u
#define H_BUFPTR   0x1f0u
#define H_MAGIC    0x1f4u
#define H_SIZE     0x200u

static uint32_t rd(uint32_t P, uint32_t o) { uint32_t v; memcpy(&v, (const void *)(uintptr_t)(P + o), 4); return v; }
static void wr(uint32_t P, uint32_t o, uint32_t v) { memcpy((void *)(uintptr_t)(P + o), &v, 4); }

static int bink_log_on(void) {
    static int on = -1;
    if (on < 0) on = getenv("FC3_BINK_LOG") || getenv("W32_TRACE") ? 1 : 0;
    return on;
}

/* Diagnostic hook: the loading-start path clears the video manager's update
   enable flag ([0x11e3504c]+0x2c) and no later game-flow event restores it in
   current runs. FC3_BINK_FORCE=1 re-enables the manager whenever a player is
   paused so we can test whether video completion unblocks the intro. */
static void bink_test_force_enable(void) {
    if (!getenv("FC3_BINK_FORCE")) return;
    uint32_t mgr = 0;
    memcpy(&mgr, (const void *)(uintptr_t)0x11e3504c, sizeof mgr);
    if (mgr) {
        uint8_t one = 1;
        memcpy((void *)(uintptr_t)(mgr + 0x2c), &one, 1);
    }
}

int32_t bink_Open(int32_t name, int32_t flags) {
    uint32_t w = 1280, h = 720, frames = 20, fps = 30, fpsdiv = 1;
    uint32_t u = (uint32_t)name;
    uint32_t head[8] = {0};
    int parsed = 0;
    if (u >= 0x20000000u && u < 0x70000000u) {
        memcpy(head, (const void *)(uintptr_t)u, sizeof head);
        /* Bink 1 memory header: "BIKf"/"BIKg"/"BIKh"/"BIKi" (also tolerate reversed marker) */
        if ((head[0] & 0xffffffu) == 0x004b4942u || (head[0] & 0xffffffu) == 0x004b4946u) {
            uint32_t f = head[2];
            w = rd(u, 0x14);
            h = rd(u, 0x18);
            uint32_t fr = rd(u, 0x1c), fd = rd(u, 0x20);
            if (f >= 1 && f < 100000 && w >= 16 && w <= 4096 && h >= 16 && h <= 4096) {
                frames = f > 30 ? 30 : f;
                if (fr && fd) { fps = fr; fpsdiv = fd; }
                parsed = 1;
            }
        }
    }
    uint32_t hnd = w32_guest_alloc(H_SIZE);
    if (!hnd) return 0;
    memset((void *)(uintptr_t)hnd, 0, H_SIZE);
    wr(hnd, H_W, w);
    wr(hnd, H_H, h);
    wr(hnd, H_FRAMES, frames);
    /* Far Cry 3's cinematic player checks [handle+0xc] > 1 before it treats the
       stream as live, so start at frame 2 (Bink itself normally reports the next
       frame to decode, which is 2 right after open). */
    wr(hnd, H_FRAMENUM, 2);
    wr(hnd, H_LAST, 2);
    wr(hnd, H_FPS, fps);
    wr(hnd, H_FPSDIV, fpsdiv);
    wr(hnd, H_READERR, 0);
    wr(hnd, H_FLAGS, (uint32_t)flags);
    wr(hnd, H_BUFPTR, 0);
    wr(hnd, H_MAGIC, 0x42494e4bu);
    if (bink_log_on())
        w32_log("bink: BinkOpen(%#x, %#x) head=%08x %08x %08x %08x parsed=%d %ux%u frames=%u fps=%u/%u -> %#x",
                u, (unsigned)flags, head[0], head[1], head[2], head[3], parsed, w, h, frames, fps, fpsdiv, hnd);
    return (int32_t)hnd;
}

int32_t bink_OpenDirectSound(int32_t param) {
    (void)param;
    return 1;
}

int32_t bink_SetSoundSystem(int32_t open, int32_t param) {
    (void)open; (void)param;
    return 1;
}

int32_t bink_SetMemory(int32_t a, int32_t f) { (void)a; (void)f; return 0; }

int32_t bink_GetFrameBuffersInfo(int32_t handle, int32_t buf) {
    uint32_t h = (uint32_t)handle, b = (uint32_t)buf;
    if (!h || !b) return 0;
    memset((void *)(uintptr_t)b, 0, 0x78);
    wr(b, 0x00u, 2);              /* TotalFrames (BINKMAXFRAMEBUFFERS) */
    wr(b, 0x04u, rd(h, H_W));     /* YABufferWidth */
    wr(b, 0x08u, rd(h, H_H));     /* YABufferHeight */
    wr(b, 0x0cu, rd(h, H_W) / 2); /* cRcBBufferWidth */
    wr(b, 0x10u, rd(h, H_H) / 2); /* cRcBBufferHeight */
    wr(b, 0x14u, rd(h, H_FRAMENUM)); /* FrameNum */
    /* all four BINKPLANE.Allocate fields stay 0: no engine textures are created,
       which is sufficient for completion and keeps the path safe without pixels */
    wr(h, H_BUFPTR, b);
    if (bink_log_on()) w32_log("bink: GetFrameBuffersInfo(%#x,%#x) w=%u h=%u", h, b, rd(h, H_W), rd(h, H_H));
    return 0;
}

int32_t bink_RegisterFrameBuffers(int32_t handle, int32_t buf) {
    uint32_t h = (uint32_t)handle, b = (uint32_t)buf;
    if (h && b) wr(h, H_BUFPTR, b);
    if (bink_log_on()) w32_log("bink: RegisterFrameBuffers(%#x,%#x)", h, b);
    return 0;
}

int32_t bink_DoFrame(int32_t handle) {
    uint32_t h = (uint32_t)handle;
    if (!h) return 0;
    uint32_t b = rd(h, H_BUFPTR);
    if (b) wr(b, 0x14u, rd(h, H_FRAMENUM));
    if (bink_log_on()) w32_log("bink: DoFrame frame=%u/%u", rd(h, H_FRAMENUM), rd(h, H_FRAMES));
    return 0;
}

int32_t bink_NextFrame(int32_t handle) {
    uint32_t h = (uint32_t)handle;
    if (!h) return 0;
    uint32_t f = rd(h, H_FRAMENUM), n = rd(h, H_FRAMES);
    if (f < n) f++;
    else f = 1;
    wr(h, H_FRAMENUM, f);
    wr(h, H_LAST, f);
    uint32_t b = rd(h, H_BUFPTR);
    if (b) wr(b, 0x14u, f);
    if (bink_log_on()) w32_log("bink: NextFrame -> %u/%u", f, n);
    return 0;
}

int32_t bink_Goto(int32_t handle, int32_t frame, int32_t flags) {
    uint32_t h = (uint32_t)handle;
    if (!h) return 0;
    uint32_t n = rd(h, H_FRAMES);
    uint32_t f = (uint32_t)frame;
    if (f < 1) f = 1;
    if (f > n) f = n;
    wr(h, H_FRAMENUM, f);
    wr(h, H_LAST, f);
    if (bink_log_on()) w32_log("bink: Goto(%u,%#x) -> frame %u/%u", (unsigned)frame, (unsigned)flags, f, n);
    return 0;
}

int32_t bink_SetWillLoop(int32_t handle, int32_t loop) {
    (void)handle;
    if (bink_log_on()) w32_log("bink: SetWillLoop(%d)", loop);
    return 0;
}

int32_t bink_Pause(int32_t handle, int32_t pause) {
    uint32_t h = (uint32_t)handle;
    if (pause) bink_test_force_enable();
    if (bink_log_on()) w32_log("bink: Pause(%d) h=%#x frame=%u/%u", pause, h, h ? rd(h, H_FRAMENUM) : 0, h ? rd(h, H_FRAMES) : 0);
    return 0;
}

int32_t bink_Wait(int32_t handle) {
    uint32_t h = (uint32_t)handle;
    if (bink_log_on()) w32_log("bink: Wait(%#x) frame=%u/%u", h, h ? rd(h, H_FRAMENUM) : 0, h ? rd(h, H_FRAMES) : 0);
    return 0;
}

int32_t bink_ShouldSkip(int32_t handle) {
    uint32_t h = (uint32_t)handle;
    if (bink_log_on()) w32_log("bink: ShouldSkip(%#x) frame=%u/%u", h, h ? rd(h, H_FRAMENUM) : 0, h ? rd(h, H_FRAMES) : 0);
    return 0;
}

int32_t bink_ControlBackgroundIO(int32_t handle, int32_t control) {
    (void)handle; (void)control;
    return 0;
}

int32_t bink_SetSoundTrack(int32_t total, int32_t tracks) {
    (void)total; (void)tracks;
    return 0;
}

int32_t bink_SetVolume(int32_t handle, int32_t trackid, int32_t volume) {
    (void)handle; (void)trackid; (void)volume;
    return 0;
}

int32_t bink_GetRealtime(int32_t handle, int32_t run, int32_t frames) {
    uint32_t h = (uint32_t)handle, r = (uint32_t)run;
    if (r) {
        memset((void *)(uintptr_t)r, 0, 0x38);
        wr(r, 0x00u, h ? rd(h, H_FRAMENUM) : 0);
        wr(r, 0x04u, h ? rd(h, H_FPS) : 30);
        wr(r, 0x08u, h ? rd(h, H_FPSDIV) : 1);
        wr(r, 0x0cu, (uint32_t)frames);
    }
    return 0;
}

int32_t bink_Close(int32_t handle) {
    uint32_t h = (uint32_t)handle;
    if (h) wr(h, H_MAGIC, 0);
    if (bink_log_on()) w32_log("bink: Close(%#x)", h);
    return 0;
}
