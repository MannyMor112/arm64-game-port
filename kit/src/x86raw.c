/* x86raw.c - lifted-convention raw shims for ELF imports with non-generic SysV ABI. */
#include "cd_rt.h"
#include "x86va.h"
#include <elf.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define POP_RET(v) do { rsp += 8; rax = (uint64_t)(v); return rax; } while (0)

CD_X86ENTRY uint64_t __x86raw___tls_get_addr(void) {
    const uint64_t *ti = (const uint64_t *)(uintptr_t)rdi;
    uint64_t mod = ti[0], off = ti[1];
    for (int i = 0; i < df_nimages; i++)
        if (df_images[i].tls_module == (int)mod)
            POP_RET(DF_TP + (uint64_t)df_images[i].tls_off + off);
    cd_fatal("__tls_get_addr: unknown TLS module %llu", (unsigned long long)mod);
}

void df_register_atexit(uint64_t fn, uint64_t arg, int cxa);
CD_X86ENTRY uint64_t __x86raw___cxa_atexit(void) { df_register_atexit(rdi, rsi, 1); POP_RET(0); }
CD_X86ENTRY uint64_t __x86raw_atexit(void) { df_register_atexit(rdi, 0, 0); POP_RET(0); }
CD_X86ENTRY uint64_t __x86raw___cxa_thread_atexit_impl(void) { POP_RET(0); }
CD_X86ENTRY uint64_t __x86raw___cxa_finalize(void) { POP_RET(0); }
static uint64_t find_image_eh_frame(const struct df_image *m) {
    if (!m || m->lo != 0 || m->hi_file < sizeof(Elf64_Ehdr)) return 0;
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)(uintptr_t)m->B;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0) return 0;
    if (eh->e_phoff == 0 || eh->e_phentsize != sizeof(Elf64_Phdr)) return 0;
    if (eh->e_phoff + (uint64_t)eh->e_phnum * sizeof(Elf64_Phdr) > m->hi_mem) return 0;
    const Elf64_Phdr *ph = (const Elf64_Phdr *)(uintptr_t)(m->B + eh->e_phoff);
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == PT_GNU_EH_FRAME)
            return m->B + ph[i].p_vaddr;
    }
    return 0;
}

CD_X86ENTRY uint64_t __x86raw__dl_find_object(void) {
    uint64_t pc = rdi;
    uint8_t *res = (uint8_t *)(uintptr_t)rsi;
    int idx = df_image_of(pc);
    if (idx < 0 || !res) POP_RET((uint64_t)-1);
    const struct df_image *m = &df_images[idx];
    memset(res, 0, 64);
    uint64_t zero = 0;
    uint64_t map_start = m->B + m->lo;
    uint64_t map_end = m->B + m->hi_mem;
    uint64_t eh_frame = find_image_eh_frame(m);
    memcpy(res + 0x00, &zero, 8);
    memcpy(res + 0x08, &map_start, 8);
    memcpy(res + 0x10, &map_end, 8);
    memcpy(res + 0x18, &zero, 8);
    memcpy(res + 0x20, &eh_frame, 8);
    POP_RET(0);
}

CD_X86ENTRY uint64_t __x86raw_dl_iterate_phdr(void) {
    uint64_t cb = rdi, data = rsi;
    for (int i = 0; i < df_nimages; i++) {
        const struct df_image *m = &df_images[i];
        if (m->lo != 0 || m->hi_file < sizeof(Elf64_Ehdr)) continue;
        const Elf64_Ehdr *eh = (const Elf64_Ehdr *)(uintptr_t)m->B;
        if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0) continue;
        rsp -= 64;
        uint64_t info_va = rsp;
        uint8_t *info = (uint8_t *)(uintptr_t)info_va;
        memset(info, 0, 64);
        uint64_t addr = m->B;
        uint64_t name = (uint64_t)(uintptr_t)m->name;
        uint64_t phdr = m->B + eh->e_phoff;
        uint16_t phnum = eh->e_phnum;
        memcpy(info + 0x00, &addr, 8);
        memcpy(info + 0x08, &name, 8);
        memcpy(info + 0x10, &phdr, 8);
        memcpy(info + 0x18, &phnum, 2);
        int r = (int)(int32_t)cd_x86_call3(cb, info_va, 64, data);
        rsp += 64;
        if (r != 0) POP_RET((int64_t)r);
    }
    POP_RET(0);
}
CD_X86ENTRY uint64_t __x86raw___register_frame_info(void) { POP_RET(0); }
CD_X86ENTRY uint64_t __x86raw___deregister_frame_info(void) { POP_RET(0); }

