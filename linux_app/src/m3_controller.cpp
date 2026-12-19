
#include "m3_controller.h"
#include "signal_bus.h"
#include <QCoreApplication>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <chrono>
#include <algorithm>

M3Controller::M3Controller(QObject* parent) : QObject(parent) {
    pthread_mutex_init(&table_mutex_, nullptr);
    sem_init(&sem_cmd_slots_, 0, 4);
    sem_init(&sem_cmd_ready_, 0, 0);

    // Seed initial sample processes for Banker/WFG testing
    active_table_[101] = {101, 101, {2, 1, 1}, {6, 4, 3}, {0, 0, 0}};
    active_table_[102] = {102, 101, {3, 2, 2}, {8, 6, 5}, {0, 0, 0}};
    active_table_[103] = {103, 101, {1, 3, 2}, {5, 7, 6}, {0, 0, 0}};
}

M3Controller::~M3Controller() {
    stop();
    pthread_mutex_destroy(&table_mutex_);
    sem_destroy(&sem_cmd_slots_);
    sem_destroy(&sem_cmd_ready_);
}

bool M3Controller::start() {
    ensureFifoExists(FIFO_M2_M3);
    ensureFifoExists(FIFO_M3_M1);

    fifo2_rd_fd_ = ::open(FIFO_M2_M3, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    fifo3_wr_fd_ = ::open(FIFO_M3_M1, O_RDWR | O_NONBLOCK);

    running_ = true;
    emitResourceSnapshot();

    pthread_create(&worker_tid_, nullptr, &M3Controller::commandWorkerEntry, this);

    // M4 Requirement: detached watchdog + 4 MB stack
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 4 * 1024 * 1024);
    pthread_create(&watchdog_tid_, &attr, &M3Controller::watchdogEntry, this);
    pthread_attr_destroy(&attr);

    return true;
}

void M3Controller::stop() {
    if (!running_.exchange(false)) return;

    sem_post(&sem_cmd_ready_);
    sem_post(&sem_cmd_slots_);

    if (fifo2_rd_fd_ >= 0) {
        ::close(fifo2_rd_fd_);
        fifo2_rd_fd_ = -1;
    }
    if (fifo3_wr_fd_ >= 0) {
        ::close(fifo3_wr_fd_);
        fifo3_wr_fd_ = -1;
    }

    pthread_join(worker_tid_, nullptr);
    ::unlink(FIFO_M3_M1);
}

void M3Controller::closeFifo2ReaderForTest() {
    if (fifo2_rd_fd_ >= 0) {
        ::close(fifo2_rd_fd_);
        fifo2_rd_fd_ = -1;
        emit commandFeedback("[M3] Closed FIFO 2 reader side (test mode)", false);
    }
}

void M3Controller::onChildExited(pid_t, int) {
    // Reaped cleanly via SignalBus SIGCHLD handler (0 zombies)
}

void M3Controller::enqueueControlCommand(const std::string& action, int pid, int value) {
    sem_wait(&sem_cmd_slots_);
    pthread_mutex_lock(&table_mutex_);
    cmd_queue_.push({action, pid, value});
    pthread_mutex_unlock(&table_mutex_);
    sem_post(&sem_cmd_ready_);
}

void* M3Controller::commandWorkerEntry(void* arg) {
    static_cast<M3Controller*>(arg)->commandWorkerLoop();
    return nullptr;
}

void* M3Controller::watchdogEntry(void* arg) {
    static_cast<M3Controller*>(arg)->watchdogLoop();
    return nullptr;
}

