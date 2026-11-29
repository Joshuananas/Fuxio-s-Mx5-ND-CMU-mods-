#include <fcntl.h>
#include <unistd.h>
#include <string.h>

__attribute__((constructor))
static void preload_probe_init(void)
{
    static const char msg[] = "preload_probe: constructor ran\n";
    int fd = open("/tmp/preload_probe.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        write(fd, msg, sizeof(msg) - 1);
        close(fd);
    }
}
