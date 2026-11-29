#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/utsname.h>
#ifdef __GLIBC__
#include <gnu/libc-version.h>
#endif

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

_Static_assert(sizeof(void *) == 4, "Requires a 32-bit target");
_Static_assert(sizeof(struct WifiPayload) == 0x2b8, "Wrong Wi-Fi payload size");
_Static_assert(offsetof(struct WifiPayload, port) == 0x80, "Wrong port offset");
_Static_assert(offsetof(struct WifiPayload, bssid) == 0x84, "Wrong BSSID offset");
_Static_assert(offsetof(struct WifiPayload, ssid) == 0x104, "Wrong SSID offset");
_Static_assert(offsetof(struct WifiPayload, passphrase) == 0x184, "Wrong passphrase offset");
_Static_assert(offsetof(struct WifiPayload, security) == 0x284, "Wrong security offset");
_Static_assert(offsetof(struct WifiPayload, channel_count) == 0x288, "Wrong count offset");
_Static_assert(offsetof(struct WifiPayload, channels) == 0x28c, "Wrong channel offset");
_Static_assert(offsetof(struct WifiPayload, receive_window) == 0x2b4, "Wrong window offset");

int main(int argc, char **argv)
{
    struct utsname system;
    uint32_t endian = 1;

    if (argc != 2 || strcmp(argv[1], "--abi") != 0) {
        fputs("Usage: native_wifi_probe --abi\n", stderr);
        return 2;
    }
    if (uname(&system) != 0) {
        perror("uname");
        return 1;
    }
    puts("mode=abi-only");
    printf("machine=%s\nkernel=%s\n", system.machine, system.release);
#ifdef __GLIBC__
    printf("glibc=%s\n", gnu_get_libc_version());
#else
    puts("glibc=non-glibc-build");
#endif
    printf("pointer_bits=%zu\nlittle_endian=%u\nwifi_payload_size=%zu\n",
           sizeof(void *) * 8, *(unsigned char *)&endian, sizeof(struct WifiPayload));
#ifdef __ARM_PCS_VFP
    puts("float_calling_convention=vfp");
#else
    puts("float_calling_convention=base");
#endif
    puts("android_auto_api_calls=0");
    puts("network_changes=0");
    return 0;
}
