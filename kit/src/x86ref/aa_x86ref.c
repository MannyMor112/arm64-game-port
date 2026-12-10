/* aa_x86ref.c - x86-64 reference harness (NOT part of the port): the shipped x86 alienarena under qemu-x86_64 with this
 * library LD_PRELOADed (Xlib/Xxf86vm) and used as gl_driver (glX*; GL itself from Mesa's libGL.so.1 via NEEDED), so the
 * original renders with desktop GL on llvmpipe (SDL offscreen + EGL). Same aa_x11.c code as the port, -DAA_X86REF. */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void cd_log(const char *fmt, ...) { va_list a; va_start(a, fmt); fputs("[x86ref] ", stderr); vfprintf(stderr, fmt, a); fputc('\n', stderr); va_end(a); }
static void cd_fatal(const char *fmt, ...) { va_list a; va_start(a, fmt); fputs("[x86ref] FATAL ", stderr); vfprintf(stderr, fmt, a); fputc('\n', stderr); va_end(a); abort(); }
static int cd_env_on(const char *n) { const char *e = getenv(n); return e && *e && strcmp(e, "0"); }
#include "../aa_x11.c"
#define EXP(name, fn) extern void aa_e_##name(void) __asm__(#name) __attribute__((alias(#fn), visibility("default")));
EXP(XOpenDisplay, x_XOpenDisplay) EXP(XCloseDisplay, x_XCloseDisplay) EXP(XPending, x_XPending) EXP(XNextEvent, x_XNextEvent)
EXP(XCheckTypedEvent, x_XCheckTypedEvent) EXP(XLookupString, x_XLookupString) EXP(XCreateWindow, x_XCreateWindow)
EXP(XMapWindow, x_XMapWindow) EXP(XDestroyWindow, x_XDestroyWindow) EXP(XGrabPointer, x_XGrabPointer)
EXP(XUngrabPointer, x_XUngrabPointer) EXP(XWarpPointer, x_XWarpPointer) EXP(XGrabKeyboard, x_zero) EXP(XUngrabKeyboard, x_zero)
EXP(XInternAtom, x_XInternAtom) EXP(XFree, x_XFree) EXP(XAllocSizeHints, x_XAllocSizeHints) EXP(XAllocClassHint, x_XAllocClassHint)
EXP(XCreatePixmap, x_XCreatePixmap) EXP(XCreateGC, x_XCreateGC) EXP(XFreeGC, x_XFreeGC) EXP(XFillRectangle, x_zero)
EXP(XFreePixmap, x_zero) EXP(XCreatePixmapCursor, x_XCreatePixmapCursor) EXP(XDefineCursor, x_zero)
EXP(XCreateColormap, x_XCreateColormap) EXP(XStoreName, x_XStoreName) EXP(XSetClassHint, x_zero) EXP(XSetWMProperties, x_zero)
EXP(XSetWMProtocols, x_one) EXP(XChangeProperty, x_zero) EXP(XDeleteProperty, x_zero) EXP(XConvertSelection, x_zero)
EXP(XGetWindowProperty, x_XGetWindowProperty) EXP(XMoveWindow, x_zero) EXP(XRaiseWindow, x_zero) EXP(XFlush, x_zero)
EXP(XSync, x_zero) EXP(XSetErrorHandler, x_XSetErrorHandler) EXP(XGetErrorText, x_XGetErrorText)
EXP(XF86VidModeQueryVersion, x_XF86VidModeQueryVersion) EXP(XF86VidModeGetAllModeLines, x_XF86VidModeGetAllModeLines)
EXP(XF86VidModeSwitchToMode, x_zero) EXP(XF86VidModeSetViewPort, x_zero)
EXP(glXChooseVisual, g_glXChooseVisual) EXP(glXCreateContext, g_glXCreateContext) EXP(glXMakeCurrent, g_glXMakeCurrent)
EXP(glXDestroyContext, g_glXDestroyContext) EXP(glXCopyContext, g_glXCopyContext) EXP(glXSwapBuffers, g_glXSwapBuffers)
EXP(glXGetProcAddress, g_glXGetProcAddress) EXP(glXGetProcAddressARB, g_glXGetProcAddress)
