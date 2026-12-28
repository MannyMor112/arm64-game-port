/* ws2_32.c - minimal Winsock 2.1 surface (stdcall): enough for local host/address probe at boot. */
#define select w32_posix_select
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#undef select
#include "w32.h"

uint32_t w32_guest_alloc(uint32_t n);
int w32_ht_add(void *obj, int kind);
static uint32_t last_wsa_err;

static uint32_t htonl32(uint32_t v) { return ((v & 0xff) << 24) | ((v & 0xff00) << 8) | ((v >> 8) & 0xff00) | (v >> 24); }
static uint32_t htons32(uint32_t v) { return ((v & 0xff) << 8) | ((v >> 8) & 0xff); }

int32_t WSAGetLastError(void) { return (int32_t)last_wsa_err; }
int32_t WSASetLastError(int32_t e) { last_wsa_err = (uint32_t)e; return 0; }
int32_t WSAStartup(int32_t ver, int32_t data) {
    if (data) {
        uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)data;
        /* 32-bit guest WSADATA is 400 bytes (0x190); do NOT use host sizeof (64-bit pointer pads it to 408) */
        memset(p, 0, 400);
        *(uint16_t *)(uintptr_t)(uint32_t)(data + 0) = (ver & 0xff) > 2 ? 0x0202 : (uint16_t)ver;   /* the version asked for: old games refuse any other */
        *(uint16_t *)(uintptr_t)(uint32_t)(data + 2) = 0x0202;
        snprintf((char *)(p + 4), 257, "FC3 arm64 winsock");
        snprintf((char *)(p + 261), 129, "Running");
        *(uint16_t *)(uintptr_t)(uint32_t)(data + 390) = 64;
        *(uint16_t *)(uintptr_t)(uint32_t)(data + 392) = 1472;
        *(uint32_t *)(uintptr_t)(uint32_t)(data + 396) = 0;
    }
    last_wsa_err = 0;
    if (getenv("W32_TRACE")) w32_log("WSAStartup(%#x) -> 0", ver);
    return 0;
}
int32_t WSACleanup(void) { return 0; }

int32_t gethostname(int32_t buf, int32_t len) {
    const char *n = "fc3-arm64";
    if (buf && len > 0) {
        size_t l = strlen(n);
        if (l >= (size_t)len) l = (size_t)len - 1;
        memcpy((void *)(uintptr_t)(uint32_t)buf, n, l);
        ((char *)(uintptr_t)(uint32_t)buf)[l] = 0;
    }
    last_wsa_err = 0;
    return 0;
}

static uint32_t hostent_g, host_ent_name_g, host_ent_aliases_g, host_ent_addr_g;
int32_t gethostbyname(int32_t name) {
    if (!hostent_g) {
        hostent_g = w32_guest_alloc(24);
        host_ent_name_g = w32_guest_alloc(32);
        host_ent_aliases_g = w32_guest_alloc(8);
        host_ent_addr_g = w32_guest_alloc(8);
        strcpy((char *)(uintptr_t)host_ent_name_g, "fc3-arm64");
        *(uint32_t *)(uintptr_t)host_ent_aliases_g = 0;
        *(uint32_t *)(uintptr_t)host_ent_addr_g = host_ent_addr_g + 8;
        uint32_t addr = w32_guest_alloc(4);
        *(uint32_t *)(uintptr_t)addr = htonl32(0x7f000001u);
        *(uint32_t *)(uintptr_t)(host_ent_addr_g + 4) = addr;
    }
    uint32_t h = hostent_g;
    *(uint32_t *)(uintptr_t)(h + 0) = host_ent_name_g;
    *(uint32_t *)(uintptr_t)(h + 4) = host_ent_aliases_g;
    *(uint16_t *)(uintptr_t)(h + 8) = 2;   /* AF_INET */
    *(uint16_t *)(uintptr_t)(h + 10) = 4;  /* addr len */
    *(uint32_t *)(uintptr_t)(h + 12) = host_ent_addr_g;
    last_wsa_err = 0;
    if (getenv("W32_TRACE")) w32_log("gethostbyname(%s) -> %#x", name ? (const char *)(uintptr_t)(uint32_t)name : "", h);
    return (int32_t)h;
}