void M3Controller::commandWorkerLoop() {
    while (running_) {
        sem_wait(&sem_cmd_ready_);
        if (!running_) break;

        pthread_mutex_lock(&table_mutex_);
        if (cmd_queue_.empty()) {
            pthread_mutex_unlock(&table_mutex_);
            continue;
        }

        ControlCmd cmd = cmd_queue_.front();
        cmd_queue_.pop();
        pthread_mutex_unlock(&table_mutex_);

        int st_pipe[2];
        if (pipe(st_pipe) != 0) {
            sem_post(&sem_cmd_slots_);
            continue;
        }

        pid_t child = fork();

        if (child == 0) {
            dup2(st_pipe[1], STDOUT_FILENO);
            close(st_pipe[0]);
            close(st_pipe[1]);

            std::string exe =
                (QCoreApplication::applicationDirPath() + "/renice_helper").toStdString();
            std::string s_pid = std::to_string(cmd.pid);
            std::string s_val = std::to_string(cmd.value);

            char* argv[] = {
                const_cast<char*>(exe.c_str()),
                const_cast<char*>(cmd.action.c_str()),
                const_cast<char*>(s_pid.c_str()),
                const_cast<char*>(s_val.c_str()),
                nullptr
            };

            execv(exe.c_str(), argv);
            _exit(127);
        }

        close(st_pipe[1]);
        SignalBus::registerChild(child, ChildOwner::M3_RENICE_HELPER);

        char buf[256] = {0};
        ssize_t n = ::read(st_pipe[0], buf, sizeof(buf) - 1);
        close(st_pipe[0]);
        sem_post(&sem_cmd_slots_);

        std::string resp = (n > 0)
            ? std::string(buf, static_cast<size_t>(n)) : "";

        auto parts = splitPipe(resp);

        if (!parts.empty() && parts[0] == "NOT_FOUND") {
            emit commandFeedback(QString("PID not found: %1").arg(cmd.pid), true);
            int err = 0;
            writeFifoLine(fifo3_wr_fd_,
                "STATUS|" + std::to_string(cmd.pid) + "|NOT_FOUND", err);

        } else if (parts.size() >= 3 && parts[0] == "OK") {
            QString actionStr = QString::fromStdString(parts[2]).trimmed();
            emit commandFeedback(
                QString("Success: PID %1 -> %2").arg(cmd.pid).arg(actionStr), false);

            int err = 0;
            writeFifoLine(fifo3_wr_fd_,
                "STATUS|" + std::to_string(cmd.pid) + "|" +
                actionStr.toStdString(), err);

        } else {
            emit commandFeedback(
                QString("Control command error for PID %1:\n%2")
                    .arg(cmd.pid).arg(QString::fromStdString(resp)), true);
        }
    }
}

void M3Controller::watchdogLoop() {
    std::string acc;
    char buf[512];

    while (running_) {
        if (fifo2_rd_fd_ < 0) {
            usleep(100000);
            continue;
        }

        ssize_t n = ::read(fifo2_rd_fd_, buf, sizeof(buf) - 1);
        if (n <= 0) {
            usleep(80000);
            continue;
        }

        buf[n] = '\0';
        acc.append(buf, static_cast<size_t>(n));

        size_t pos;
        while ((pos = acc.find('\n')) != std::string::npos) {
            std::string line = acc.substr(0, pos);
            acc.erase(0, pos + 1);

            auto parts = splitPipe(line);
            if (parts.empty()) continue;

            if (parts[0] == "JOB" && parts.size() >= 6) {
                int pid = std::stoi(parts[1]);
                int pgid = std::stoi(parts[2]);
                int cpu = std::stoi(parts[3]);
                int mem = std::stoi(parts[4]);

                pthread_mutex_lock(&table_mutex_);
                last_pgid_ = pgid;
                active_table_[pid] = {
                    pid, pgid, {1, 1, 0},
                    {std::max(2, cpu / 10), std::max(2, mem / 1024), 3},
                    {0, 0, 0}
                };
                pthread_mutex_unlock(&table_mutex_);
                emitResourceSnapshot();

            } else if (parts[0] == "JOB_DONE" && parts.size() >= 2) {
                int pid = std::stoi(parts[1]);

                pthread_mutex_lock(&table_mutex_);
                active_table_.erase(pid);
                pthread_mutex_unlock(&table_mutex_);
                emitResourceSnapshot();

            } else if (parts[0] == "FREEZE_REQ" && parts.size() >= 2) {
                pid_t pgid = std::stoi(parts[1]);
                freezeGroup(pgid);
            }
        }
    }
}

void M3Controller::freezeGroup(pid_t pgid) {
    pid_t target = (pgid > 0) ? pgid : last_pgid_;

    if (target <= 0) {
        emit commandFeedback("No active replay process group to freeze.", true);
        return;
    }

    if (killpg(target, SIGSTOP) == 0) {
        int err = 0;
        writeFifoLine(fifo3_wr_fd_,
            "STATUS|" + std::to_string(target) + "|FROZEN", err);
        emit groupFrozenChanged(true);
        emit commandFeedback(
            QString("[M3] Froze process group PGID %1 via killpg(SIGSTOP)").arg(target),
            false);
    } else {
        emit commandFeedback(
            QString("killpg(SIGSTOP) failed for PGID %1").arg(target), true);
    }
}

