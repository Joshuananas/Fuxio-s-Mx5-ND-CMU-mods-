/*
 * aapinject - ptrace injector for CMU 74.00.324 (ARM, glibc 2.11).
 *
 * Attaches to jciAAPA, writes an UpdateInfo(type=1 WiFi) block on the
 * target's stack, then calls libaap_interface!aap_update_info(handle, &ui)
 * in-process. Restores all registers and detaches.
 *
 * Usage: aapinject <pid> <handle_hex|dec> <ip> <port> [recv_window]
 * Prints the function's return value.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>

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

#define UPDATE_INFO_OFF 0x1c694 /* aap_update_info in libaap_interface.so */
#define SCRATCH_OFF 0x1000      /* scratch below sp */
#define BKPT 0xE1200070         /* ARM bkpt #0 */

static unsigned long find_lib_base(int pid, const char *name)
{
    char path[64], line[512];
    snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    unsigned long base = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, name) && strstr(line, "r-xp")) {
            base = strtoul(line, 0, 16);
            break;
        }
    }
    fclose(f);
    return base;
}

static int poke(int pid, unsigned long addr, const void *data, size_t len)
{
    const uint32_t *w = data;
    for (size_t i = 0; i < len; i += 4) {
        uint32_t v = 0;
        memcpy(&v, (const char *)w + i,
               (len - i) < 4 ? (len - i) : 4);
        if (ptrace(PTRACE_POKEDATA, pid, (void *)(addr + i), (void *)v) < 0)
            return -1;
    }
    return 0;
}

/* scan rw regions of pid for words == needle; call cb on each match */
static int g_scan_pid;
static unsigned long g_needle;
static unsigned long g_hits[64];
static int g_nhits;

static void scan_mem(int pid)
{
    char path[64], line[512];
    snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    char mempath[64];
    snprintf(mempath, sizeof(mempath), "/proc/%d/mem", pid);
    int mem = open(mempath, O_RDONLY);
    if (mem < 0) {
        fclose(f);
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        if (!strstr(line, "rw-p"))
            continue;
        unsigned long a = strtoul(line, 0, 16);
        char *dash = strchr(line, '-');
        unsigned long b = strtoul(dash + 1, 0, 16);
        if (b - a > 16 * 1024 * 1024)
            continue;
        static uint32_t buf[4096];
        for (unsigned long off = a; off < b; off += sizeof(buf)) {
            ssize_t n = pread(mem, buf, sizeof(buf), off);
            if (n <= 0)
                break;
            for (ssize_t i = 0; i + 4 <= n; i += 4) {
                uint32_t v;
                memcpy(&v, (char *)buf + i, 4);
                if (v == g_needle && g_nhits < 64)
                    g_hits[g_nhits++] = off + i;
            }
        }
    }
    close(mem);
    fclose(f);
}

/*
 * csess: call aap_create_session in-process with a dummy callback table
 * and print the resulting session handle.
 * Layout on target stack (relative to scratch = sp-0x1000):
 *   +512  callback table (fields +4,+8,+12,+16 -> bx lr stub at +768)
 *   +640  handle out slot
 *   +768  bx lr instruction (dummy callback body)
 *   +1024 bkpt (return trap)
 */
