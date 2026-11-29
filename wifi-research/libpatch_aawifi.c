/*
 * libpatch-aawifi v5 - minimal observer for jciAAPA on CMU 74.00.324.
 *
 * Loaded SECOND in LD_PRELOAD (stock patch first, unchanged). Exports only
 * aap_start_session - a symbol the stock patch does NOT interpose, so ours
 * wins. First arg is the session handle; we capture it, then watch for a
 * trigger file to call aap_update_info(type=1) once, in-process.
 *
 * Trigger:  /tmp/aawifi_update  content: "ip port [recv_window]"
 * Log:      /tmp/aawifi.log
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define LOG_PATH "/tmp/aawifi.log"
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

typedef int (*aap_update_info_fn)(unsigned long handle, void *update_info);
typedef int (*generic_fn)(unsigned long, unsigned long, unsigned long,
                          unsigned long);

static volatile unsigned long g_handle;
static aap_update_info_fn g_update_info;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void logf(const char *fmt, unsigned long a, unsigned long b)
{
    char buf[192];
    int n = snprintf(buf, sizeof(buf), fmt, a, b);
    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        write(fd, buf, n > 0 ? (size_t)n : 0);
        close(fd);
    }
}

static void *watcher(void *unused)
{
    (void)unused;
    logf("aawifi: watcher up pid=%lu\n", (unsigned long)getpid(), 0);
    for (;;) {
        int fd = open(TRIG_PATH, O_RDONLY);
        if (fd >= 0) {
            char text[160];
            int n = read(fd, text, sizeof(text) - 1);
            close(fd);
            unlink(TRIG_PATH);
            if (n > 0) {
                text[n] = 0;
                struct UpdateInfo ui;
                memset(&ui, 0, sizeof(ui));
                ui.type = 1;
                unsigned int port = 0, win = 0x4000;
                char ip[128] = {0};
                sscanf(text, "%127s %u %u", ip, &port, &win);
                strncpy(ui.wifi.ip, ip, sizeof(ui.wifi.ip) - 1);
                ui.wifi.port = port;
                ui.wifi.receive_window = win;
                int rc = g_update_info(g_handle, &ui);
                logf("aawifi: update_info(%lu) rc=%d\n", g_handle,
                     (unsigned long)rc);
            }
        }
        usleep(500000);
    }
    return 0;
}

static void lazy_init(void)
{
    g_update_info =
        (aap_update_info_fn)dlsym(RTLD_DEFAULT, "aap_update_info");
    if (!g_update_info) {
        void *iface = dlopen("libaap_interface.so", RTLD_NOW);
        if (iface)
            g_update_info =
                (aap_update_info_fn)dlsym(iface, "aap_update_info");
    }
    logf("aawifi: update_info=%p\n", (unsigned long)g_update_info, 0);
    pthread_t t;
    if (!pthread_create(&t, 0, watcher, 0))
        pthread_detach(t);
}

int aap_start_session(unsigned long a, unsigned long b, unsigned long c,
                      unsigned long d)
{
    if (!g_handle) {
        g_handle = a;
        logf("aawifi: start_session a=%lu b=%lu\n", a, b);
        pthread_once(&g_once, lazy_init);
    }
    generic_fn f = (generic_fn)dlsym(RTLD_NEXT, "aap_start_session");
    return f ? f(a, b, c, d) : -1;
}

__attribute__((constructor))
static void aawifi_init(void)
{
    logf("aawifi: loaded pid=%lu\n", (unsigned long)getpid(), 0);
}
