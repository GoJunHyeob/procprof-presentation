#define _GNU_SOURCE
#include "procprof.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

volatile sig_atomic_t g_stop_requested = 0;

static void usage(FILE *stream) {
    fprintf(stream, "Usage: procprof [--interval-ms N] --output FILE -- COMMAND [ARG...]\n"
                    "       procprof --pid PID [--interval-ms N] --output FILE\n");
}

int parse_arguments(int argc, char **argv, MonitorConfig *cfg) {
    if (!cfg) { errno = EINVAL; return -1; }
    *cfg = (MonitorConfig){ .mode = MODE_COMMAND, .interval_ms = 500 };
    int pid_seen = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--")) { cfg->command = &argv[i + 1]; break; }
        if (!strcmp(argv[i], "--help")) { usage(stdout); return 1; }
        if ((!strcmp(argv[i], "--interval-ms") || !strcmp(argv[i], "--pid") || !strcmp(argv[i], "--output")) && i + 1 >= argc) break;
        if (!strcmp(argv[i], "--output")) { cfg->output_path = argv[++i]; continue; }
        if (!strcmp(argv[i], "--interval-ms") || !strcmp(argv[i], "--pid")) {
            int is_pid = !strcmp(argv[i], "--pid");
            const char *value = argv[++i]; char *end = NULL;
            errno = 0;
            long parsed = strtol(value, &end, 10);
            if (errno || !*value || *end || parsed <= 0 || parsed > (is_pid ? INT_MAX : 60000)) {
                fprintf(stderr, "invalid %s: %s\n", is_pid ? "PID" : "interval", value);
                errno = EINVAL; return -1;
            }
            if (is_pid) { cfg->pid = (pid_t)parsed; cfg->mode = MODE_PID; pid_seen = 1; }
            else cfg->interval_ms = (int)parsed;
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]); errno = EINVAL; return -1;
    }
    if (!cfg->output_path || !*cfg->output_path || (pid_seen && cfg->command) || (!pid_seen && (!cfg->command || !cfg->command[0]))) {
        usage(stderr); errno = EINVAL; return -1;
    }
    return 0;
}

int launch_target(const MonitorConfig *cfg, pid_t *child_pid) {
    if (!cfg || !child_pid || !cfg->command) { errno = EINVAL; return -1; }
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        struct sigaction action = { .sa_handler = SIG_DFL };
        sigemptyset(&action.sa_mask);
        sigaction(SIGINT, &action, NULL);
        execvp(cfg->command[0], cfg->command);
        fprintf(stderr, "execvp(%s): %s\n", cfg->command[0], strerror(errno));
        _exit(127);
    }
    *child_pid = pid;
    return 0;
}

int reap_child(pid_t child_pid, int *status, struct rusage *usage) {
    pid_t result;
    do { result = wait4(child_pid, status, 0, usage); } while (result < 0 && errno == EINTR);
    return result == child_pid ? 0 : -1;
}

static int check_child(MonitorContext *ctx) {
    if (ctx->child_pid <= 0 || ctx->child_reaped) return 0;
    pid_t result;
    do { result = wait4(ctx->child_pid, &ctx->child_status, WNOHANG, &ctx->child_usage); }
    while (result < 0 && errno == EINTR);
    if (result < 0) return -1;
    if (result == ctx->child_pid) { ctx->child_reaped = 1; return 1; }
    return 0;
}

static void on_sigint(int unused) { (void)unused; g_stop_requested = 1; }

int install_signal_handlers(void) {
    struct sigaction action = { .sa_handler = on_sigint };
    sigemptyset(&action.sa_mask);
    return sigaction(SIGINT, &action, NULL);
}

int should_stop_monitoring(const StatInfo *baseline, const StatInfo *current) {
    return g_stop_requested || (baseline && current && baseline->starttime != current->starttime);
}

