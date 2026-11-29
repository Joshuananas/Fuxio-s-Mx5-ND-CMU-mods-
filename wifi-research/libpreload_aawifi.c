/*
 * libpreload-aawifi v6 - zero-interposition injector for CMU 74.00.324.
 *
 * Loaded via /etc/ld.so.preload into EVERY process, but exports nothing and
 * does nothing unless the process is the jciAAPA launcher. Inside that
 * process it resolves libaap_interface's internal registered-session slot
 * (lib_base + 0x2e8ec) and calls aap_update_info(type=1) when a trigger
 * file appears. No symbol interposition, no sm.conf changes.
 *
 * Trigger: /tmp/aawifi_update  content: "ip port [recv_window]"
 * Log:     /tmp/aawifi.log
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <link.h>

#define LOG_PATH "/tmp/aawifi.log"
#define TRIG_PATH "/tmp/aawifi_update"
#define SESSION_SLOT_OFF 0x2e8ec /* vaddr of registered-session-pointer slot */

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

static void *worker(void *unused)
{
    (void)unused;
    /* Wait until libaap_interface is loaded by the host process. */
    aap_update_info_fn update = 0;
    unsigned long base = 0;
    for (int i = 0; i < 600 && !update; i++) {
        update = (aap_update_info_fn)dlsym(RTLD_DEFAULT,
                                          "aap_update_info");
        if (update) {
            Dl_info di;
            if (dladdr((void *)update, &di))
                base = (unsigned long)di.dli_fbase;
        }
        if (!update)
            usleep(500000);
    }
    logf("aawifi: update=%p base=%lx\n", (unsigned long)update, base);
    if (!update || !base)
        return 0;

    unsigned long handle = base + SESSION_SLOT_OFF;
    logf("aawifi: session slot=0x%lx val=0x%lx\n", handle,
         *(volatile unsigned long *)handle);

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
                int rc = update(handle, &ui);
                logf("aawifi: update_info(0x%lx) rc=%d\n", handle,
                     (unsigned long)rc);
            }
        }
        usleep(500000);
    }
    return 0;
}

static int is_jciaapa(void)
{
    char buf[256];
    int n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0)
        return 0;
    buf[n] = 0;
    int fd = open("/proc/self/cmdline", O_RDONLY);
    if (fd >= 0) {
        char cl[256];
        int m = read(fd, cl, sizeof(cl) - 1);
        close(fd);
        if (m > 0) {
            cl[m] = 0;
            if (strstr(cl, "blmjciaapa"))
                return 1;
        }
    }
    /* launcher process name or exe path containing jciAAPA / svclauncher */
    if (strstr(buf, "jciAAPA") || strstr(buf, "sm_svclauncher"))
        return 1;
    return 0;
}

__attribute__((constructor))
static void aawifi_init(void)
{
    if (!is_jciaapa())
        return;
    logf("aawifi: attaching pid=%lu\n", (unsigned long)getpid(), 0);
    pthread_t t;
    if (!pthread_create(&t, 0, worker, 0))
        pthread_detach(t);
}
