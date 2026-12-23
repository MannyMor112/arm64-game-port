/* col_udev.c - a libudev with no devices. The engine's SDL is built with udev only: without libudev its joystick and force-feedback
 * start-up fail and SDL_Init(VIDEO | JOYSTICK | HAPTIC) fails as a whole. Android has no libudev. */
#include <string.h>
#include <sys/eventfd.h>
static char g_obj[8];
static void *u_obj(void) { return g_obj; }
static long u_zero(void) { return 0; }
static int u_fd(void) { static int fd = -1; if (fd < 0) fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC); return fd; }   /* never readable */
void *col_udev_sym(const char *n) {
    if (strncmp(n, "udev_", 5)) return 0;
    if (!strcmp(n, "udev_new") || !strcmp(n, "udev_monitor_new_from_netlink") || !strcmp(n, "udev_enumerate_new")) return (void *)u_obj;
    return !strcmp(n, "udev_monitor_get_fd") ? (void *)u_fd : (void *)u_zero;
}
