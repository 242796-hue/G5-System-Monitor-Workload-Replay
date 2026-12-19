#include "kernel/types.h"
#include "user/user.h"

int
main(void)
{
    int low_pid = fork();

    if(low_pid == 0) {
        setprio(getpid(), 25);

        volatile int x = 0;
        for(int i = 0; i < 40000000; i++)
            x += i;

        printf("Low-priority child (prio=25, pid=%d) finished!\n", getpid());
        exit(0);
    }

    int high_pid = fork();

    if(high_pid == 0) {
        setprio(getpid(), 1);

        volatile int x = 0;
        for(int i = 0; i < 40000000; i++)
            x += i;

        printf("High-priority child (prio=1, pid=%d) finished!\n", getpid());
        exit(0);
    }

    wait(0);
    wait(0);

    exit(0);
}