#define RAW_BEGIN(nfixed) uint64_t rsa[22]; struct x86_va_list ap; cd_x86va_from_regs(&ap, rsa, nfixed)

CD_X86ENTRY uint64_t __x86raw_printf(void) {
    RAW_BEGIN(1); int r = cd_x86_vfprintf(stdout, (const char *)(uintptr_t)rsa[0], &ap); POP_RET((int64_t)r);
}
CD_X86ENTRY uint64_t __x86raw_fprintf(void) {
    RAW_BEGIN(2); int r = cd_x86_vfprintf((FILE *)(uintptr_t)rsa[0], (const char *)(uintptr_t)rsa[1], &ap); POP_RET((int64_t)r);
}
CD_X86ENTRY uint64_t __x86raw_sprintf(void) {
    RAW_BEGIN(2); int r = cd_x86_vsnprintf((char *)(uintptr_t)rsa[0], (size_t)1 << 30, (const char *)(uintptr_t)rsa[1], &ap);
    POP_RET((int64_t)r);
}
CD_X86ENTRY uint64_t __x86raw___sprintf_chk(void) {
    RAW_BEGIN(4); int r = cd_x86_vsnprintf((char *)(uintptr_t)rsa[0], (size_t)rsa[2], (const char *)(uintptr_t)rsa[3], &ap);
    POP_RET((int64_t)r);
}
CD_X86ENTRY uint64_t __x86raw_snprintf(void) {
    RAW_BEGIN(3); int r = cd_x86_vsnprintf((char *)(uintptr_t)rsa[0], (size_t)rsa[1], (const char *)(uintptr_t)rsa[2], &ap);
    POP_RET((int64_t)r);
}
CD_X86ENTRY uint64_t __x86raw___snprintf_chk(void) {
    RAW_BEGIN(5);
    if (rsa[3] < rsa[1]) cd_fatal("*** buffer overflow detected ***: __snprintf_chk");
    int r = cd_x86_vsnprintf((char *)(uintptr_t)rsa[0], (size_t)rsa[1], (const char *)(uintptr_t)rsa[4], &ap);
    POP_RET((int64_t)r);
}
CD_X86ENTRY uint64_t __x86raw_sscanf(void) {
    RAW_BEGIN(2); int r = cd_x86_vsscanf((const char *)(uintptr_t)rsa[0], (const char *)(uintptr_t)rsa[1], &ap);
    POP_RET((int64_t)r);
}
CD_X86ENTRY uint64_t __x86raw___isoc23_sscanf(void) { return __x86raw_sscanf(); }
CD_X86ENTRY uint64_t __x86raw___isoc23_strtol(void) {
    long r = strtol((const char *)(uintptr_t)rdi, (char **)(uintptr_t)rsi, (int)rdx);
    POP_RET((int64_t)r);
}
void aa_sj_save(uint64_t *env, uint64_t rsp_after, uint64_t pc);
__attribute__((noreturn)) void aa_sj_longjmp(const uint64_t *env, uint64_t val);
CD_X86ENTRY uint64_t __x86raw__setjmp(void) {
    aa_sj_save((uint64_t *)(uintptr_t)rdi, rsp + 8, *(const uint64_t *)(uintptr_t)rsp);
    POP_RET(0);
}
CD_X86ENTRY uint64_t __x86raw___longjmp_chk(void) { aa_sj_longjmp((const uint64_t *)(uintptr_t)rdi, rsi); }

CD_X86ENTRY uint64_t __x86raw_asprintf(void) {
    RAW_BEGIN(2);
    char **strp = (char **)(uintptr_t)rsa[0];
    const char *fmt = (const char *)(uintptr_t)rsa[1];
    struct x86_va_list ap2 = ap;
    int n = cd_x86_vsnprintf(0, 0, fmt, &ap2);
    if (n < 0) { if (strp) *strp = 0; POP_RET((int64_t)-1); }
    char *buf = malloc((size_t)n + 1);
    if (!buf) { if (strp) *strp = 0; POP_RET((int64_t)-1); }
    cd_x86_vsnprintf(buf, (size_t)n + 1, fmt, &ap);
    if (strp) *strp = buf; else free(buf);
    POP_RET((int64_t)n);
}

