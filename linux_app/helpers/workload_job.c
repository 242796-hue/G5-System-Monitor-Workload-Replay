#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <math.h>

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

int main(int argc, char *argv[]) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <job_id> <burst_ms> <mem_kb>\n", argv[0]);
        return 1;
    }
    int job_id = atoi(argv[1]);
    int burst_ms = atoi(argv[2]);
    int mem_kb = atoi(argv[3]);
    if (burst_ms <= 0) burst_ms = 200;
    if (mem_kb < 64) mem_kb = 64;

    size_t bytes = (size_t)mem_kb * 1024ULL;
    volatile char *buf = (volatile char *)malloc(bytes);
    if (buf) {
        for (size_t i = 0; i < bytes; i += 4096) buf[i] = (char)(i & 0xFF);
    }

    long long t0 = now_ms();
    volatile double acc = 1.0001;
    while (now_ms() - t0 < burst_ms) {
        for (int k = 0; k < 50000; ++k) {
            acc = sin(acc) + cos(acc) + 1.001;
        }
    }
    long long elapsed = now_ms() - t0;

    printf("TIMING|%d|%d|%lld\n", job_id, (int)getpid(), elapsed);
    fflush(stdout);
    free((void *)buf);
    return 0;
    
}
