#define _POSIX_C_SOURCE 200809L
#include "procprof.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int write_all(int fd, const char *buf, size_t len) {
    while (len) {
        ssize_t n = write(fd, buf, len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return -1;
        if (n == 0) { errno = EIO; return -1; }
        buf += n; len -= (size_t)n;
    }
    return 0;
}

int open_csv_output(const char *path, int *fd) {
    if (!path || !fd) { errno = EINVAL; return -1; }
    int opened = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (opened < 0) return -1;
    static const char header[] = "elapsed_ms,pid,cpu_percent,rss_kib,read_bytes,write_bytes\n";
    if (write_all(opened, header, sizeof header - 1) < 0) {
        int saved = errno; close(opened); errno = saved; return -1;
    }
    *fd = opened;
    return 0;
}

int write_csv_record(int fd, const ProcessSample *sample) {
    if (fd < 0 || !sample) { errno = EINVAL; return -1; }
    char line[256];
    int n = snprintf(line, sizeof line, "%lld,%ld,%.2f,%ld,%llu,%llu\n",
        sample->elapsed_ms, (long)sample->pid, sample->cpu_percent, sample->rss_kib,
        sample->io.read_bytes, sample->io.write_bytes);
    if (n < 0 || n >= (int)sizeof line) { errno = EOVERFLOW; return -1; }
    return write_all(fd, line, (size_t)n);
}

void print_resource_summary(const MonitorSummary *s, const char *reason) {
    if (!s) return;
    printf("Summary: samples=%lu, max_cpu_percent=%.2f, max_rss_kib=%ld, read_bytes=%llu, write_bytes=%llu\n",
        s->samples, s->max_cpu_percent, s->max_rss_kib, s->read_bytes, s->write_bytes);
    printf("Exit: %s\n", reason ? reason : "unknown");
}
