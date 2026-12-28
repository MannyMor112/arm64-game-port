#!/usr/bin/env python3
"""gen_crt.py - emit src/gen/crt_shims.c + add shim bindings for the MSVC runtime DLLs a target imports.

MSVCR100/MSVCP100 are **cdecl** (arity 0) and are *shimmed*, not lifted: the C runtime surface maps onto libc,
and anything unknown becomes a logging stub so the boot log names it instead of crashing.
"""
import argparse, re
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
    "strdup": "(int)w32_crt_strdup((uint32_t)a0)",
    "_stricmp": "(int)strcasecmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "_strnicmp": "(int)strncasecmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, (size_t)a2)",
    "memcpy_s": "w32_memcpy_s(a0, a1, a2, a3)",
    "strcpy_s": "(int)(strncpy((char *)(uintptr_t)a0, (const char *)(uintptr_t)a2, (size_t)a1) ? 0 : 0)",
    "strncpy_s": "(int)(strncpy((char *)(uintptr_t)a0, (const char *)(uintptr_t)a2, (size_t)a1) ? 0 : 0)",
    "strcat_s": "(int)(strncat((char *)(uintptr_t)a0, (const char *)(uintptr_t)a2, (size_t)a1) ? 0 : 0)",
    "malloc": "(int)w32_crt_malloc((uint32_t)a0)",
    "calloc": "(int)w32_crt_calloc((uint32_t)a0, (uint32_t)a1)",
    "realloc": "(int)w32_crt_realloc((uint32_t)a0, (uint32_t)a1)",
    "free": "(w32_crt_free((uint32_t)a0), 0)",
    "_malloc": "(int)w32_crt_malloc((uint32_t)a0)",
    "_calloc": "(int)w32_crt_calloc((uint32_t)a0, (uint32_t)a1)",
    "_realloc": "(int)w32_crt_realloc((uint32_t)a0, (uint32_t)a1)",
    "_free": "(w32_crt_free((uint32_t)a0), 0)",
    "??2@YAPAXI@Z": "(int)w32_crt_malloc((uint32_t)a0)",                 # operator new
    "??_U@YAPAXI@Z": "(int)w32_crt_malloc((uint32_t)a0)",                # operator new[]
    "??3@YAXPAX@Z": "(w32_crt_free((uint32_t)a0), 0)",                   # operator delete
    "??_V@YAXPAX@Z": "(w32_crt_free((uint32_t)a0), 0)",                  # operator delete[]
    "?max@?$numeric_limits@M@std@@SAMXZ": "(w32_x87_push(3.4028234663852886e38), 0)", # float max in st0
    "strtol": "w32_strtol32((uint32_t)a0, (uint32_t)a1, a2)",
    "strtoul": "w32_strtoul32((uint32_t)a0, (uint32_t)a1, a2)",
    "strtod": "(int)0", "atof": "(int)0",
    "atoi": "(int)atoi((const char *)(uintptr_t)a0)",
    "abs": "(int)abs((int)a0)", "labs": "(int)labs((int)a0)",
    "ldiv": "w32_ldiv(a0, a1)",
    "rand": "(int)rand()", "srand": "(srand((unsigned)a0), 0)",
    "time": "w32_time64((uint32_t)a0)",
    "clock": "(int)clock()",
    "qsort": "w32_qsort((uint32_t)a0, (uint32_t)a1, (uint32_t)a2, a3)",
    "bsearch": "(int32_t)w32_bsearch((uint32_t)a0, (uint32_t)a1, (uint32_t)a2, (uint32_t)a3, a4)",
    "floor": "w32_libm_stk(0, a0, a1, 0, 0)", "ceil": "w32_libm_stk(1, a0, a1, 0, 0)",
    "sqrt": "w32_libm_stk(2, a0, a1, 0, 0)", "fabs": "w32_libm_stk(3, a0, a1, 0, 0)",
    "modf": "w32_libm_stk(4, a0, a1, a2, 0)",
    "sin": "w32_libm_stk(5, a0, a1, 0, 0)", "cos": "w32_libm_stk(6, a0, a1, 0, 0)",
    "pow": "w32_libm_stk(7, a0, a1, a2, a3)",
    "frexp": "w32_libm_stk(8, a0, a1, a2, 0)", "ldexp": "w32_libm_stk(9, a0, a1, a2, 0)",
    "tan": "w32_libm_stk(10, a0, a1, 0, 0)", "atan2": "w32_libm_stk(11, a0, a1, a2, a3)",
    "tolower": "(int)tolower((int)a0)", "toupper": "(int)toupper((int)a0)",
    "islower": "(int)islower((int)a0)", "isupper": "(int)isupper((int)a0)",
    "isalpha": "(int)isalpha((int)a0)", "isdigit": "(int)isdigit((int)a0)",
    "isspace": "(int)isspace((int)a0)", "iscntrl": "(int)iscntrl((int)a0)",
    "ispunct": "(int)ispunct((int)a0)", "isalnum": "(int)isalnum((int)a0)",
    "abort": "(w32_log(\"crt abort\"), abort(), 0)", "exit": "(w32_log(\"crt exit(%d)\", (int)a0), exit((int)a0), 0)",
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
    "_snprintf_s": "(int)snprintf((char *)(uintptr_t)a0, (size_t)a1, (const char *)(uintptr_t)a3, a4)",
    "sscanf": "w32_sscanf((uint32_t)a0, (uint32_t)a1, w32_guest_esp() + 12)",
    "vsprintf": "w32_vformat((char *)(uintptr_t)a0, 0x7fffffffu, (const char *)(uintptr_t)a1, (uint32_t)a2)",
    "vsprintf_s": "w32_vformat((char *)(uintptr_t)a0, (uint32_t)a1, (const char *)(uintptr_t)a2, (uint32_t)a3)",
    "_vscprintf": "w32_vformat((char *)(uintptr_t)0, 0, (const char *)(uintptr_t)a0, (uint32_t)a1)",
    "vsnprintf": "w32_vsnformat((char *)(uintptr_t)a0, (uint32_t)a1, (const char *)(uintptr_t)a2, (uint32_t)a3)",
    "_vsnprintf": "w32_vsnformat((char *)(uintptr_t)a0, (uint32_t)a1, (const char *)(uintptr_t)a2, (uint32_t)a3)",
    "fprintf": "(int)fprintf((FILE *)(uintptr_t)a0, (const char *)(uintptr_t)a1, a2, a3)",
    "printf": "(int)printf((const char *)(uintptr_t)a0, a1, a2)",
    "puts": "(int)puts((const char *)(uintptr_t)a0)",
    "putchar": "(int)putchar((int)a0)",
    "getchar": "(int)getchar()",
    "getc": "(int)getc((FILE *)(uintptr_t)a0)",
    "fgetc": "(int)fgetc((FILE *)(uintptr_t)a0)",
    "fputc": "(int)fputc((int)a0, (FILE *)(uintptr_t)a1)",
    "strerror": "w32_crt_strerror((int)a0)",
    "__sys_nerr": "w32_crt_sys_nerr()",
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
    "localeconv": "(int32_t)w32_localeconv()",
    "strcoll": "(int)strcoll((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "__libm_sse2_sin": "w32_libm_sse(1)",
    "__libm_sse2_cos": "w32_libm_sse(2)",
    "__libm_sse2_tan": "w32_libm_sse(3)",
    "__libm_sse2_pow": "w32_libm_sse(0)",
    "__libm_sse2_log": "w32_libm_sse(4)",
    "__libm_sse2_log10": "w32_libm_sse(5)",
    "__libm_sse2_atan": "w32_libm_sse(6)",
    "__libm_sse2_atan2": "w32_libm_sse(7)",
    "__libm_sse2_acos": "w32_libm_sse(8)",
    "__libm_sse2_asin": "w32_libm_sse(9)",
    "__libm_sse2_sinf": "w32_libm_sse(11)",
    "__libm_sse2_cosf": "w32_libm_sse(12)",
    "__libm_sse2_tanf": "w32_libm_sse(13)",
    "__libm_sse2_powf": "w32_libm_sse(14)",
    "__libm_sse2_logf": "w32_libm_sse(15)",
    "__libm_sse2_log10f": "w32_libm_sse(16)",
    "__libm_sse2_atanf": "w32_libm_sse(17)",
    "__libm_sse2_acosf": "w32_libm_sse(18)",
    "__libm_sse2_asinf": "w32_libm_sse(19)",
    "__libm_sse2_expf": "w32_libm_sse(20)",
    "_CIasin": "w32_libm_x87(0)", "_CIacos": "w32_libm_x87(1)", "_CIatan": "w32_libm_x87(2)",
    "_CIatan2": "w32_libm_x87(3)", "_CIfmod": "w32_libm_x87(4)", "_CIpow": "w32_libm_x87(5)",
    "_CIsin": "w32_libm_x87(6)", "_CIcos": "w32_libm_x87(7)", "_CItan": "w32_libm_x87(8)",
    "_CIlog": "w32_libm_x87(9)", "_CIlog10": "w32_libm_x87(10)", "_CIexp": "w32_libm_x87(11)",
    "_CIsqrt": "w32_libm_x87(12)", "_CIcosh": "w32_libm_x87(13)", "_CIsinh": "w32_libm_x87(14)",
    "_CItanh": "w32_libm_x87(15)",
    "modf": "w32_libm_stk(4, a0, a1, a2, 0)",
    "strtod": "(int)(intptr_t)w32_strtod((const char *)(uintptr_t)a0, (char **)(uintptr_t)a1)",
    "atof": "(int)(intptr_t)w32_atof((const char *)(uintptr_t)a0)",
    "swscanf": "(int)0", "wcsstr": "w32_wcsstr((uint32_t)a0, (uint32_t)a1)",
    "_gcvt": "w32_gcvt(w32_dbl_at(a0, a1), a2 & 0xFFFF, (char *)(uintptr_t)a3)",
    "??0_Container_base12@std@@QAE@XZ": "w32_container_base12_ctor()",
}
# Overrides/additions (b115): guest FILE handles, MSVC stack-varargs formatters, CRT helpers.
IMPL.update({
    "_initterm_e": "w32_initterm_e((uint32_t)a0, (uint32_t)a1)",
    "feof": "w32_feof((uint32_t)a0)", "ferror": "w32_ferror((uint32_t)a0)",
    "fclose": "w32_fclose((uint32_t)a0)", "clearerr": "(w32_clearerr((uint32_t)a0), 0)",
    "fflush": "w32_fflush((uint32_t)a0)",
    "fopen": "(int)(uintptr_t)w32_fopen((uint32_t)a0, (uint32_t)a1)",
    "fopen_s": "w32_fopen_s((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "_fdopen": "(int)(uintptr_t)w32_fdopen(a0, (uint32_t)a1)",
    "freopen": "(int)(uintptr_t)w32_freopen((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "fread": "w32_fread((uint32_t)a0, a1, a2, (uint32_t)a3)",
    "fwrite": "w32_fwrite((uint32_t)a0, a1, a2, (uint32_t)a3)",
    "fseek": "w32_fseek((uint32_t)a0, a1, a2)",
    "ftell": "w32_ftell((uint32_t)a0)", "_fileno": "w32_fileno((uint32_t)a0)",
    "_setmode": "w32_setmode(a0, a1)",
    "setvbuf": "w32_setvbuf((uint32_t)a0, (uint32_t)a1, a2, a3)",
    "__iob_func": "(int)(uintptr_t)w32_iob_func()",
    "sprintf": "w32_vformat((char *)(uintptr_t)a0, 0x7fffffffu, (const char *)(uintptr_t)a1, w32_guest_esp() + 12)",
    "sprintf_s": "w32_vformat((char *)(uintptr_t)a0, (uint32_t)a1, (const char *)(uintptr_t)a2, w32_guest_esp() + 16)",
    "snprintf": "w32_vsnformat((char *)(uintptr_t)a0, (uint32_t)a1, (const char *)(uintptr_t)a2, w32_guest_esp() + 16)",
    "_snprintf": "w32_vsnformat((char *)(uintptr_t)a0, (uint32_t)a1, (const char *)(uintptr_t)a2, w32_guest_esp() + 16)",
    "_snprintf_s": "w32_vformat((char *)(uintptr_t)a0, (uint32_t)a1, (const char *)(uintptr_t)a3, w32_guest_esp() + 20)",
    "fprintf": "w32_fprintf_g((uint32_t)a0, (uint32_t)a1, w32_guest_esp() + 12)",
    "vfprintf": "w32_vfprintf_g((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "printf": "w32_printf_g((uint32_t)a0, w32_guest_esp() + 8)",
    "getc": "w32_fgetc((uint32_t)a0)", "fgetc": "w32_fgetc((uint32_t)a0)",
    "ungetc": "w32_ungetc(a0, (uint32_t)a1)",
    "fgets": "(int)(uintptr_t)w32_fgets((uint32_t)a0, a1, (uint32_t)a2)",
    "fputs": "w32_fputs((uint32_t)a0, (uint32_t)a1)",
    "fputc": "w32_fputc(a0, (uint32_t)a1)",
    "_strdup": "(int)w32_crt_strdup((uint32_t)a0)",
    "strtok": "(int)(uintptr_t)w32_strtok((uint32_t)a0, (uint32_t)a1)",
    "_time64": "w32_time64((uint32_t)a0)",
    "_localtime64": "(int)(uintptr_t)w32_localtime64((uint32_t)a0)",
    "_gmtime64": "(int)(uintptr_t)w32_gmtime64((uint32_t)a0)",
    "_mktime64": "w32_mktime64((uint32_t)a0, 0)",
    "_mkgmtime64": "w32_mktime64((uint32_t)a0, 1)",
    "_aligned_malloc": "(int)(uintptr_t)w32_crt_aligned_malloc((uint32_t)a0, (uint32_t)a1)",
    "_aligned_free": "(w32_crt_aligned_free((uint32_t)a0), 0)",
    "_aligned_msize": "(int)w32_crt_aligned_msize((uint32_t)a0)",
    "_aligned_realloc": "(int)(uintptr_t)w32_crt_aligned_realloc((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "_recalloc": "(int)(uintptr_t)w32_crt_recalloc((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "_malloc_crt": "(int)w32_crt_malloc((uint32_t)a0)",
    "_free_crt": "(w32_crt_free((uint32_t)a0), 0)",
    "_calloc_crt": "(int)w32_crt_calloc((uint32_t)a0, (uint32_t)a1)",
    "_realloc_crt": "(int)w32_crt_realloc((uint32_t)a0, (uint32_t)a1)",
    "_recalloc_crt": "(int)(uintptr_t)w32_crt_recalloc((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "_malloc_base": "(int)w32_crt_malloc((uint32_t)a0)",
    "_free_base": "(w32_crt_free((uint32_t)a0), 0)",
    "_calloc_base": "(int)w32_crt_calloc((uint32_t)a0, (uint32_t)a1)",
    "_realloc_base": "(int)w32_crt_realloc((uint32_t)a0, (uint32_t)a1)",
    "_msize": "(int)w32_crt_msize((uint32_t)a0)",
    "_msize_crt": "(int)w32_crt_msize((uint32_t)a0)",
    "_msize_base": "(int)w32_crt_msize((uint32_t)a0)",
    "_splitpath": "(w32_splitpath((uint32_t)a0, (uint32_t)a1, (uint32_t)a2, (uint32_t)a3, (uint32_t)a4), 0)",
    "_itoa": "w32_itoa(a0, (uint32_t)a1, a2)",
    "_itoa_s": "w32_itoa_s(a0, (uint32_t)a1, a2, a3)",
    "_finite": "w32_isfinite_g(a0, a1)", "_isnan": "w32_isnan_g(a0, a1)",
    "_memicmp": "w32_memicmp((uint32_t)a0, (uint32_t)a1, a2)",
    "_mbsnbcpy": "(int)(uintptr_t)w32_mbsnbcpy((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "_mbsstr": "(int)(uintptr_t)strstr((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "_mbscmp": "(int)strcmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "_mbsicmp": "(int)strcasecmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1)",
    "_mbsnbcmp": "(int)strncmp((const char *)(uintptr_t)a0, (const char *)(uintptr_t)a1, (size_t)a2)",
    "_getch": "(-1)",
    "_clearfp": "(0)",
    "getenv": "(int)(uintptr_t)w32_crt_getenv((uint32_t)a0)",
    "strtod": "w32_strtod_g((uint32_t)a0, (uint32_t)a1)",
    "atof": "w32_atof_g((uint32_t)a0)",
    "_setjmp3": "w32_setjmp3((uint32_t)a0, a1)",
    "longjmp": "(w32_longjmp((uint32_t)a0, a1), 0)",
    "_ismbblead": "(0)",
    "_stat64": "w32_stat64_rc((uint32_t)a0, (uint32_t)a1)",
    "_stat64i32": "w32_stat64i32((uint32_t)a0, (uint32_t)a1)",
    "_getcwd": "(int)(uintptr_t)w32_getcwd((uint32_t)a0, a1)",
    "_mkdir": "w32_fs_mkdir((uint32_t)a0)",
    "_chmod": "w32_fs_chmod((uint32_t)a0, a1)",
    "remove": "w32_fs_remove((uint32_t)a0)",
    "rename": "w32_fs_rename((uint32_t)a0, (uint32_t)a1)",
    "_strtoi64": "w32_strtoi64((uint32_t)a0, (uint32_t)a1, a2)",
    "_strtoui64": "w32_strtoui64((uint32_t)a0, (uint32_t)a1, a2)",
    "_atoi64": "w32_atoi64((uint32_t)a0)",
    "_difftime64": "w32_difftime64(a0, a1, a2, a3)",
    "sscanf_s": "w32_sscanf((uint32_t)a0, (uint32_t)a1, w32_guest_esp() + 12)",
    "fscanf": "w32_fscanf_g((uint32_t)a0, (uint32_t)a1, w32_guest_esp() + 12)",
    "wcsstr": "w32_wcsstr((uint32_t)a0, (uint32_t)a1)",
    "wcsncpy": "(int)(uintptr_t)w32_wcsncpy((uint32_t)a0, (uint32_t)a1, (uint32_t)a2)",
    "wcscspn": "w32_wcscspn((uint32_t)a0, (uint32_t)a1)",
    "towlower": "w32_towlower(a0)", "towupper": "w32_towupper(a0)",
    "setlocale": "(int)(uintptr_t)w32_setlocale(a0, (uint32_t)a1)",
    "signal": "(0)",
    "_purecall": "(0)",
})


IMPL.update({     # start-up and string functions of a CRT that is a shim (run 12, MSVCR90)
    "__p__fmode": "(int)w32_crt_cell(0)", "__p__commode": "(int)w32_crt_cell(1)", "__setusermatherr": "0", "_configthreadlocale": "2", "_cexit": "0", "_XcptFilter": "0",
    "_encode_pointer": "a0", "_decode_pointer": "a0", "_except_handler3": "1", "_except_handler4_common": "1", "system": "0",
    "?_set_se_translator@@YAP6AXIPAU_EXCEPTION_POINTERS@@@ZP6AXI0@Z@Z": "0", "?_type_info_dtor_internal_method@type_info@@QAEXXZ": "0",
    "_ltoa": "w32_ltoa(a0, (uint32_t)a1, a2)", "_makepath": "w32_makepath((uint32_t)a0, (uint32_t)a1, (uint32_t)a2, (uint32_t)a3, (uint32_t)a4)",
    "_mbctoupper": "(int)toupper((int)a0)", "_strlwr": "w32_strcase((uint32_t)a0, 0)", "_strupr": "w32_strcase((uint32_t)a0, 1)", "_strrev": "w32_strrev((uint32_t)a0)",
    "isxdigit": "(int)isxdigit((int)a0)", "strftime": "w32_strftime((uint32_t)a0, (uint32_t)a1, (uint32_t)a2, (uint32_t)a3)", "tmpnam": "w32_tmpnam((uint32_t)a0)",
    "_vsnwprintf": "w32_vsnwprintf((uint32_t)a0, (uint32_t)a1, (uint32_t)a2, (uint32_t)a3)",
})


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
        w('#include <ctype.h>\n#include <locale.h>\n#include <math.h>\n#include <stdint.h>\n#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n#include <strings.h>\n#include <time.h>\n#include <unistd.h>\n#include <wchar.h>\n\n#include "w32.h"\n\nextern double w32_dbl_at(int32_t, int32_t);\nextern int32_t w32_memcpy_s(uint32_t, uint32_t, uint32_t, uint32_t);\n')
        w('extern int32_t w32_qsort(uint32_t, uint32_t, uint32_t, int32_t);\nextern uint32_t w32_bsearch(uint32_t, uint32_t, uint32_t, uint32_t, int32_t);\n')
        w("uint32_t w32_crt_cell(int);\nint32_t w32_ltoa(int32_t, uint32_t, int32_t), w32_makepath(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t), w32_strcase(uint32_t, int), w32_strrev(uint32_t);\n"
          "int32_t w32_strftime(uint32_t, uint32_t, uint32_t, uint32_t), w32_tmpnam(uint32_t), w32_vsnwprintf(uint32_t, uint32_t, uint32_t, uint32_t);\n")
        for n in ("sin", "cos", "tan", "asin", "acos", "atan", "atan2", "pow", "log", "fmod", "floor", "ceil",
                  "sqrt", "modf"):
            w(f"extern double w32_{n}_dummy(double, ...);\n")
        w("extern double w32_atof(const char *);\n")
        w("extern double w32_strtod(const char *, char **);\n")
        w("extern int32_t w32_gcvt(double, int32_t, char *);\n")
        w("extern int32_t w32_vformat(char *, uint32_t, const char *, uint32_t);\nextern int32_t w32_vsnformat(char *, uint32_t, const char *, uint32_t);\nextern uint32_t w32_guest_esp(void);\nextern uint32_t w32_iob_func(void);\nextern uint32_t w32_fopen(uint32_t, uint32_t);\nextern int32_t w32_fopen_s(uint32_t, uint32_t, uint32_t);\nextern uint32_t w32_fdopen(int32_t, uint32_t);\nextern uint32_t w32_freopen(uint32_t, uint32_t, uint32_t);\nextern int32_t w32_fclose(uint32_t);\nextern int32_t w32_fread(uint32_t, int32_t, int32_t, uint32_t);\nextern int32_t w32_fwrite(uint32_t, int32_t, int32_t, uint32_t);\nextern int32_t w32_fseek(uint32_t, int32_t, int32_t);\nextern int32_t w32_ftell(uint32_t);\nextern int32_t w32_fflush(uint32_t);\nextern int32_t w32_feof(uint32_t);\nextern int32_t w32_ferror(uint32_t);\nextern void w32_clearerr(uint32_t);\nextern int32_t w32_fgetc(uint32_t);\nextern int32_t w32_fputc(int32_t, uint32_t);\nextern int32_t w32_ungetc(int32_t, uint32_t);\nextern uint32_t w32_fgets(uint32_t, int32_t, uint32_t);\nextern int32_t w32_fputs(uint32_t, uint32_t);\nextern int32_t w32_fileno(uint32_t);\nextern int32_t w32_setvbuf(uint32_t, uint32_t, int32_t, int32_t);\nextern int32_t w32_setmode(int32_t, int32_t);\nextern int32_t w32_printf_g(uint32_t, uint32_t);\nextern int32_t w32_fprintf_g(uint32_t, uint32_t, uint32_t);\nextern int32_t w32_vfprintf_g(uint32_t, uint32_t, uint32_t);\nextern int32_t w32_initterm_e(uint32_t, uint32_t);\nextern uint32_t w32_crt_aligned_malloc(uint32_t, uint32_t);\nextern void w32_crt_aligned_free(uint32_t);\nextern uint32_t w32_crt_aligned_msize(uint32_t);\nextern uint32_t w32_crt_aligned_realloc(uint32_t, uint32_t, uint32_t);\nextern uint32_t w32_crt_recalloc(uint32_t, uint32_t, uint32_t);\nextern void w32_splitpath(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);\nextern int32_t w32_itoa(int32_t, uint32_t, int32_t);\nextern int32_t w32_itoa_s(int32_t, uint32_t, int32_t, int32_t);\nextern int32_t w32_time64(uint32_t);\nextern uint32_t w32_localtime64(uint32_t);\nextern uint32_t w32_gmtime64(uint32_t);\nextern int32_t w32_mktime64(uint32_t, int32_t);\nextern int32_t w32_isfinite_g(int32_t, int32_t);\nextern int32_t w32_isnan_g(int32_t, int32_t);\nextern int32_t w32_memicmp(uint32_t, uint32_t, int32_t);\nextern uint32_t w32_strtok(uint32_t, uint32_t);\nextern uint32_t w32_mbsnbcpy(uint32_t, uint32_t, uint32_t);\nextern uint32_t w32_crt_getenv(uint32_t);\nextern int32_t w32_crt_strerror(int32_t);\nextern uint32_t w32_crt_sys_nerr(void);\nextern uint32_t w32_localeconv(void);\n")
        for _d in ('int32_t w32_strtol32(uint32_t, uint32_t, int32_t)', 'int32_t w32_strtoul32(uint32_t, uint32_t, int32_t)', 'int32_t w32_strtoi64(uint32_t, uint32_t, int32_t)', 'int32_t w32_strtoui64(uint32_t, uint32_t, int32_t)', 'int32_t w32_atoi64(uint32_t)', 'int32_t w32_strtod_g(uint32_t, uint32_t)', 'int32_t w32_atof_g(uint32_t)', 'int32_t w32_difftime64(int32_t, int32_t, int32_t, int32_t)', 'int32_t w32_setjmp3(uint32_t, int32_t)', 'int32_t w32_longjmp(uint32_t, int32_t)', 'int32_t w32_stat64_rc(uint32_t, uint32_t)', 'int32_t w32_stat64i32(uint32_t, uint32_t)', 'uint32_t w32_getcwd(uint32_t, int32_t)', 'int32_t w32_fs_mkdir(uint32_t)', 'int32_t w32_fs_chmod(uint32_t, int32_t)', 'int32_t w32_fs_remove(uint32_t)', 'int32_t w32_fs_rename(uint32_t, uint32_t)', 'int32_t w32_sscanf(uint32_t, uint32_t, uint32_t)', 'int32_t w32_fscanf_g(uint32_t, uint32_t, uint32_t)', 'int32_t w32_wcsstr(uint32_t, uint32_t)', 'uint32_t w32_wcsncpy(uint32_t, uint32_t, uint32_t)', 'uint32_t w32_wcscspn(uint32_t, uint32_t)', 'int32_t w32_towlower(int32_t)', 'int32_t w32_towupper(int32_t)', 'uint32_t w32_setlocale(int32_t, uint32_t)',):
            w(f"extern {_d};\n")

        w("extern int32_t w32_container_base12_ctor(void);\n")
        w("extern int32_t w32_controlfp(void);\n")
        w("extern int32_t w32_controlfp_s(uint32_t, uint32_t, uint32_t);\n")
        w("extern void w32_throw(uint32_t, uint32_t);\n")
        w("extern int32_t w32_cxxframehandler3(int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_libm_sse(uint32_t);\n")
        w("extern int32_t w32_ldiv(int32_t, int32_t);\n")
        w("extern int32_t w32_libm_x87(uint32_t);\n")
        w("extern int32_t w32_libm_stk(uint32_t, int32_t, int32_t, int32_t, int32_t);\n")
        w("extern void w32_x87_push(double);\n")
        w("extern int32_t w32_getmainargs(int32_t, int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_amsg_exit(int32_t);\n")
        w("extern int32_t *w32_errno_cell(void);\n")
        w("extern int32_t w32_argc_global, w32_argv_global;\n")
        w("extern uint32_t w32_crt_malloc(uint32_t);\n")
        w("extern uint32_t w32_crt_calloc(uint32_t, uint32_t);\n")
        w("extern uint32_t w32_crt_realloc(uint32_t, uint32_t);\n")
        w("extern uint32_t w32_crt_msize(uint32_t);\n")
        w("extern void w32_crt_free(uint32_t);\n")
        w("extern uint32_t w32_crt_strdup(uint32_t);\n")
        w("extern int32_t w32_beginthreadex(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_onexit(uint32_t);\n")
        w("extern int32_t w32_initterm(uint32_t, uint32_t);\n")
        w("extern void w32_lock(uint32_t);\n")
        w("extern void w32_unlock(uint32_t);\n")
        w("extern void w32_invoke_watson(void);\n")
        w("extern void w32_terminate(void);\n")
        w("extern void w32_wassert(uint32_t, uint32_t, uint32_t, uint32_t);\n")
        w("extern int32_t w32_cxxframehandler3(int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_libm_sse(uint32_t);\n")
        w("extern int32_t w32_ldiv(int32_t, int32_t);\n")
        w("extern int32_t w32_libm_x87(uint32_t);\n")
        w("extern int32_t w32_libm_stk(uint32_t, int32_t, int32_t, int32_t, int32_t);\n")
        w("extern void w32_x87_push(double);\n")
        w("extern int32_t w32_getmainargs(int32_t, int32_t, int32_t, int32_t, int32_t);\n")
        w("extern int32_t w32_amsg_exit(int32_t);\n")
        w("extern int32_t *w32_errno_cell(void);\n")
        w("extern int32_t w32_argc_global, w32_argv_global;\n")
        w("extern uint32_t w32_crt_malloc(uint32_t);\n")
        w("extern uint32_t w32_crt_calloc(uint32_t, uint32_t);\n")
        w("extern uint32_t w32_crt_realloc(uint32_t, uint32_t);\n")
        w("extern uint32_t w32_crt_msize(uint32_t);\n")
        w("extern void w32_crt_free(uint32_t);\n")
        w("extern uint32_t w32_crt_strdup(uint32_t);\n")
        for n in names:
            body = IMPL.get(n)
            if body:
                body = re.sub(r"\((uintptr_t|intptr_t|size_t)\)(a\d+)\b", r"(\1)(uint32_t)\2", body)     # addresses above 2 GiB must not sign-extend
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
