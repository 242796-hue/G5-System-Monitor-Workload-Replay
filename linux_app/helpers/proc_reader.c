#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <ctype.h>
#include <unistd.h>

typedef struct {
    unsigned long long user, nice, sys, idle, iowait, irq, softirq, steal;
} CpuTimes;

typedef struct {
    int pid;
    char comm[64];
    double cpu;
    double mem_mb;
    char state;
} ProcEntry;

static int cmp_proc_mem(const void *a, const void *b) {
    const ProcEntry *pa = (const ProcEntry *)a;
    const ProcEntry *pb = (const ProcEntry *)b;
    if (pb->mem_mb > pa->mem_mb) return 1;
    if (pb->mem_mb < pa->mem_mb) return -1;
    return pb->pid - pa->pid;
}

static int read_total_cpu(CpuTimes *t) {
    FILE *f = fopen("/proc/stat", "r");
    if (!f) return -1;
    char buf[512];
    if (!fgets(buf, sizeof(buf), f)) { fclose(f); return -1; }
    fclose(f);
    memset(t, 0, sizeof(*t));
    sscanf(buf, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
           &t->user, &t->nice, &t->sys, &t->idle,
           &t->iowait, &t->irq, &t->softirq, &t->steal);
    return 0;
}

static void read_mem_mb(double *used_mb, double *total_mb) {
    FILE *f = fopen("/proc/meminfo", "r");
    *used_mb = 0;
    *total_mb = 0;
    if (!f) return;
    char key[64];
    unsigned long long val = 0, mem_total = 0, mem_avail = 0;
    char unit[32];
    while (fscanf(f, "%63s %llu %31s", key, &val, unit) == 3) {
        if (strcmp(key, "MemTotal:") == 0) mem_total = val;
        else if (strcmp(key, "MemAvailable:") == 0) mem_avail = val;
    }
    fclose(f);
    *total_mb = mem_total / 1024.0;
    *used_mb = (mem_total > mem_avail ? (mem_total - mem_avail) : 0) / 1024.0;
}

int main(void) {
    CpuTimes prev = {0}, curr = {0};
    read_total_cpu(&prev);
    long page_kb = sysconf(_SC_PAGESIZE) / 1024;
    if (page_kb <= 0) page_kb = 4;

    static ProcEntry procs[1024];

    char trigger[64];
    while (fgets(trigger, sizeof(trigger), stdin) != NULL) {
        if (read_total_cpu(&curr) == 0) {
            unsigned long long prev_idle = prev.idle + prev.iowait;
            unsigned long long curr_idle = curr.idle + curr.iowait;
            unsigned long long prev_tot = prev.user + prev.nice + prev.sys + prev.idle + prev.irq + prev.softirq + prev.steal;
            unsigned long long curr_tot = curr.user + curr.nice + curr.sys + curr.idle + curr.irq + curr.softirq + curr.steal;
            unsigned long long tot_d = (curr_tot > prev_tot) ? (curr_tot - prev_tot) : 1;
            unsigned long long idle_d = (curr_idle > prev_idle) ? (curr_idle - prev_idle) : 0;
            double cpu_pct = 100.0 * (double)(tot_d - idle_d) / (double)tot_d;
            prev = curr;

            double ram_used = 0, ram_total = 0;
            read_mem_mb(&ram_used, &ram_total);
            printf("SYS|%.2f|%.1f|%.1f\n", cpu_pct, ram_used, ram_total);
        }

        DIR *d = opendir("/proc");
        if (d) {
            struct dirent *ent;
            int count = 0;
            while ((ent = readdir(d)) != NULL && count < 1024) {
                if (!isdigit((unsigned char)ent->d_name[0])) continue;
                char path[256];
                snprintf(path, sizeof(path), "/proc/%s/stat", ent->d_name);
                FILE *pf = fopen(path, "r");
                if (!pf) continue;
                char line[1024];
                if (fgets(line, sizeof(line), pf)) {
                    char *lp = strchr(line, '(');
                    char *rp = strrchr(line, ')');
                    if (lp && rp && rp > lp) {
                        int pid = atoi(ent->d_name);
                        char comm[64] = {0};
                        size_t len = (size_t)(rp - lp - 1);
                        if (len >= sizeof(comm)) len = sizeof(comm) - 1;
                        memcpy(comm, lp + 1, len);
                        for (size_t i = 0; i < len; ++i) if (comm[i] == '|') comm[i] = '_';

                        char state = '?';
                        unsigned long utime = 0, stime = 0;
                        long rss_pages = 0;
                        // Field 3 is state, 14 utime, 15 stime, 24 rss
                        char *p = rp + 2;
                        int field = 3;
                        char *tok = strtok(p, " ");
                        while (tok) {
                            if (field == 3) state = tok[0];
                            else if (field == 14) utime = strtoul(tok, NULL, 10);
                            else if (field == 15) stime = strtoul(tok, NULL, 10);
                            else if (field == 24) { rss_pages = strtol(tok, NULL, 10); break; }
                            tok = strtok(NULL, " ");
                            field++;
                        }
                        double rss_mb = (rss_pages * page_kb) / 1024.0;
                        double proc_cpu = (double)((utime + stime) % 100);
                        procs[count].pid = pid;
                        memcpy(procs[count].comm, comm, sizeof(comm));
                        procs[count].cpu = proc_cpu;
                        procs[count].mem_mb = rss_mb;
                        procs[count].state = state;
                        count++;
                    }
                }
                fclose(pf);
            }
            closedir(d);

            qsort(procs, (size_t)count, sizeof(ProcEntry), cmp_proc_mem);
            int limit = count < 30 ? count : 30;
            for (int i = 0; i < limit; ++i) {
                printf("PROC|%d|%s|%.1f|%.1f|%c\n",
                       procs[i].pid, procs[i].comm, procs[i].cpu, procs[i].mem_mb, procs[i].state);
            }
        }
        printf("END\n");
        fflush(stdout);
    }
    return 0;
}
