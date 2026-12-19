#include "procprof.h"
#include <errno.h>
#include <stdio.h>

int main(void) {
    ProcessSample prev = { .cpu_ticks = 100, .when = { .tv_sec = 10, .tv_nsec = 0 } };
    ProcessSample cur = { .cpu_ticks = 112, .when = { .tv_sec = 10, .tv_nsec = 500000000 } };
    double cpu = calculate_cpu_usage(&prev, &cur, 100);
    if (cpu < 23.999 || cpu > 24.001) { fprintf(stderr, "CPU formula: %f\n", cpu); return 1; }
    cur.when = prev.when;
    if (calculate_cpu_usage(&prev, &cur, 100) != -1.0) return 2;
    IoInfo a = { .read_bytes = 4, .write_bytes = 8 };
    IoInfo b = { .read_bytes = 20, .write_bytes = 40 };
    MonitorSummary summary = {0};
    if (accumulate_io_delta(&a, &b, &summary) < 0 || summary.read_bytes != 16 || summary.write_bytes != 32) return 3;
    return 0;
}