void M3Controller::resumeGroup(pid_t pgid) {
    pid_t target = (pgid > 0) ? pgid : last_pgid_;
    if (target <= 0) return;

    if (killpg(target, SIGCONT) == 0) {
        int err = 0;
        writeFifoLine(fifo3_wr_fd_,
            "STATUS|" + std::to_string(target) + "|UNFROZEN", err);
        emit groupFrozenChanged(false);
        emit commandFeedback(
            QString("[M3] Resumed process group PGID %1 via killpg(SIGCONT)").arg(target),
            false);
    }
}

bool M3Controller::isBankerSafe(
    const std::vector<int>& avail,
    const std::vector<std::vector<int>>& alloc,
    const std::vector<std::vector<int>>& need) {

    int n = static_cast<int>(alloc.size());
    int m = static_cast<int>(avail.size());

    std::vector<int> work = avail;
    std::vector<bool> finish(n, false);

    int done = 0;
    while (done < n) {
        bool progressed = false;

        for (int i = 0; i < n; ++i) {
            if (finish[i]) continue;

            bool ok = true;
            for (int j = 0; j < m; ++j) {
                if (need[i][j] > work[j]) {
                    ok = false;
                    break;
                }
            }

            if (ok) {
                for (int j = 0; j < m; ++j)
                    work[j] += alloc[i][j];

                finish[i] = true;
                progressed = true;
                done++;
            }
        }

        if (!progressed) return false;
    }

    return true;
}

static bool dfsWfg(
    int u,
    const std::vector<std::vector<int>>& adj,
    std::vector<int>& state,
    std::vector<int>& parent,
    std::vector<int>& cycle) {

    state[u] = 1;

    for (int v : adj[u]) {
        if (state[v] == 1) {
            cycle.push_back(v);
            for (int cur = u; cur != v && cur != -1; cur = parent[cur])
                cycle.push_back(cur);
            return true;
        }

        if (state[v] == 0) {
            parent[v] = u;
            if (dfsWfg(v, adj, state, parent, cycle))
                return true;
        }
    }

    state[u] = 2;
    return false;
}

bool M3Controller::detectWFGCycle(
    const std::vector<std::vector<int>>& adj,
    std::vector<int>& cycleNodes) {

    int n = static_cast<int>(adj.size());
    std::vector<int> state(n, 0), parent(n, -1);
    cycleNodes.clear();

    for (int i = 0; i < n; ++i) {
        if (state[i] == 0 && dfsWfg(i, adj, state, parent, cycleNodes))
            return true;
    }

    return false;
}