void cleanup_resources(MonitorContext *ctx) {
    if (!ctx) return;
    if (ctx->csv_fd >= 0) {
        if (close(ctx->csv_fd) < 0) perror("close CSV");
        ctx->csv_fd = -1;
    }
    if (ctx->child_pid <= 0 || ctx->child_reaped) return;
    int check = check_child(ctx);
    if (check == 1) return;
    if (check < 0) { perror("wait4"); return; }
    if (kill(ctx->child_pid, SIGTERM) < 0 && errno != ESRCH) perror("kill SIGTERM");
    for (int i = 0; i < 10 && !ctx->child_reaped; i++) {
        struct timespec pause = { .tv_sec = 0, .tv_nsec = 100000000L };
        while (nanosleep(&pause, &pause) < 0 && errno == EINTR) {}
        if (check_child(ctx) < 0) break;
    }
    if (!ctx->child_reaped) {
        if (kill(ctx->child_pid, SIGKILL) < 0 && errno != ESRCH) perror("kill SIGKILL");
        if (reap_child(ctx->child_pid, &ctx->child_status, &ctx->child_usage) == 0) ctx->child_reaped = 1;
        else perror("wait4");
    }
}

static long long elapsed_ms(const struct timespec *start, const struct timespec *now) {
    return (long long)(now->tv_sec - start->tv_sec) * 1000LL
        + (long long)(now->tv_nsec - start->tv_nsec) / 1000000LL;
}

static int collect_sample(pid_t pid, const struct timespec *start, long page_size,
                          ProcessSample *out, StatInfo *stat) {
    if (read_process_stat(pid, stat) < 0) return -1;
    if (stat->state == 'Z' || stat->state == 'X') { errno = ESRCH; return -1; }
    IoInfo io;
    if (read_process_io(pid, &io) < 0) return -1;
    /* Reject a PID that was reused between reading stat and io. */
    StatInfo after;
    if (read_process_stat(pid, &after) < 0) return -1;
    if (after.starttime != stat->starttime) { errno = ESTALE; return -1; }
    if (clock_gettime(CLOCK_MONOTONIC, &out->when) < 0) return -1;
    if (stat->rss_pages < 0 || stat->rss_pages > LONG_MAX / page_size) { errno = ERANGE; return -1; }
    *out = (ProcessSample){ .pid = pid, .cpu_ticks = stat->utime + stat->stime,
        .starttime = stat->starttime, .rss_kib = stat->rss_pages * page_size / 1024,
        .io = io, .when = out->when, .elapsed_ms = elapsed_ms(start, &out->when) };
    return 0;
}

static int sleep_interval(int ms) {
    struct timespec pause = { .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L };
    while (!g_stop_requested && nanosleep(&pause, &pause) < 0) {
        if (errno != EINTR) return -1;
    }
    return 0;
}