CD_X86ENTRY uint64_t __x86raw_dprintf(void) {
    RAW_BEGIN(2);
    int fd = (int)rsa[0];
    const char *fmt = (const char *)(uintptr_t)rsa[1];
    struct x86_va_list ap2 = ap;
    int n = cd_x86_vsnprintf(0, 0, fmt, &ap2);
    if (n < 0) POP_RET((int64_t)-1);
    char sbuf[1024];
    char *buf = ((size_t)n < sizeof sbuf) ? sbuf : malloc((size_t)n + 1);
    if (!buf) POP_RET((int64_t)-1);
    cd_x86_vsnprintf(buf, (size_t)n + 1, fmt, &ap);
    int wrote = 0;
    while (wrote < n) {
        ssize_t w = write(fd, buf + wrote, (size_t)(n - wrote));
        if (w < 0) { if (errno == EINTR) continue; wrote = -1; break; }
        wrote += (int)w;
    }
    if (buf != sbuf) free(buf);
    POP_RET((int64_t)wrote);
}

/* ---- libvorbisfile: ov_open_callbacks passes 32-byte ov_callbacks by value on x86 stack ---- */
struct wz_ov_callbacks {
    size_t (*read_func)(void *ptr, size_t size, size_t nmemb, void *datasource);
    int (*seek_func)(void *datasource, int64_t offset, int whence);
    int (*close_func)(void *datasource);
    long (*tell_func)(void *datasource);
};
struct wz_ov_ctx {
    uint64_t x86_ds;
    uint64_t fn_read, fn_seek, fn_close, fn_tell;
};
static size_t wz_ov_read(void *ptr, size_t size, size_t nmemb, void *ds) {
    struct wz_ov_ctx *c = (struct wz_ov_ctx *)ds;
    return (size_t)cd_x86_call4(c->fn_read, (uint64_t)(uintptr_t)ptr, (uint64_t)size, (uint64_t)nmemb, c->x86_ds);
}
static int wz_ov_seek(void *ds, int64_t offset, int whence) {
    struct wz_ov_ctx *c = (struct wz_ov_ctx *)ds;
    return (int)(int32_t)cd_x86_call3(c->fn_seek, c->x86_ds, (uint64_t)offset, (uint64_t)(int64_t)whence);
}
static int wz_ov_close(void *ds) {
    struct wz_ov_ctx *c = (struct wz_ov_ctx *)ds;
    int r = c->fn_close ? (int)(int32_t)cd_x86_call1(c->fn_close, c->x86_ds) : 0;
    free(c);
    return r;
}
static long wz_ov_tell(void *ds) {
    struct wz_ov_ctx *c = (struct wz_ov_ctx *)ds;
    return (long)(int64_t)cd_x86_call1(c->fn_tell, c->x86_ds);
}

CD_X86ENTRY uint64_t __x86raw_ov_open_callbacks(void) {
    uint64_t x86_ds = rdi;
    void *vf = (void *)(uintptr_t)rsi;
    const char *initial = (const char *)(uintptr_t)rdx;
    long ibytes = (long)(int64_t)rcx;
    const uint64_t *stk_cbs = (const uint64_t *)(uintptr_t)(rsp + 8);
    int (*real_ov)(void *, void *, const char *, long, struct wz_ov_callbacks) =
        (int (*)(void *, void *, const char *, long, struct wz_ov_callbacks))cd_dlsym("ov_open_callbacks");
    if (!real_ov) cd_fatal("ov_open_callbacks missing from host libvorbisfile");
    struct wz_ov_ctx *ctx = calloc(1, sizeof *ctx);
    if (!ctx) POP_RET((uint64_t)-1);
    ctx->x86_ds = x86_ds;
    ctx->fn_read = stk_cbs[0]; ctx->fn_seek = stk_cbs[1];
    ctx->fn_close = stk_cbs[2]; ctx->fn_tell = stk_cbs[3];
    struct wz_ov_callbacks ncbs = {
        ctx->fn_read ? wz_ov_read : 0,
        ctx->fn_seek ? wz_ov_seek : 0,
        wz_ov_close,
        ctx->fn_tell ? wz_ov_tell : 0,
    };
    cd_gil_leave();
    int r = real_ov(ctx, vf, initial, ibytes, ncbs);
    cd_gil_enter();
    if (r != 0) free(ctx);
    POP_RET((int64_t)r);
}

/* ---- x87 stack-passed powl(long double, long double) -> st(0) ---- */
extern uint8_t fpu_stat_TOP CD_HIDDEN;
extern void __df_fpr_store(uint8_t i, double v);
CD_X86ENTRY uint64_t __x86raw_powl(void) {
    double base = *(const double *)(uintptr_t)(rsp + 8);
    double expv = *(const double *)(uintptr_t)(rsp + 24);
    double r = pow(base, expv);
    fpu_stat_TOP = (uint8_t)((fpu_stat_TOP - 1u) & 7u);
    __df_fpr_store(fpu_stat_TOP, r);
    rsp += 8;
    return rax;
}
