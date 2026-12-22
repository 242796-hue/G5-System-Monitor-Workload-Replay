#ifndef SIGNAL_BUS_H
#define SIGNAL_BUS_H

#include <csignal>
#include <sys/types.h>
#include <functional>

enum class ChildOwner { M1_PROC_READER, M2_WORKLOAD_JOB, M3_RENICE_HELPER };

struct SignalBus {
    static volatile sig_atomic_t got_sigalrm;
    static volatile sig_atomic_t got_sigusr1;
    static volatile sig_atomic_t got_sigchld;
    static volatile sig_atomic_t got_sigint;
    static int wake_pipe[2];

    static void registerChild(pid_t pid, ChildOwner owner);
    static void setCallbacks(std::function<void()> onAlrm,
                             std::function<void()> onUsr1,
                             std::function<void(pid_t, int, ChildOwner)> onChildExit,
                             std::function<void()> onInt);
    static void installHandlers();
    static void processPendingSignals();
};


#endif // SIGNAL_BUS_H
