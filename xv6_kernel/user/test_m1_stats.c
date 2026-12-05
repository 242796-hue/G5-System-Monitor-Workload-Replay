
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pstat.h"
#include "user/user.h"

int main(void) {
    struct pstat st;
    int pid = getpid();

    volatile int sum = 0;

    for(int i = 0; i < 5000000; i++)
        sum += i;

    if(fork() == 0) {
        exit(0);
    }

    wait(0);

    if(getprocstats(pid, &st) == 0) {
        printf("PID: %d | Name: %s | CPU Ticks: %lu | Context Switches: %lu\n",
               st.pid, st.name, st.cpu_ticks, st.ctx_switches);
    } else {
        printf("getprocstats failed\n");
    }

    exit(0);
}
