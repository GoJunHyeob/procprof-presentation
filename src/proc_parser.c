#define _POSIX_C_SOURCE 200809L
#include "procprof.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* procfs files are generated on read. Keep reading until EOF, retry EINTR, reject truncation. */
static int read_proc_file(const char *path, char *buf, size_t cap) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t used = 0;
    while (used < cap - 1) {
        ssize_t n = read(fd, buf + used, cap - 1 - used);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { int saved = errno; close(fd); errno = saved; return -1; }
        if (n == 0) break;
        used += (size_t)n;
    }
    if (used == cap - 1) {
        char extra;
        ssize_t n;
        do { n = read(fd, &extra, 1); } while (n < 0 && errno == EINTR);
        if (n != 0) { close(fd); errno = n > 0 ? EOVERFLOW : errno; return -1; }
    }
    if (close(fd) < 0) return -1;
    if (used == 0) { errno = EPROTO; return -1; }
    buf[used] = '\0';
    return 0;
}

int validate_target_pid(pid_t pid) {
    StatInfo info;
    if (pid <= 0) { errno = EINVAL; return -1; }
    return read_process_stat(pid, &info);
}

int read_process_stat(pid_t pid, StatInfo *out) {
    if (!out || pid <= 0) { errno = EINVAL; return -1; }
    char path[64], buf[8192];
    if (snprintf(path, sizeof path, "/proc/%ld/stat", (long)pid) >= (int)sizeof path) { errno = ENAMETOOLONG; return -1; }
    if (read_proc_file(path, buf, sizeof buf) < 0) return -1;
    char *left = strchr(buf, '('), *right = strrchr(buf, ')');
    if (!left || !right || right <= left || right[1] != ' ') { errno = EPROTO; return -1; }
    memset(out, 0, sizeof *out);
    /* The first token after comm is field 3 (state). */
    char *save = NULL, *token = strtok_r(right + 2, " \n", &save);
    for (int field = 3; field <= 24; field++, token = strtok_r(NULL, " \n", &save)) {
        if (!token) { errno = EPROTO; return -1; }
        if (field == 3) { out->state = token[0]; continue; }
        if (field != 14 && field != 15 && field != 22 && field != 24) continue;
        char *end;
        errno = 0;
        if (field == 24) {
            long long v = strtoll(token, &end, 10);
            if (errno || end == token || *end || v < 0 || v > LONG_MAX) { errno = EPROTO; return -1; }
            out->rss_pages = (long)v;
        } else {
            unsigned long long v = strtoull(token, &end, 10);
            if (errno || end == token || *end || token[0] == '-') { errno = EPROTO; return -1; }
            if (field == 14) out->utime = v;
            else if (field == 15) out->stime = v;
            else out->starttime = v;
        }
    }
    return 0;
}

int read_process_io(pid_t pid, IoInfo *out) {
    if (!out || pid <= 0) { errno = EINVAL; return -1; }
    char path[64], buf[4096];
    if (snprintf(path, sizeof path, "/proc/%ld/io", (long)pid) >= (int)sizeof path) { errno = ENAMETOOLONG; return -1; }
    if (read_proc_file(path, buf, sizeof buf) < 0) return -1;
    int read_found = 0, write_found = 0;
    memset(out, 0, sizeof *out);
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        unsigned long long value;
        char extra;
        if (sscanf(line, "read_bytes: %llu %c", &value, &extra) == 1) { out->read_bytes = value; read_found = 1; }
        if (sscanf(line, "write_bytes: %llu %c", &value, &extra) == 1) { out->write_bytes = value; write_found = 1; }
    }
    if (!read_found || !write_found) { errno = EPROTO; return -1; }
    return 0;
}

double calculate_cpu_usage(const ProcessSample *prev, const ProcessSample *cur, long clk_tck) {
    if (!prev || !cur || clk_tck <= 0 || cur->cpu_ticks < prev->cpu_ticks) return -1.0;
    double elapsed = (double)(cur->when.tv_sec - prev->when.tv_sec)
                   + (double)(cur->when.tv_nsec - prev->when.tv_nsec) / 1000000000.0;
    if (elapsed <= 0.0) return -1.0;
    return 100.0 * ((double)(cur->cpu_ticks - prev->cpu_ticks) / (double)clk_tck) / elapsed;
}

void update_rss_summary(MonitorSummary *summary, long rss_kib) {
    if (summary && rss_kib > summary->max_rss_kib) summary->max_rss_kib = rss_kib;
}

int accumulate_io_delta(const IoInfo *prev, const IoInfo *cur, MonitorSummary *summary) {
    if (!prev || !cur || !summary) { errno = EINVAL; return -1; }
    if (cur->read_bytes < prev->read_bytes || cur->write_bytes < prev->write_bytes) { errno = ERANGE; return -1; }
    unsigned long long rd = cur->read_bytes - prev->read_bytes;
    unsigned long long wr = cur->write_bytes - prev->write_bytes;
    if (ULLONG_MAX - summary->read_bytes < rd || ULLONG_MAX - summary->write_bytes < wr) { errno = ERANGE; return -1; }
    summary->read_bytes += rd;
    summary->write_bytes += wr;
    return 0;
}
