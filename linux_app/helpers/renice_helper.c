
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>

int main(int argc, char *argv[]) {

    if (argc < 3) {
        fprintf(stderr,
            "Usage: %s <renice|stop|resume|kill> <pid> [nice_val]\n",
            argv[0]);
        return 2;
    }

    const char *action = argv[1];
    int pid = atoi(argv[2]);

    if (pid <= 0 || (kill(pid, 0) == -1 && errno == ESRCH)) {
        printf("NOT_FOUND|%d\n", pid);
        fflush(stdout);
        return 1;
    }

    if (strcmp(action, "renice") == 0) {

        int val = (argc >= 4) ? atoi(argv[3]) : 5;

        if (setpriority(PRIO_PROCESS, (id_t)pid, val) == -1) {
            printf("ERR|%d|%s\n", pid, strerror(errno));
            fflush(stdout);
            return 1;
        }

        printf("OK|%d|RENICED:%d\n", pid, val);

    } else if (strcmp(action, "stop") == 0) {

        if (kill(pid, SIGSTOP) == -1) {
            printf("ERR|%d|SIGSTOP_FAIL\n", pid);
            return 1;
        }

        printf("OK|%d|PAUSED\n", pid);

    } else if (strcmp(action, "resume") == 0) {

        if (kill(pid, SIGCONT) == -1) {
            printf("ERR|%d|SIGCONT_FAIL\n", pid);
            return 1;
        }

        printf("OK|%d|RESUMED\n", pid);

    } else if (strcmp(action, "kill") == 0) {

        if (kill(pid, SIGKILL) == -1) {
            printf("ERR|%d|SIGKILL_FAIL\n", pid);
            return 1;
        }

        printf("OK|%d|KILLED\n", pid);

    } else {

        printf("ERR|%d|UNKNOWN_ACTION\n", pid);
        return 2;
    }

    fflush(stdout);
    return 0;
}