int main(int argc, char **argv) {
    MonitorConfig cfg;
    int parsed = parse_arguments(argc, argv, &cfg);
    if (parsed == 1) return 0;
    if (parsed < 0) return 2;
    long clk_tck = sysconf(_SC_CLK_TCK), page_size = sysconf(_SC_PAGESIZE);
    if (clk_tck <= 0 || page_size <= 0) { perror("sysconf"); return 1; }
    if (install_signal_handlers() < 0) { perror("sigaction"); return 1; }
    if (cfg.mode == MODE_PID && validate_target_pid(cfg.pid) < 0) {
        fprintf(stderr, "process not found or inaccessible (pid %ld): %s\n", (long)cfg.pid, strerror(errno));
        return 1;
    }
    MonitorContext ctx = { .csv_fd = -1 };
    if (open_csv_output(cfg.output_path, &ctx.csv_fd) < 0) { perror("open CSV"); return 1; }
    if (cfg.mode == MODE_COMMAND) {
        if (launch_target(&cfg, &ctx.child_pid) < 0) { perror("fork"); cleanup_resources(&ctx); return 1; }
        cfg.pid = ctx.child_pid;
        printf("Monitoring child pid=%ld\n", (long)cfg.pid);
    } else printf("Monitoring pid=%ld\n", (long)cfg.pid);
    fflush(stdout);

    struct timespec start;
    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) { perror("clock_gettime"); cleanup_resources(&ctx); return 1; }
    MonitorSummary summary = {0};
    ProcessSample previous = {0};
    StatInfo baseline = {0};
    int have_previous = 0, result = 0, permission_retries = 0;
    const char *reason = "target ended";
    while (!g_stop_requested) {
        int child_state = cfg.mode == MODE_COMMAND ? check_child(&ctx) : 0;
        if (child_state < 0) { perror("wait4"); reason = "wait error"; result = 1; break; }
        if (child_state > 0) break;
        ProcessSample current = {0}; StatInfo current_stat;
        if (collect_sample(cfg.pid, &start, page_size, &current, &current_stat) < 0) {
            int saved = errno;
            /* A child may be temporarily unreadable while exec changes credentials. */
            if (cfg.mode == MODE_COMMAND && (saved == EACCES || saved == EPERM) && permission_retries < 10) {
                permission_retries++;
                struct timespec retry = { .tv_sec = 0, .tv_nsec = 20000000L };
                while (!g_stop_requested && nanosleep(&retry, &retry) < 0 && errno == EINTR) {}
                continue;
            }
            if (saved == ENOENT || saved == ESRCH || saved == ESTALE) {
                reason = saved == ESTALE ? "PID reused" : "target ended";
                break;
            }
            fprintf(stderr, "read /proc/%ld: %s\n", (long)cfg.pid, strerror(saved));
            reason = "sampling error"; result = 1; break;
        }
        permission_retries = 0;
        if (!have_previous) baseline = current_stat;
        if (should_stop_monitoring(&baseline, &current_stat)) { reason = "PID reused or interrupted"; break; }
        MonitorSummary next_summary = summary;
        if (have_previous) {
            current.cpu_percent = calculate_cpu_usage(&previous, &current, clk_tck);
            if (current.cpu_percent < 0 || accumulate_io_delta(&previous.io, &current.io, &next_summary) < 0) {
                fprintf(stderr, "counter/timing error: %s\n", strerror(errno));
                reason = "counter error"; result = 1; break;
            }
        }
        if (write_csv_record(ctx.csv_fd, &current) < 0) { perror("write CSV"); reason = "CSV write error"; result = 1; break; }
        next_summary.samples++;
        if (current.cpu_percent > next_summary.max_cpu_percent) next_summary.max_cpu_percent = current.cpu_percent;
        update_rss_summary(&next_summary, current.rss_kib);
        summary = next_summary;
        previous = current; have_previous = 1;
        if (sleep_interval(cfg.interval_ms) < 0) { perror("nanosleep"); reason = "sleep error"; result = 1; break; }
    }
    if (g_stop_requested) { reason = "interrupted"; result = 130; }
    cleanup_resources(&ctx);
    if (cfg.mode == MODE_COMMAND && ctx.child_reaped) {
        if (WIFEXITED(ctx.child_status)) {
            printf("Child exit status=%d\n", WEXITSTATUS(ctx.child_status));
            if (!result && WEXITSTATUS(ctx.child_status)) result = WEXITSTATUS(ctx.child_status);
        } else if (WIFSIGNALED(ctx.child_status)) {
            printf("Child signal=%d\n", WTERMSIG(ctx.child_status));
            if (!result) result = 128 + WTERMSIG(ctx.child_status);
        }
        printf("Child rusage: user=%ld.%06ld s, system=%ld.%06ld s, maxrss=%ld KiB\n",
            (long)ctx.child_usage.ru_utime.tv_sec, (long)ctx.child_usage.ru_utime.tv_usec,
            (long)ctx.child_usage.ru_stime.tv_sec, (long)ctx.child_usage.ru_stime.tv_usec,
            ctx.child_usage.ru_maxrss);
    }
    print_resource_summary(&summary, reason);
    return result;
}
