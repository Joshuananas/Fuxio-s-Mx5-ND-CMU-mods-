/*
 * libpatch-aainject - sacrificial-process injector for CMU 74.00.324.
 *
 * Loaded via LD_PRELOAD into a throwaway process (/bin/sleep), NOT into
 * jciAAPA. Interposes nanosleep so all work happens after the process is
 * fully up, then dlopens libaap_interface.so and calls aap_update_info()
 * with a session handle read from a trigger file.
 *
 * Trigger:  /tmp/aawifi_update   content: "c x" | "u <handle> <ip> <port> [win]"
 * Log:      /tmp/aawifi_inject.log
 *
 * Build note: compiled symbols are pinned to GLIBC_2.4 (the CMU's libc is
 * ancient) and sscanf is avoided entirely - parsing is done with strtoul.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>


#define LOG_PATH "/tmp/aawifi_inject.log"
#define TRIG_PATH "/tmp/aawifi_update"

struct WifiPayload {
    char ip[128];
    uint32_t port;
    char bssid[128];
    char ssid[128];
    char passphrase[256];
    uint32_t security;
    uint32_t channel_count;
    uint32_t channels[10];
    uint32_t receive_window;
};

struct UpdateInfo {
    uint32_t type;
    struct WifiPayload wifi;
};

typedef int (*aap_create_session_fn)(unsigned long *handle_out, void *wifi_info,
                                     void *cb, void *cb_arg);
typedef int (*aap_update_info_fn)(unsigned long handle, void *update_info);
typedef int (*nanosleep_fn)(const struct timespec *, struct timespec *);

static int (*p_create)(pthread_t *, const pthread_attr_t *,
                       void *(*)(void *), void *);
static int (*p_detach)(pthread_t);

static void resolve_pthreads(void)
{
    void *lp = dlopen("/lib/libpthread.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!lp)
        lp = dlopen("libpthread.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (lp) {
        p_create = dlsym(lp, "pthread_create");
        p_detach = dlsym(lp, "pthread_detach");
    }
}

static void logf2(const char *fmt, unsigned long a, unsigned long b)
{
    char buf[192];
    int n = snprintf(buf, sizeof(buf), fmt, a, b);
    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        write(fd, buf, n > 0 ? (size_t)n : 0);
        close(fd);
    }
}

static unsigned long xtoul(const char *s)
{
    unsigned long v = 0;
    int base = 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
    }
    for (; *s; s++) {
        int d;
        if (*s >= '0' && *s <= '9')
            d = *s - '0';
        else if (*s >= 'a' && *s <= 'f')
            d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F')
            d = *s - 'A' + 10;
        else
            break;
        if (d >= base)
            break;
        v = v * base + d;
    }
    return v;
}

static const char *field(char *text, int n)
{
    static char *save;
    if (text)
        save = strtok(text, " \t\n");
    else
        save = strtok(0, " \t\n");
    while (save && --n > 0)
        save = strtok(0, " \t\n");
    return save ? save : "";
}

static void *worker(void *unused)
{
    (void)unused;
    logf2("aainject: worker started pid=%lu\n", (unsigned long)getpid(), 0);

    void *iface = dlopen("/usr/lib/libaap_interface.so",
                         RTLD_NOW | RTLD_GLOBAL);
    logf2("aainject: dlopen libaap_interface -> %p\n",
          (unsigned long)iface, 0);
    if (!iface)
        return 0;

    aap_update_info_fn update =
        (aap_update_info_fn)dlsym(iface, "aap_update_info");
    logf2("aainject: aap_update_info=%p\n", (unsigned long)update, 0);
    if (!update)
        return 0;

    unsigned long handle = 0;
    for (;;) {
        int fd = open(TRIG_PATH, O_RDONLY);
        if (fd >= 0) {
            char text[192];
            int n = read(fd, text, sizeof(text) - 1);
            close(fd);
            unlink(TRIG_PATH);
            if (n > 0) {
                text[n] = 0;
                char cmd = field(text, 0)[0];
                if (cmd == 'c') {
                    aap_create_session_fn create =
                        (aap_create_session_fn)dlsym(iface,
                                                     "aap_create_session");
                    logf2("aainject: create_session=%p\n",
                          (unsigned long)create, 0);
                    if (create) {
                        int rc = create(&handle, 0, 0, 0);
                        logf2("aainject: create_session rc=%d handle=%lu\n",
                              (unsigned long)rc, handle);
                    }
                } else if (cmd == 'u') {
                    const char *f1 = strtok(0, " \t\n");
                    const char *f2 = strtok(0, " \t\n");
                    const char *f3 = strtok(0, " \t\n");
                    const char *f4 = strtok(0, " \t\n");
                    handle = f1 ? xtoul(f1) : 0;
                    const char *ip = f2 ? f2 : "";
                    unsigned long port = f3 ? xtoul(f3) : 0;
                    unsigned long win = f4 ? xtoul(f4) : 0x4000;
                    struct UpdateInfo ui;
                    memset(&ui, 0, sizeof(ui));
                    ui.type = 1;
                    strncpy(ui.wifi.ip, ip, sizeof(ui.wifi.ip) - 1);
                    ui.wifi.port = port;
                    ui.wifi.receive_window = win;
                    logf2("aainject: update_info(handle=%lu port=%lu)\n",
                          handle, port);
                    int rc = update(handle, &ui);
                    logf2("aainject: aap_update_info rc=%d\n",
                          (unsigned long)rc, 0);
                } else {
                    logf2("aainject: bad cmd=%c handle=%lu\n",
                          (unsigned long)cmd, handle);
                }
            }
        }
        usleep(500000);
    }
    return 0;
}

static void start(void)
{
    resolve_pthreads();
    if (!p_create)
        return;
    pthread_t t;
    if (!p_create(&t, 0, worker, 0) && p_detach)
        p_detach(t);
}

__attribute__((constructor))
static void aainject_init(void)
{
    logf2("aainject: loaded pid=%lu\n", (unsigned long)getpid(), 0);
    start();
}
