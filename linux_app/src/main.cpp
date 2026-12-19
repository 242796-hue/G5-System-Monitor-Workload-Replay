#include <QApplication>
#include <QSocketNotifier>
#include <QMetaType>
#include <QVector>
#include <QPointF>

#include <map>
#include <mutex>
#include <functional>
#include <utility>

#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <errno.h>

#include "signal_bus.h"
#include "mainwindow.h"
#include "ipc_protocol.h"

// =====================================================
// SignalBus static variables
// =====================================================

volatile sig_atomic_t SignalBus::got_sigalrm = 0;
volatile sig_atomic_t SignalBus::got_sigusr1 = 0;
volatile sig_atomic_t SignalBus::got_sigchld = 0;
volatile sig_atomic_t SignalBus::got_sigint = 0;

int SignalBus::wake_pipe[2] = {-1, -1};

// =====================================================
// Child process tracking and callbacks
// =====================================================

static std::mutex g_child_mtx;
static std::map<pid_t, ChildOwner> g_children;

static std::function<void()> g_onAlrm;
static std::function<void()> g_onUsr1;
static std::function<void(pid_t, int, ChildOwner)> g_onChild;
static std::function<void()> g_onInt;

// =====================================================
// Signal handler
// =====================================================

static void signalHandler(int sig)
{
    if (sig == SIGALRM)
        SignalBus::got_sigalrm = 1;
    else if (sig == SIGUSR1)
        SignalBus::got_sigusr1 = 1;
    else if (sig == SIGCHLD)
        SignalBus::got_sigchld = 1;
    else if (sig == SIGINT)
        SignalBus::got_sigint = 1;

    // Wake up Qt event loop
    if (SignalBus::wake_pipe[1] != -1) {
        char byte = 1;
        ssize_t result = write(SignalBus::wake_pipe[1], &byte, 1);
        (void)result;
    }
}

// =====================================================
// Register child process
// =====================================================

void SignalBus::registerChild(pid_t pid, ChildOwner owner)
{
    if (pid <= 0)
        return;

    std::lock_guard<std::mutex> lock(g_child_mtx);
    g_children[pid] = owner;
}

// =====================================================
// Set callbacks
// =====================================================

void SignalBus::setCallbacks(
    std::function<void()> onAlrm,
    std::function<void()> onUsr1,
    std::function<void(pid_t, int, ChildOwner)> onChildExit,
    std::function<void()> onInt)
{
    g_onAlrm = std::move(onAlrm);
    g_onUsr1 = std::move(onUsr1);
    g_onChild = std::move(onChildExit);
    g_onInt = std::move(onInt);
}

// =====================================================
// Install signal handlers
// =====================================================

void SignalBus::installHandlers()
{
    if (pipe(wake_pipe) == -1) {
        perror("SignalBus pipe");
        wake_pipe[0] = -1;
        wake_pipe[1] = -1;
        return;
    }

    // Make both pipe ends non-blocking
    for (int i = 0; i < 2; ++i) {
        int flags = fcntl(wake_pipe[i], F_GETFL, 0);
        if (flags != -1)
            fcntl(wake_pipe[i], F_SETFL, flags | O_NONBLOCK);
    }

    // Avoid application termination on broken pipes
    signal(SIGPIPE, SIG_IGN);

    struct sigaction sa {};
    sa.sa_handler = signalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;

    sigaction(SIGALRM, &sa, nullptr);
    sigaction(SIGUSR1, &sa, nullptr);
    sigaction(SIGCHLD, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
}

// =====================================================
// Process pending signals in Qt main thread
// =====================================================

void SignalBus::processPendingSignals()
{
    // Drain wake-up pipe
    if (wake_pipe[0] != -1) {
        char buffer[128];

        while (read(wake_pipe[0], buffer, sizeof(buffer)) > 0) {
            // Keep reading until pipe is empty
        }
    }

    // Copy and reset flags
    sig_atomic_t alrm = got_sigalrm;
    sig_atomic_t usr1 = got_sigusr1;
    sig_atomic_t chld = got_sigchld;
    sig_atomic_t intr = got_sigint;

    got_sigalrm = 0;
    got_sigusr1 = 0;
    got_sigchld = 0;
    got_sigint = 0;

    if (alrm && g_onAlrm)
        g_onAlrm();

    if (usr1 && g_onUsr1)
        g_onUsr1();

    // Reap registered child processes
    if (chld) {
        int status = 0;
        pid_t pid;

        while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
            ChildOwner owner;
            bool knownChild = false;

            {
                std::lock_guard<std::mutex> lock(g_child_mtx);

                auto it = g_children.find(pid);

                if (it != g_children.end()) {
                    owner = it->second;
                    g_children.erase(it);
                    knownChild = true;
                }
            }

            if (knownChild && g_onChild)
                g_onChild(pid, status, owner);
        }
    }

    if (intr && g_onInt)
        g_onInt();
}

// =====================================================
// Main application
// =====================================================

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    qRegisterMetaType<SystemStats>("SystemStats");
    qRegisterMetaType<QVector<QPointF>>("QVector<QPointF>");
    qRegisterMetaType<QList<QStringList>>("QList<QStringList>");
    qRegisterMetaType<pid_t>("pid_t");

    // Install signal handlers before starting modules
    SignalBus::installHandlers();

    M1Monitor m1;
    M2Replay m2;
    M3Controller m3;

    // Start modules in required order
    m3.start();
    m2.start();
    m1.start();

    MainWindow win(&m1, &m2, &m3);
    win.show();

    // Cleanup only once
    bool cleanedUp = false;

    auto cleanup = [&]() {
        if (cleanedUp)
            return;

        cleanedUp = true;

        m1.stop();
        m2.stop();
        m3.stop();

        app.quit();
    };

    // Connect signal callbacks
    SignalBus::setCallbacks(
        [&]() {
            m1.onSigAlrm();
        },

        [&]() {
            m2.onSigUsr1();
        },

        [&](pid_t pid, int status, ChildOwner owner) {
            if (owner == ChildOwner::M1_PROC_READER) {
                m1.onChildExited(pid, status);
            }
            else if (owner == ChildOwner::M2_WORKLOAD_JOB) {
                m2.onChildExited(pid, status);
            }
            else if (owner == ChildOwner::M3_RENICE_HELPER) {
                m3.onChildExited(pid, status);
            }
        },

        [&]() {
            cleanup();
        }
    );

    // Connect signal pipe to Qt event loop
    if (SignalBus::wake_pipe[0] != -1) {
        auto *sigNotifier = new QSocketNotifier(
            SignalBus::wake_pipe[0],
            QSocketNotifier::Read,
            &app
        );

        QObject::connect(
            sigNotifier,
            &QSocketNotifier::activated,
            &app,
            []() {
                SignalBus::processPendingSignals();
            }
        );
    }

    int result = app.exec();

    cleanup();

    // Close signal pipe
    if (SignalBus::wake_pipe[0] != -1)
        close(SignalBus::wake_pipe[0]);

    if (SignalBus::wake_pipe[1] != -1)
        close(SignalBus::wake_pipe[1]);

    return result;
}