static int do_csess(int pid, unsigned long libbase)
{
    if (ptrace(PTRACE_ATTACH, pid, 0, 0) < 0) {
        perror("attach");
        return 4;
    }
    int st;
    waitpid(pid, &st, 0);

    uint32_t regs[18], saved[18];
    struct iovec io = { regs, sizeof(regs) };
    if (ptrace(PTRACE_GETREGSET, pid, (void *)1, &io) < 0 &&
        ptrace(PTRACE_GETREGS, pid, 0, regs) < 0) {
        perror("getregs");
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 5;
    }
    memcpy(saved, regs, sizeof(regs));

    unsigned long sp = regs[13];
    unsigned long scratch = (sp - SCRATCH_OFF) & ~0xFUL;
    unsigned long stub = scratch + 1024;
    unsigned long cb = scratch + 512;
    unsigned long hout = scratch + 640;
    unsigned long nopfn = scratch + 768;

    uint32_t buf[6] = {0};
    buf[0] = 0;                    /* cb+0 */
    buf[1] = nopfn;                /* +4  */
    buf[2] = nopfn;                /* +8  */
    buf[3] = nopfn;                /* +12 */
    buf[4] = nopfn;                /* +16 */
    buf[5] = 0;
    uint32_t bx_lr = 0xE12FFF1E, bkpt = BKPT, zero = 0;
    if (poke(pid, cb, buf, sizeof(buf)) ||
        poke(pid, nopfn, &bx_lr, 4) ||
        poke(pid, hout, &zero, 4) ||
        poke(pid, stub, &bkpt, 4)) {
        perror("poke");
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 6;
    }

    regs[0] = 0;                    /* r8  - logged */
    regs[1] = 0;                    /* sl  - logged */
    regs[2] = cb;                   /* r6  - callback struct */
    regs[3] = hout;                 /* r5  - handle out */
    regs[15] = libbase + 0x1740c;   /* aap_create_session */
    regs[14] = stub;
    regs[16] &= ~0x20;

    if (ptrace(PTRACE_SETREGS, pid, 0, regs) < 0) {
        perror("setregs");
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 7;
    }
    ptrace(PTRACE_CONT, pid, 0, 0);
    waitpid(pid, &st, 0);

    uint32_t out[18];
    io.iov_base = out;
    io.iov_len = sizeof(out);
    if (ptrace(PTRACE_GETREGSET, pid, (void *)1, &io) < 0)
        ptrace(PTRACE_GETREGS, pid, 0, out);

    long hv = ptrace(PTRACE_PEEKDATA, pid, (void *)hout, 0);
    printf("create_session rc=%ld handle=%#lx\n", (long)out[0],
           (unsigned long)hv);

    ptrace(PTRACE_SETREGS, pid, 0, saved);
    ptrace(PTRACE_DETACH, pid, 0, 0);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 5 && !strcmp(argv[2], "poke")) {
        int pid = atoi(argv[1]);
        unsigned long addr = strtoul(argv[3], 0, 0);
        unsigned long val = strtoul(argv[4], 0, 0);
        if (ptrace(PTRACE_ATTACH, pid, 0, 0) < 0) {
            perror("attach");
            return 4;
        }
        int st;
        waitpid(pid, &st, 0);
        long old = ptrace(PTRACE_PEEKDATA, pid, (void *)addr, 0);
        int rc = ptrace(PTRACE_POKEDATA, pid, (void *)addr, (void *)val);
        printf("poke %#lx: %#lx -> %#lx (rc=%d)\n", addr,
               (unsigned long)old, val, rc);
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[2], "csess")) {
        int pid = atoi(argv[1]);
        unsigned long libbase = find_lib_base(pid, "libaap_interface.so");
        if (!libbase) {
            fprintf(stderr, "libaap_interface not mapped\n");
            return 3;
        }
        return do_csess(pid, libbase);
    }
    if (argc >= 3 && !strcmp(argv[2], "scan")) {
        int pid = atoi(argv[1]);
        g_scan_pid = pid;
        g_needle = argc > 3 ? strtoul(argv[3], 0, 0) : 0x57e80;
        scan_mem(pid);
        printf("%d hits\n", g_nhits);
        for (int i = 0; i < g_nhits; i++)
            printf("  %#lx\n", g_hits[i]);
        return 0;
    }
    if (argc < 5) {
        fprintf(stderr, "usage: %s <pid> <handle> <ip> <port> [win]\n"
                        "       %s <pid> scan <needle>\n",
                argv[0], argv[0]);
        return 2;
    }
    int pid = atoi(argv[1]);
    unsigned long handle = strtoul(argv[2], 0, 0);
    const char *ip = argv[3];
    unsigned long port = strtoul(argv[4], 0, 0);
    unsigned long win = argc > 5 ? strtoul(argv[5], 0, 0) : 0x4000;

    unsigned long libbase = find_lib_base(pid, "libaap_interface.so");
    if (!libbase) {
        fprintf(stderr, "libaap_interface not mapped in %d\n", pid);
        return 3;
    }
    unsigned long func = libbase + UPDATE_INFO_OFF;
    fprintf(stderr, "libbase=%lx func=%lx handle=%lx\n", libbase, func,
            handle);

    if (ptrace(PTRACE_ATTACH, pid, 0, 0) < 0) {
        perror("attach");
        return 4;
    }
    int st;
    waitpid(pid, &st, 0);

    uint32_t regs[18], saved[18];
    struct iovec io = { regs, sizeof(regs) };
    if (ptrace(PTRACE_GETREGSET, pid, (void *)1 /*NT_PRSTATUS*/, &io) < 0) {
        /* fallback: old PTRACE_GETREGS (18 words) */
        if (ptrace(PTRACE_GETREGS, pid, 0, regs) < 0) {
            perror("getregs");
            ptrace(PTRACE_DETACH, pid, 0, 0);
            return 5;
        }
    }
    memcpy(saved, regs, sizeof(regs));

    unsigned long sp = regs[13];
    unsigned long scratch = (sp - SCRATCH_OFF) & ~0xFUL;
    unsigned long stub = scratch + 768;

    struct UpdateInfo ui;
    memset(&ui, 0, sizeof(ui));
    ui.type = 1;
    strncpy(ui.wifi.ip, ip, sizeof(ui.wifi.ip) - 1);
    ui.wifi.port = port;
    ui.wifi.receive_window = win;

    uint32_t code = BKPT;
    if (poke(pid, scratch, &ui, sizeof(ui)) ||
        poke(pid, stub, &code, sizeof(code))) {
        perror("poke");
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 6;
    }

    regs[0] = handle;
    regs[1] = scratch;
    regs[15] = func;          /* pc = aap_update_info (ARM mode) */
    regs[14] = stub;          /* lr -> bkpt */
    regs[16] &= ~0x20;        /* clear Thumb bit in cpsr */

    if (ptrace(PTRACE_SETREGS, pid, 0, regs) < 0) {
        perror("setregs");
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 7;
    }
    ptrace(PTRACE_CONT, pid, 0, 0);
    waitpid(pid, &st, 0);

    uint32_t out[18];
    io.iov_base = out;
    io.iov_len = sizeof(out);
    if (ptrace(PTRACE_GETREGSET, pid, (void *)1, &io) < 0)
        ptrace(PTRACE_GETREGS, pid, 0, out);

    printf("aap_update_info rc=%ld\n", (long)out[0]);

    ptrace(PTRACE_SETREGS, pid, 0, saved);
    ptrace(PTRACE_DETACH, pid, 0, 0);
    return 0;
}
