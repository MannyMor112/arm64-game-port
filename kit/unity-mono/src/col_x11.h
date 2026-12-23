/* col_x11.h - the built-in Xlib (col_x11.c) and its host window (vk_host.c) */
#ifndef COL_X11_H
#define COL_X11_H
enum { COLX_KEY, COLX_BUTTON, COLX_MOVE, COLX_WHEEL, COLX_FOCUS, COLX_CLOSE };
void col_x11_inject(int type, int a, int b);      /* KEY keysym,down | BUTTON n,down | MOVE x,y | WHEEL +-1 | FOCUS on */
void col_x11_set_size(int w, int h);
void col_x11_get_size(int *w, int *h);
unsigned long col_x11_atom(const char *n);
void *col_x11_sym(const char *n);
int col_x11_lib(const char *path);
void col_x11_host_open(int *w, int *h);           /* vk_host.c: make the native window, report its size */
void *col_vk_host_wrap(const char *n, void *p, void *inst);   /* vk_host.c: Xlib surface -> native surface */
void col_set_native_window(void *w);              /* Android: ANativeWindow */
void col_touch(int act, int id, int x, int y);    /* col_touch.c: finger down/move/up (0/1/2), any thread */
void col_touch_place(void);                       /* build at the preview */
void col_touch_cancel(void);                      /* leave the current mode */
void col_touch_tick(void);
int col_game_state(void);                         /* col_ui.c: bits for the app's buttons */
#endif
