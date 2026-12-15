#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    if (!strcmp(argv[1], "memory")) {
        volatile char *p = malloc(16 * 1024 * 1024);
        if (!p) return 1;
        for (size_t i = 0; i < 16 * 1024 * 1024; i += 4096) p[i] = 1;
        struct timespec t = { .tv_sec = 1, .tv_nsec = 0 }; nanosleep(&t, NULL);
        free((void *)p); return 0;
    }
    if (!strcmp(argv[1], "io")) {
        struct timespec before = { .tv_sec = 0, .tv_nsec = 500000000L };
        nanosleep(&before, NULL);
        int fd = open(argv[2], O_CREAT | O_WRONLY | O_TRUNC, 0600);
        if (fd < 0) return 1;
        char buf[4096] = {0};
        for (int i = 0; i < 256; i++) if (write(fd, buf, sizeof buf) != (ssize_t)sizeof buf) return 1;
        fsync(fd);
        struct timespec t = { .tv_sec = 1, .tv_nsec = 0 }; nanosleep(&t, NULL);
        close(fd); return 0;
    }
    if (!strcmp(argv[1], "cpu")) {
        volatile unsigned long long x = 0;
        for (unsigned long long i = 0; i < 200000000ULL; i++) x += i;
        return x == 0;
    }
    return 2;
}
