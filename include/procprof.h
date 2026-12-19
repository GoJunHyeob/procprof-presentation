#ifndef PROCPROF_H
#define PROCPROF_H

#include <signal.h>
#include <stdint.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <time.h>

typedef enum { MODE_COMMAND, MODE_PID } MonitorMode;
typedef struct {
    MonitorMode mode;
    pid_t pid;
    int interval_ms;
    const char *output_path;
    char **command;
} MonitorConfig;
typedef struct {
    unsigned long long utime, stime, starttime;
    long rss_pages;
    char state;
} StatInfo;
typedef struct {
    unsigned long long read_bytes, write_bytes;
} IoInfo;
typedef struct {
    long long elapsed_ms;
    pid_t pid;
    unsigned long long cpu_ticks;
    unsigned long long starttime;
    long rss_kib;
    IoInfo io;
    struct timespec when;
    double cpu_percent;
} ProcessSample;
typedef struct {
    unsigned long samples;
    double max_cpu_percent;
    long max_rss_kib;
    unsigned long long read_bytes, write_bytes;
} MonitorSummary;
typedef struct {
    int csv_fd;
    pid_t child_pid;
    int child_reaped;
    int child_status;
    struct rusage child_usage;
} MonitorContext;

extern volatile sig_atomic_t g_stop_requested;

int parse_arguments(int argc, char **argv, MonitorConfig *cfg);
int launch_target(const MonitorConfig *cfg, pid_t *child_pid);
int reap_child(pid_t child_pid, int *status, struct rusage *usage);
int validate_target_pid(pid_t pid);
int read_process_stat(pid_t pid, StatInfo *out);
double calculate_cpu_usage(const ProcessSample *prev, const ProcessSample *cur, long clk_tck);
void update_rss_summary(MonitorSummary *summary, long rss_kib);
int read_process_io(pid_t pid, IoInfo *out);
int accumulate_io_delta(const IoInfo *prev, const IoInfo *cur, MonitorSummary *summary);
int open_csv_output(const char *path, int *fd);
int write_csv_record(int fd, const ProcessSample *sample);
void print_resource_summary(const MonitorSummary *summary, const char *reason);
int install_signal_handlers(void);
int should_stop_monitoring(const StatInfo *baseline, const StatInfo *current);
void cleanup_resources(MonitorContext *ctx);

#endif