bool M3Controller::submitResourceRequest(
    int pid, int r0, int r1, int r2, QString& outMsg) {

    pthread_mutex_lock(&table_mutex_);

    if (active_table_.find(pid) == active_table_.end()) {
        active_table_[pid] = {pid, pid, {1, 1, 1}, {5, 5, 5}, {0, 0, 0}};
    }

    auto& target = active_table_[pid];
    int rem0 = std::max(0, target.max_need[0] - target.alloc[0]);
    int rem1 = std::max(0, target.max_need[1] - target.alloc[1]);
    int rem2 = std::max(0, target.max_need[2] - target.alloc[2]);
    if (r0 < 0 || r1 < 0 || r2 < 0 || r0 > rem0 || r1 > rem1 || r2 > rem2) {
        outMsg = QString("BLOCKED: Request (%1,%2,%3) exceeds Max Need remaining (%4,%5,%6) for PID %7")
            .arg(r0).arg(r1).arg(r2).arg(rem0).arg(rem1).arg(rem2).arg(pid);
        pthread_mutex_unlock(&table_mutex_);
        emitResourceSnapshot();
        emit commandFeedback(outMsg, true);
        return false;
    }

    std::vector<int> pids;
    std::vector<std::vector<int>> alloc, need;
    std::vector<int> avail = {
        available_[0] - r0,
        available_[1] - r1,
        available_[2] - r2
    };

    bool availOk = (avail[0] >= 0 && avail[1] >= 0 && avail[2] >= 0);

    for (auto& kv : active_table_) {
        pids.push_back(kv.first);

        std::vector<int> a = {
            kv.second.alloc[0], kv.second.alloc[1], kv.second.alloc[2]
        };

        std::vector<int> nd = {
            std::max(0, kv.second.max_need[0] - kv.second.alloc[0]),
            std::max(0, kv.second.max_need[1] - kv.second.alloc[1]),
            std::max(0, kv.second.max_need[2] - kv.second.alloc[2])
        };

        if (kv.first == pid) {
            a[0] += r0; a[1] += r1; a[2] += r2;
            nd[0] = std::max(0, nd[0] - r0);
            nd[1] = std::max(0, nd[1] - r1);
            nd[2] = std::max(0, nd[2] - r2);
        }

        alloc.push_back(a);
        need.push_back(nd);
    }

    bool safe = availOk && isBankerSafe(avail, alloc, need);

    int n = static_cast<int>(pids.size());
    std::vector<std::vector<int>> wfg(n);

    if (!safe && n >= 2) {
        int reqIdx = 0;
        for (int i = 0; i < n; ++i)
            if (pids[i] == pid) reqIdx = i;

        for (int i = 0; i < n; ++i) {
            if (i != reqIdx) {
                wfg[reqIdx].push_back(i);
                if (avail[0] <= 0 || avail[1] <= 0 || avail[2] <= 0)
                    wfg[i].push_back(reqIdx);
            }
        }
    }

    std::vector<int> cycle;
    bool hasCycle = detectWFGCycle(wfg, cycle);

    if (safe) {
        available_[0] = avail[0];
        available_[1] = avail[1];
        available_[2] = avail[2];

        active_table_[pid].alloc[0] += r0;
        active_table_[pid].alloc[1] += r1;
        active_table_[pid].alloc[2] += r2;

        outMsg = QString("SAFE: Resource granted to PID %1").arg(pid);
    } else {
        outMsg = QString("BLOCKED by Banker's Algorithm (Unsafe State)! %1")
            .arg(hasCycle ? "WFG Cycle Detected!" : "No WFG cycle yet.");
    }

    pthread_mutex_unlock(&table_mutex_);
    emitResourceSnapshot();
    emit commandFeedback(outMsg, !safe);
    return safe;
}

void M3Controller::emitResourceSnapshot() {
    pthread_mutex_lock(&table_mutex_);

    QList<QStringList> rows;
    for (const auto& kv : active_table_) {
        const auto& r = kv.second;
        rows.append({
            QString::number(r.pid),
            QString::number(r.pgid),
            QString("%1, %2, %3").arg(r.alloc[0]).arg(r.alloc[1]).arg(r.alloc[2]),
            QString("%1, %2, %3").arg(r.max_need[0]).arg(r.max_need[1]).arg(r.max_need[2]),
            QString("%1, %2, %3").arg(available_[0]).arg(available_[1]).arg(available_[2])
        });
    }

    pthread_mutex_unlock(&table_mutex_);
    emit resourceTableUpdated(rows);
}

void M3Controller::runDeadlockExperiment() {
    QVector<QPointF> bankerPts, wfgPts;
    const int REPS = 200;

    for (int n = 5; n <= 30; n += 5) {
        std::vector<int> avail = {3, 3, 2};
        std::vector<std::vector<int>> alloc(n, {1, 0, 1});
        std::vector<std::vector<int>> need(n, {2, 2, 1});
        std::vector<std::vector<int>> adj(n);

        for (int i = 0; i < n - 1; ++i)
            adj[i].push_back(i + 1);
        adj[n - 1].push_back(0);

        auto t1 = std::chrono::high_resolution_clock::now();
        for (int r = 0; r < REPS; ++r) {
            volatile bool s = isBankerSafe(avail, alloc, need);
            (void)s;
        }
        auto t2 = std::chrono::high_resolution_clock::now();

        std::vector<int> cyc;
        auto t3 = std::chrono::high_resolution_clock::now();
        for (int r = 0; r < REPS; ++r) {
            volatile bool c = detectWFGCycle(adj, cyc);
            (void)c;
        }
        auto t4 = std::chrono::high_resolution_clock::now();

        double bankerMs =
            std::chrono::duration<double, std::milli>(t2 - t1).count();
        double wfgMs =
            std::chrono::duration<double, std::milli>(t4 - t3).count();

        bankerPts.append(QPointF(n, bankerMs));
        wfgPts.append(QPointF(n, wfgMs));
    }

    emit experimentCompleted(bankerPts, wfgPts);
}
