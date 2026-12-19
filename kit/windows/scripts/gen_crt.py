#!/usr/bin/env python3
"""gen_crt.py - emit src/gen/crt_shims.c + add shim bindings for the MSVC runtime DLLs a target imports.

MSVCR100/MSVCP100 are **cdecl** (arity 0) and are *shimmed*, not lifted: the C runtime surface maps onto libc,
and anything unknown becomes a logging stub so the boot log names it instead of crashing.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lift_pe import PE

# name -> (C body expression using a0..a3, needs)
IMPL = {
    "memcpy": "memcpy((void *)(uintptr_t)a0, (const void *)(uintptr_t)a1, (size_t)a2)",
    "memmove": "memmove((void *)(uintptr_t)a0, (const void *)(uintptr_t)a1, (size_t)a2)",
    "memset": "memset((void *)(uintptr_t)a0, (int)a1, (size_t)a2)",
    "memcmp": "(int)memcmp((const void *)(uintptr_t)a0, (const void *)(uintptr_t)a1, (size_t)a2)",
    "memchr": "(int)(uintptr_t)memchr((const void *)(uintptr_t)a0, (int)a1, (size_t)a2)",
    "strlen": "(int)strlen((const char *)(uintptr_t)a0)",
    "strcpy": "(int)(uintptr_t)strcpy((char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "strncpy": "(int)(uintptr_t)strncpy((char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, (size_t)a2)",
    "strcat": "(int)(uintptr_t)strcat((char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "strncat": "(int)(uintptr_t)strncat((char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, (size_t)a2)",
    "strcmp": "(int)strcmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "strncmp": "(int)strncmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, (size_t)a2)",
    "strchr": "(int)(uintptr_t)strchr((const char *)(uintptr_t)a0, (int)a1)",
    "strrchr": "(int)(uintptr_t)strrchr((const char *)(uintptr_t)a0, (int)a1)",
    "strstr": "(int)(uintptr_t)strstr((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "strcspn": "(int)strcspn((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "strspn": "(int)strspn((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "strpbrk": "(int)(uintptr_t)strpbrk((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "strdup": "(int)(uintptr_t)strdup((const char *)(uintptr_t)a0)",
    "_stricmp": "(int)strcasecmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "_strnicmp": "(int)strncasecmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, (size_t)a2)",
    "memcpy_s": "w32_memcpy_s(a0, a1, a2, a3)",
    "strcpy_s": "(int)(strncpy((char *)(uintptr_t)a0, (const char *)(uintptr_t)a2, (size_t)a1) ? 0 : 0)",
    "strncpy_s": "(int)(strncpy((char *)(uintptr_t)a0, (const char *)(uintptr_t)a2, (size_t)a1) ? 0 : 0)",
    "strcat_s": "(int)(strncat((char *)(uintptr_t)a0, (const char *)(uintptr_t)a2, (size_t)a1) ? 0 : 0)",
    "malloc": "(int)(uintptr_t)malloc((size_t)a0)",
    "calloc": "(int)(uintptr_t)calloc((size_t)a0, (size_t)a1)",
    "realloc": "(int)(uintptr_t)realloc((void *)(uintptr_t)a0, (size_t)a1)",
    "free": "(free((void *)(uintptr_t)a0), 0)",
    "_malloc": "(int)(uintptr_t)malloc((size_t)a0)",
    "_calloc": "(int)(uintptr_t)calloc((size_t)a0, (size_t)a1)",
    "_realloc": "(int)(uintptr_t)realloc((void *)(uintptr_t)a0, (size_t)a1)",
    "_free": "(free((void *)(uintptr_t)a0), 0)",
    "??2@YAPAXI@Z": "(int)(uintptr_t)malloc((size_t)a0)",                 # operator new
    "??_U@YAPAXI@Z": "(int)(uintptr_t)malloc((size_t)a0)",                # operator new[]
    "??3@YAXPAX@Z": "(free((void *)(uintptr_t)a0), 0)",                   # operator delete
    "??_V@YAXPAX@Z": "(free((void *)(uintptr_t)a0), 0)",                  # operator delete[]
    "strtol": "(int)strtol((const char *)(uintptr_t)a0, (char **)(uintptr_t)a1, (int)a2)",
    "strtoul": "(int)(uint32_t)strtoul((const char *)(uintptr_t)a0, (char **)(uintptr_t)a1, (int)a2)",
    "strtod": "(int)0", "atof": "(int)0",
    "atoi": "(int)atoi((const char *)(uintptr_t)a0)",
    "abs": "(int)abs((int)a0)", "labs": "(int)labs((int)a0)",
    "ldiv": "(int)((uint64_t)labs(a0) | ((uint64_t)0 << 32))",
    "rand": "(int)rand()", "srand": "(srand((unsigned)a0), 0)",
    "time": "(int)time((time_t *)(uintptr_t)a0)",
    "clock": "(int)clock()",
    "qsort": "(qsort((void *)(uintptr_t)a0, (size_t)a1, (size_t)a2, (int (*)(const void *, const void *))w32_qsort_cb), 0)",
    "bsearch": "(int)(uintptr_t)bsearch((const void *)(uintptr_t)a0, (const void *)(uintptr_t)a1, (size_t)a2, (size_t)a3, (int (*)(const void *, const void *))w32_qsort_cb)",
    "floor": "(int)(uintptr_t)&w32_floor_dummy", "ceil": "(int)(uintptr_t)&w32_ceil_dummy",
    "sqrt": "(int)(uintptr_t)&w32_sqrt_dummy",
    "tolower": "(int)tolower((int)a0)", "toupper": "(int)toupper((int)a0)",
    "islower": "(int)islower((int)a0)", "isupper": "(int)isupper((int)a0)",
    "isalpha": "(int)isalpha((int)a0)", "isdigit": "(int)isdigit((int)a0)",
    "isspace": "(int)isspace((int)a0)", "iscntrl": "(int)iscntrl((int)a0)",
    "ispunct": "(int)ispunct((int)a0)", "isalnum": "(int)isalnum((int)a0)",
    "abort": "(w32_log(\"crt abort\"), abort(), 0)", "exit": "(w32_log(\"crt exit(%d)\"), exit((int)a0), 0)",
    "_exit": "(_exit((int)a0), 0)",
    "_errno": "(int)(uintptr_t)w32_errno_cell()",
    "__set_app_type": "(0)", "_set_app_type": "(0)",
    "feof": "(int)0", "ferror": "(int)0", "fclose": "(int)fclose((FILE *)(uintptr_t)a0)",
    "fflush": "(int)fflush((FILE *)(uintptr_t)a0)",
    "fopen": "(int)(uintptr_t)fopen((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "freopen": "(int)(uintptr_t)freopen((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, (FILE *)(uintptr_t)a2)",
    "fread": "(int)fread((void *)(uintptr_t)a0, (size_t)a1, (size_t)a2, (FILE *)(uintptr_t)a3)",
    "fwrite": "(int)fwrite((const void *)(uintptr_t)a0, (size_t)a1, (size_t)a2, (FILE *)(uintptr_t)a3)",
    "fseek": "(int)fseek((FILE *)(uintptr_t)a0, (long)a1, (int)a2)",
    "ftell": "(int)ftell((FILE *)(uintptr_t)a0)",
    "sprintf": "(int)sprintf((char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, a2, a3)",
    "snprintf": "(int)snprintf((char *)(uintptr_t)a0, (size_t)a1, (const char *)(uintptr_t)a2, a3, a4)",
    "_snprintf": "(int)snprintf((char *)(uintptr_t)a0, (size_t)a1, (const char *)(uintptr_t)a2, a3, a4)",
    "_snprintf_s": "(int)snprintf((char *)(uintptr_t)a0, (size_t)a1, (size_t)a2, (const char *)(uintptr_t)a3, a4)",
    "sscanf": "(int)sscanf((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, a2, a3)",
    "vsprintf": "(int)vsprintf((char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, *(va_list *)(uintptr_t)&a2)",
    "vsnprintf": "(int)vsnprintf((char *)(uintptr_t)a0, (size_t)a1, (const char *)(uintptr_t)a2, *(va_list *)(uintptr_t)&a3)",
    "_vsnprintf": "(int)vsnprintf((char *)(uintptr_t)a0, (size_t)a1, (const char *)(uintptr_t)a2, *(va_list *)(uintptr_t)&a3)",
    "fprintf": "(int)fprintf((FILE *)(uintptr_t)a0, (const char *)(uintptr_t)a1, a2, a3)",
    "printf": "(int)printf((const char *)(uintptr_t)a0, a1, a2)",
    "puts": "(int)puts((const char *)(uintptr_t)a0)",
    "putchar": "(int)putchar((int)a0)",
    "getchar": "(int)getchar()",
    "getc": "(int)getc((FILE *)(uintptr_t)a0)",
    "fgetc": "(int)fgetc((FILE *)(uintptr_t)a0)",
    "fputc": "(int)fputc((int)a0, (FILE *)(uintptr_t)a1)",
    "strerror": "(int)(uintptr_t)strerror((int)a0)",
    "_controlfp": "(int)w32_controlfp()",
    "_controlfp_s": "(int)w32_controlfp_s((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "__getmainargs": "w32_getmainargs(a0, a1, a2, a3, a4)",
    "_getmainargs": "w32_getmainargs(a0, a1, a2, a3, a4)",
    "__p___argc": "(int)(uintptr_t)&w32_argc_global",
    "__p___argv": "(int)(uintptr_t)&w32_argv_global",
    "_set_new_handler": "(int)a0",
    "_set_error_mode": "(int)0",
    "_CrtSetReportMode": "(int)0",
    "_CrtSetReportFile": "(int)0",
    "__CxxThrowException": "(w32_throw((uint32_t)a0, (uint32_t)a1), 0)",
    "_CxxThrowException": "(w32_throw((uint32_t)a0, (uint32_t)a1), 0)",
    "__CxxFrameHandler3": "(int)w32_cxxframehandler3(a0, a1, a2, a3)",
    "_beginthreadex": "(int)w32_beginthreadex(a0, a1, a2, a3, a4, a5)",
    "_onexit": "(int)w32_onexit((uint32_t)a0)",
    "__dllonexit": "(int)a0",
    "_initterm": "(w32_initterm((uint32_t)a0, (uint32_t)a1), 0)",
    "_lock": "(w32_lock((uint32_t)a0), 0)",
    "_unlock": "(w32_unlock((uint32_t)a0), 0)",
    "_invoke_watson": "(w32_invoke_watson(), 0)",
    "_crt_debugger_hook": "(0)",
    "?terminate@@YAXXZ": "(w32_terminate(), 0)",
    "_amsg_exit": "w32_amsg_exit(a0)",
    "__amsg_exit": "w32_amsg_exit(a0)",
    "_wassert": "(w32_wassert((uint32_t)a0, (uint32_t)a1, (uint32_t)a2, (uint32_t)a3), 0)",
    "localeconv": "(int)(uintptr_t)localeconv()",
    "strcoll": "(int)strcoll((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "__libm_sse2_sin": "(int)(uintptr_t)&w32_sin_dummy",
    "__libm_sse2_cos": "(int)(uintptr_t)&w32_cos_dummy",
    "__libm_sse2_tan": "(int)(uintptr_t)&w32_tan_dummy",
    "__libm_sse2_pow": "(int)(uintptr_t)&w32_pow_dummy",
    "__libm_sse2_log": "(int)(uintptr_t)&w32_log_dummy",
    "__libm_sse2_log10": "(int)(uintptr_t)&w32_log_dummy",
    "__libm_sse2_atan": "(int)(uintptr_t)&w32_atan_dummy",
    "__libm_sse2_atan2": "(int)(uintptr_t)&w32_atan2_dummy",
    "__libm_sse2_sinf": "(int)(uintptr_t)&w32_sin_dummy",
    "__libm_sse2_cosf": "(int)(uintptr_t)&w32_cos_dummy",
    "__libm_sse2_tanf": "(int)(uintptr_t)&w32_tan_dummy",
    "__libm_sse2_powf": "(int)(uintptr_t)&w32_pow_dummy",
    "__libm_sse2_logf": "(int)(uintptr_t)&w32_log_dummy",
    "__libm_sse2_log10f": "(int)(uintptr_t)&w32_log_dummy",
    "__libm_sse2_atanf": "(int)(uintptr_t)&w32_atan_dummy",
    "__libm_sse2_acosf": "(int)(uintptr_t)&w32_acos_dummy",
    "__libm_sse2_asinf": "(int)(uintptr_t)&w32_asin_dummy",
    "_CIasin": "(int)(uintptr_t)&w32_asin_dummy", "_CIacos": "(int)(uintptr_t)&w32_acos_dummy",
    "_CIpow": "(int)(uintptr_t)&w32_pow_dummy", "_CIfmod": "(int)(uintptr_t)&w32_fmod_dummy",
    "modf": "(int)(uintptr_t)&w32_modf_dummy",
    "strtod": "(int)(intptr_t)w32_strtod((const char *)(uintptr_t)a0, (char **)(uintptr_t)a1)",
    "atof": "(int)(intptr_t)w32_atof((const char *)(uintptr_t)a0)",
    "swscanf": "(int)0", "wcsstr": "(int)(uintptr_t)wcsstr((const wchar_t *)(uintptr_t)a0, (const wchar_t *)(uintptr_t)a1)",
    "_gcvt": "w32_gcvt(w32_dbl_at(a0, a1), a2 & 0xFFFF, (char *)(uintptr_t)a3)",
}


def gen_names(pe, dll):
    return [i for i in pe.imports if i["dll"].lower() == dll.lower() and i["name"]]


def ident(name):
    out = []
    for ch in name:
        out.append(ch if (ch.isalnum() or ch == "_") else "_")
    s = "".join(out)
    return "m_" + s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pe", nargs="+")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    pes = [PE(p) for p in a.pe]
    names = sorted({i["name"] for pe in pes for i in pe.imports
                    if i["dll"].lower() in ("msvcr100.dll", "msvcp100.dll", "msvcr90.dll", "msvcr80.dll")})
    if not names:
        print("no CRT imports")
        return
    with open(a.out, "w") as f:
        w = f.write
        w('/* GENERATED by gen_crt.py - MSVC runtime shims (cdecl). */\n')
        w('#include <ctype.h>\n#include <math.h>\n#include <stdint.h>\n#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n#include <strings.h>\n#include <time.h>\n\n#include "w32.h"\n\n')
        w('extern int32_t w32_qsort_cb(int32_t, int32_t);\n')
        for n in ("sin", "cos", "tan", "asin", "acos", "atan", "atan2", "pow", "log", "fmod", "floor", "ceil",
                  "sqrt", "modf"):
            w(f"extern double w32_{n}_dummy(double, ...);\n")
        w("extern double w32_atof(const char *);\n")
        w("extern double w32_strtod(const char *, char **);\n")
        w("extern int32_t w32_gcvt(double, int32_t, char *);\n")
        w("extern int32_t w32_controlfp(void);\n")
        w("extern int32_t w32_controlfp_s(uint32_t, uint32_t, uint32_t);\n")
        w("extern void w32_throw(uint32_t, uint32_t);\n")
        w("extern int32_t w32_cxxframehandler3(int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_getmainargs(int32_t, int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_amsg_exit(int32_t);\n")
        w("extern int32_t *w32_errno_cell(void);\n")
        w("extern int32_t w32_argc_global, w32_argv_global;\n")
        w("extern int32_t w32_beginthreadex(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_onexit(uint32_t);\n")
        w("extern int32_t w32_initterm(uint32_t, uint32_t);\n")
        w("extern void w32_lock(uint32_t);\n")
        w("extern void w32_unlock(uint32_t);\n")
        w("extern void w32_invoke_watson(void);\n")
        w("extern void w32_terminate(void);\n")
        w("extern void w32_wassert(uint32_t, uint32_t, uint32_t, uint32_t);\n")
        w("extern int32_t w32_cxxframehandler3(int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_getmainargs(int32_t, int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_amsg_exit(int32_t);\n")
        w("extern int32_t *w32_errno_cell(void);\n")
        w("extern int32_t w32_argc_global, w32_argv_global;\n")
        for n in names:
            body = IMPL.get(n)
            if body:
                w(f"int32_t {ident(n)}(int32_t a0, int32_t a1, int32_t a2, int32_t a3, int32_t a4, int32_t a5,\n"
                  f"    int32_t a6, int32_t a7, int32_t a8, int32_t a9, int32_t a10, int32_t a11) {{\n"
                  f"    return (int32_t)({body});\n}}\n")
            else:
                w(f"int32_t {ident(n)}(int32_t a0, int32_t a1, int32_t a2, int32_t a3, int32_t a4, int32_t a5,\n"
                  f"    int32_t a6, int32_t a7, int32_t a8, int32_t a9, int32_t a10, int32_t a11) {{\n"
                  f"    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;\n"
                  f"    (void)a6; (void)a7; (void)a8; (void)a9; (void)a10; (void)a11;\n"
                  f'    w32_log("CRT stub {n}");\n'
                  f"    return 0;\n}}\n")
    # mapping module for w32_shims
    os.makedirs(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "gen"), exist_ok=True)
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "gen", "crt_map.py"), "w") as f:
        f.write("MAP = {\n")
        for n in names:
            for d in ("msvcr100.dll", "msvcp100.dll", "msvcr90.dll", "msvcr80.dll"):
                if any(i["dll"].lower() == d and i["name"] == n for pe in pes for i in pe.imports):
                    f.write(f'    ("{d}", {n!r}): ("{ident(n)}", 0),\n')
        f.write("}\n")
    print(f"{a.out}: {len(names)} CRT shims ({sum(1 for n in names if n in IMPL)} implemented)")


if __name__ == "__main__":
    main()