static uint32_t inet_ntoa_buf;
int32_t inet_ntoa(int32_t in_addr_val) {
    if (!inet_ntoa_buf) inet_ntoa_buf = w32_guest_alloc(32);
    uint8_t *b = (uint8_t *)&in_addr_val;
    snprintf((char *)(uintptr_t)inet_ntoa_buf, 32, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return (int32_t)inet_ntoa_buf;
}
int32_t inet_addr(int32_t s) {
    unsigned b0 = 0, b1 = 0, b2 = 0, b3 = 0;
    if (!s) return 0xFFFFFFFFu;
    if (sscanf((const char *)(uintptr_t)(uint32_t)s, "%u.%u.%u.%u", &b0, &b1, &b2, &b3) != 4) return 0xFFFFFFFFu;
    return (int32_t)(b0 | (b1 << 8) | (b2 << 16) | (b3 << 24));
}

int32_t htonl(int32_t v) { return (int32_t)htonl32((uint32_t)v); }
int32_t htons(int32_t v) { return (int32_t)htons32((uint32_t)v); }
int32_t ntohl(int32_t v) { return (int32_t)htonl32((uint32_t)v); }
int32_t ntohs(int32_t v) { return (int32_t)htons32((uint32_t)v); }

int32_t socket(int32_t af, int32_t type, int32_t proto) {
    (void)af; (void)type; (void)proto;
    return w32_ht_add((void *)(uintptr_t)11, 40);
}
int32_t WSASocketA(int32_t af, int32_t type, int32_t proto, int32_t info, int32_t group, int32_t flags) {
    (void)af; (void)type; (void)proto; (void)info; (void)group; (void)flags;
    return w32_ht_add((void *)(uintptr_t)11, 40);
}
int32_t closesocket(int32_t s) { (void)s; return 0; }
int32_t bind(int32_t s, int32_t addr, int32_t len) { (void)s; (void)addr; (void)len; last_wsa_err = 0; return 0; }
int32_t listen(int32_t s, int32_t backlog) { (void)s; (void)backlog; return 0; }
int32_t accept(int32_t s, int32_t addr, int32_t len) { (void)s; (void)addr; (void)len; last_wsa_err = 10035; return -1; }
int32_t connect(int32_t s, int32_t addr, int32_t len) { (void)s; (void)addr; (void)len; last_wsa_err = 10035; return -1; }
int32_t send(int32_t s, int32_t buf, int32_t len, int32_t flags) { (void)s; (void)buf; (void)flags; return len; }
int32_t recv(int32_t s, int32_t buf, int32_t len, int32_t flags) { (void)s; (void)buf; (void)len; (void)flags; last_wsa_err = 10035; return -1; }
int32_t sendto(int32_t s, int32_t buf, int32_t len, int32_t flags, int32_t to, int32_t tolen) {
    (void)s; (void)buf; (void)flags; (void)to; (void)tolen; return len;
}
int32_t recvfrom(int32_t s, int32_t buf, int32_t len, int32_t flags, int32_t from, int32_t fromlen) {
    (void)s; (void)buf; (void)len; (void)flags; (void)from; (void)fromlen; last_wsa_err = 10035; return -1;
}
int32_t select(int32_t nfds, int32_t rd, int32_t wr, int32_t ex, int32_t tv) {
    (void)nfds; (void)wr; (void)ex; (void)tv;
    if (rd) memset((void *)(uintptr_t)(uint32_t)rd, 0, 4);
    return 0;
}
int32_t ioctlsocket(int32_t s, int32_t cmd, int32_t argp) {
    (void)s; (void)cmd;
    if (argp) {
        if (cmd == 0x4004667f /* FIONREAD */) *(uint32_t *)(uintptr_t)(uint32_t)argp = 0;
        else *(uint32_t *)(uintptr_t)(uint32_t)argp = 1;
    }
    return 0;
}
int32_t setsockopt(int32_t s, int32_t level, int32_t opt, int32_t val, int32_t len) {
    (void)s; (void)level; (void)opt; (void)val; (void)len; return 0;
}
int32_t getsockopt(int32_t s, int32_t level, int32_t opt, int32_t val, int32_t len) {
    (void)s; (void)level; (void)opt; (void)val;
    if (len) *(uint32_t *)(uintptr_t)(uint32_t)len = 4;
    return 0;
}
int32_t getsockname(int32_t s, int32_t addr, int32_t len) {
    (void)s;
    if (len) *(uint32_t *)(uintptr_t)(uint32_t)len = 16;
    if (addr) memset((void *)(uintptr_t)(uint32_t)addr, 0, 16);
    return 0;
}
int32_t getpeername(int32_t s, int32_t addr, int32_t len) {
    (void)s;
    if (len) *(uint32_t *)(uintptr_t)(uint32_t)len = 16;
    if (addr) memset((void *)(uintptr_t)(uint32_t)addr, 0, 16);
    return 0;
}
int32_t shutdown(int32_t s, int32_t how) { (void)s; (void)how; return 0; }
int32_t WSAAsyncSelect(int32_t s, int32_t hwnd, int32_t msg, int32_t ev) { (void)s; (void)hwnd; (void)msg; (void)ev; return 0; }

int32_t __WSAFDIsSet(int32_t s, int32_t set) { (void)s; (void)set; return 0; }
int32_t WSACreateEvent(void) { return w32_ht_add((void *)(uintptr_t)12, 41); }
int32_t WSACloseEvent(int32_t h) { (void)h; return 1; }
int32_t WSAResetEvent(int32_t h) { (void)h; return 1; }
int32_t WSASetEvent(int32_t h) { (void)h; return 1; }
int32_t WSAWaitForMultipleEvents(int32_t n, int32_t ev, int32_t waitall, int32_t ms, int32_t alert) {
    (void)n; (void)ev; (void)waitall; (void)ms; (void)alert; return 0;
}
int32_t WSAGetOverlappedResult(int32_t s, int32_t ov, int32_t xfer, int32_t wait, int32_t flags) {
    (void)s; (void)ov; (void)wait;
    if (xfer) *(uint32_t *)(uintptr_t)(uint32_t)xfer = 0;
    if (flags) *(uint32_t *)(uintptr_t)(uint32_t)flags = 0;
    return 1;
}
int32_t WSASendTo(int32_t s, int32_t bufs, int32_t n, int32_t sent, int32_t flags, int32_t to, int32_t tolen,
                  int32_t ov, int32_t cr) {
    (void)s; (void)bufs; (void)n; (void)flags; (void)to; (void)tolen; (void)ov; (void)cr;
    if (sent) *(uint32_t *)(uintptr_t)(uint32_t)sent = 0;
    return 0;
}
int32_t WSARecvFrom(int32_t s, int32_t bufs, int32_t n, int32_t recvd, int32_t flags, int32_t from, int32_t fromlen,
                    int32_t ov, int32_t cr) {
    (void)s; (void)bufs; (void)n; (void)flags; (void)from; (void)fromlen; (void)ov; (void)cr;
    if (recvd) *(uint32_t *)(uintptr_t)(uint32_t)recvd = 0;
    if (flags) *(uint32_t *)(uintptr_t)(uint32_t)flags = 0;
    last_wsa_err = 10035;
    return -1;
}
int32_t WSAIoctl(int32_t s, int32_t code, int32_t inb, int32_t insz, int32_t outb, int32_t outsz,
                 int32_t ret, int32_t ov, int32_t cr) {
    (void)s; (void)code; (void)inb; (void)insz; (void)outb; (void)outsz; (void)ov; (void)cr;
    if (ret) *(uint32_t *)(uintptr_t)(uint32_t)ret = 0;
    return 0;
}
int32_t getaddrinfo(int32_t node, int32_t service, int32_t hints, int32_t out) {
    (void)node; (void)service; (void)hints;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0;
    return 11001; /* WSAHOST_NOT_FOUND */
}
int32_t freeaddrinfo(int32_t p) { (void)p; return 0; }
int32_t getnameinfo(int32_t sa, int32_t salen, int32_t host, int32_t hostlen, int32_t serv, int32_t servlen,
                    int32_t flags) {
    (void)sa; (void)salen; (void)serv; (void)servlen; (void)flags;
    if (host && hostlen > 0) {
        strncpy((char *)(uintptr_t)(uint32_t)host, "127.0.0.1", (size_t)hostlen);
        ((char *)(uintptr_t)(uint32_t)host)[hostlen - 1] = 0;
    }
    return 0;
}
