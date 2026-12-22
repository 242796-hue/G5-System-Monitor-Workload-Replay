#include "m1_monitor.h"
#include "signal_bus.h"
#include <QCoreApplication>
#include <QMetaObject>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <list>
#include <queue>
#include <unordered_set>
#include <unordered_map>
#include <cstdio>
#include <cstdlib>

M1Monitor::M1Monitor(QObject* parent) : QObject(parent) {
    pthread_mutex_init(&stats_mutex_, nullptr);
    sem_init(&stats_sem_, 0, 0);
    // Default initial trace in case system is idle
    sampled_trace_ = {1, 2, 3, 4, 1, 2, 5, 1, 2, 3, 4, 5, 6, 7, 2, 3, 1, 4, 8, 5, 2, 3, 6, 7};
}

M1Monitor::~M1Monitor() {
    stop();
    pthread_mutex_destroy(&stats_mutex_);
    sem_destroy(&stats_sem_);
}

bool M1Monitor::spawnProcReader() {
    if (pipe(pipe_to_child_) != 0 || pipe(pipe_from_child_) != 0) return false;

    pid_t pid = fork();
    if (pid < 0) return false;

    if (pid == 0) {
        dup2(pipe_to_child_[0], STDIN_FILENO);
        dup2(pipe_from_child_[1], STDOUT_FILENO);
        close(pipe_to_child_[0]); close(pipe_to_child_[1]);
        close(pipe_from_child_[0]); close(pipe_from_child_[1]);

        std::string exe = (QCoreApplication::applicationDirPath() + "/proc_reader").toStdString();
        char* argv[] = { const_cast<char*>(exe.c_str()), nullptr };
        execv(exe.c_str(), argv);
        _exit(127);
    }

    close(pipe_to_child_[0]); pipe_to_child_[0] = -1;
    close(pipe_from_child_[1]); pipe_from_child_[1] = -1;
    child_pid_ = pid;
    SignalBus::registerChild(pid, ChildOwner::M1_PROC_READER);
    emit logMessage(QString("[M1] Started proc_reader (PID %1)").arg(pid));
    return true;
}

bool M1Monitor::start() {
    ensureFifoExists(FIFO_M1_M2);
    ensureFifoExists(FIFO_M3_M1);

    // Open FIFO1 read-write so writer doesn't block before M2 opens it
    fifo1_wr_fd_ = ::open(FIFO_M1_M2, O_RDWR | O_NONBLOCK);
    fifo3_rd_fd_ = ::open(FIFO_M3_M1, O_RDWR | O_NONBLOCK);

    if (!spawnProcReader()) return false;
    running_ = true;

    pthread_create(&reader_tid_, nullptr, &M1Monitor::statsReaderEntry, this);

    // M4 Requirement: Alert Checker MUST be detached via PTHREAD_CREATE_DETACHED
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&alert_tid_, &attr, &M1Monitor::alertCheckerEntry, this);
    pthread_attr_destroy(&attr);

    pthread_attr_t attr3;
    pthread_attr_init(&attr3);
    pthread_attr_setdetachstate(&attr3, PTHREAD_CREATE_DETACHED);
    pthread_create(&fifo3_tid_, &attr3, &M1Monitor::fifo3ReaderEntry, this);
    pthread_attr_destroy(&attr3);

    alarm(1); // Kick off 1-second SIGALRM loop
    return true;
}

void M1Monitor::stop() {
    if (!running_.exchange(false)) return;
    alarm(0);
    sem_post(&stats_sem_);

    if (child_pid_ > 0) {
        kill(child_pid_, SIGTERM);
        waitpid(child_pid_, nullptr, 0);
        child_pid_ = -1;
    }
    if (pipe_to_child_[1] >= 0) { ::close(pipe_to_child_[1]); pipe_to_child_[1] = -1; }
    if (pipe_from_child_[0] >= 0) { ::close(pipe_from_child_[0]); pipe_from_child_[0] = -1; }
    if (fifo1_wr_fd_ >= 0) { ::close(fifo1_wr_fd_); fifo1_wr_fd_ = -1; }
    if (fifo3_rd_fd_ >= 0) { ::close(fifo3_rd_fd_); fifo3_rd_fd_ = -1; }

    pthread_join(reader_tid_, nullptr);
    ::unlink(FIFO_M1_M2);
}

void M1Monitor::onSigAlrm() {
    if (!running_) return;
    if (pipe_to_child_[1] >= 0) {
        const char* tick = "1\n";
        ssize_t r = ::write(pipe_to_child_[1], tick, 2);
        (void)r;
    }
    alarm(1);
}

void M1Monitor::onChildExited(pid_t pid, int) {
    if (!running_ || pid != child_pid_) return;
    emit logMessage(QString("[M1] proc_reader (PID %1) died — reaped cleanly, restarting...").arg(pid));
    if (pipe_to_child_[1] >= 0) { ::close(pipe_to_child_[1]); pipe_to_child_[1] = -1; }
    if (pipe_from_child_[0] >= 0) { ::close(pipe_from_child_[0]); pipe_from_child_[0] = -1; }
    child_pid_ = -1;
    spawnProcReader();
}

void M1Monitor::setCpuLimit(double limitPct) { cpu_limit_ = limitPct; }
void M1Monitor::setAutoFreeze(bool enabled) { auto_freeze_ = enabled; }
void M1Monitor::setFrozenState(bool frozen) {
    frozen_state_ = frozen;
    emit frozenStatusChanged(frozen);
}

void* M1Monitor::statsReaderEntry(void* arg) {
    static_cast<M1Monitor*>(arg)->statsReaderLoop();
    return nullptr;
}

void* M1Monitor::alertCheckerEntry(void* arg) {
    static_cast<M1Monitor*>(arg)->alertCheckerLoop();
    return nullptr;
}

void* M1Monitor::fifo3ReaderEntry(void* arg) {
    static_cast<M1Monitor*>(arg)->fifo3ReaderLoop();
    return nullptr;
}

void M1Monitor::statsReaderLoop() {
    std::string acc;
    char buf[1024];
    SystemStats current;

    while (running_) {
        int fd = pipe_from_child_[0];
        if (fd < 0) { usleep(100000); continue; }

        ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            // EOF detected (e.g. kill -9 on proc_reader): reap without zombie & restart
            if (running_ && child_pid_ > 0) {
                int st = 0;
                pid_t reaped = waitpid(child_pid_, &st, WNOHANG);
                if (reaped > 0) onChildExited(reaped, st);
            }
            usleep(100000);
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

            if (parts[0] == "SYS" && parts.size() >= 4) {
                current = SystemStats();
                current.total_cpu_pct = std::stod(parts[1]);
                current.ram_used_mb = std::stod(parts[2]);
                current.ram_total_mb = std::stod(parts[3]);
            } else if (parts[0] == "PROC" && parts.size() >= 6) {
                ProcessInfo pi;
                pi.pid = std::stoi(parts[1]);
                pi.name = parts[2];
                pi.cpu_pct = std::stod(parts[3]);
                pi.mem_mb = std::stod(parts[4]);
                pi.state = parts[5];
                current.processes.push_back(pi);
            } else if (parts[0] == "END") {
                pthread_mutex_lock(&stats_mutex_);
                for (auto& pr : current.processes) {
                    auto it = m3_status_map_.find(pr.pid);
                    if (it != m3_status_map_.end()) pr.m3_status = it->second;
                    if (sampled_trace_.size() < 200)
                        sampled_trace_.push_back(static_cast<int>(pr.mem_mb) % 16 + 1);
                }
                shared_stats_ = current;
                pthread_mutex_unlock(&stats_mutex_);
                sem_post(&stats_sem_);
            }
        }
    }
}

void M1Monitor::alertCheckerLoop() {
    while (running_) {
        sem_wait(&stats_sem_);
        if (!running_) break;

        pthread_mutex_lock(&stats_mutex_);
        SystemStats snap = shared_stats_;
        pthread_mutex_unlock(&stats_mutex_);

        double limit = cpu_limit_.load();
        int warn = (snap.total_cpu_pct > limit) ? 1 : 0;

        int err = 0;
        int top_pid = snap.processes.empty() ? 0 : snap.processes[0].pid;
        std::string statMsg = "STAT|" + std::to_string(top_pid) + "|" +
                              std::to_string(snap.total_cpu_pct) + "|" +
                              std::to_string(snap.ram_used_mb) + "|" + std::to_string(warn);
        writeFifoLine(fifo1_wr_fd_, statMsg, err);

        if (warn && auto_freeze_.load()) {
            std::string ovMsg = "OVERLOAD|" + std::to_string(snap.total_cpu_pct) + "|" + std::to_string(limit);
            writeFifoLine(fifo1_wr_fd_, ovMsg, err);
            emit overloadDetected(snap.total_cpu_pct, limit);
        }

        emit statsUpdated(snap);
    }
}

void M1Monitor::fifo3ReaderLoop() {
    std::string acc;
    char buf[512];
    while (running_) {
        if (fifo3_rd_fd_ < 0) { usleep(100000); continue; }
        ssize_t n = ::read(fifo3_rd_fd_, buf, sizeof(buf) - 1);
        if (n <= 0) { usleep(80000); continue; }
        buf[n] = '\0';
        acc.append(buf, static_cast<size_t>(n));
        size_t pos;
        while ((pos = acc.find('\n')) != std::string::npos) {
            std::string line = acc.substr(0, pos);
            acc.erase(0, pos + 1);
            auto parts = splitPipe(line);
            if (parts.size() >= 3 && parts[0] == "STATUS") {
                int pid = std::stoi(parts[1]);
                std::string act = parts[2];
                pthread_mutex_lock(&stats_mutex_);
                m3_status_map_[pid] = act;
                pthread_mutex_unlock(&stats_mutex_);
                if (act == "FROZEN") setFrozenState(true);
                else if (act == "UNFROZEN") setFrozenState(false);
                emit logMessage(QString("[M1 <- FIFO3] PID/PGID %1: %2").arg(pid).arg(QString::fromStdString(act)));
            }
        }
    }
}

int M1Monitor::simulateFIFO(const std::vector<int>& trace, int frames) {
    std::queue<int> q;
    std::unordered_set<int> in_mem;
    int faults = 0;
    for (int page : trace) {
        if (in_mem.find(page) == in_mem.end()) {
            faults++;
            if (static_cast<int>(q.size()) == frames) {
                int victim = q.front();
                q.pop();
                in_mem.erase(victim);
            }
            q.push(page);
            in_mem.insert(page);
        }
    }
    return faults;
}

int M1Monitor::simulateLRU(const std::vector<int>& trace, int frames) {
    std::list<int> lru;
    std::unordered_map<int, std::list<int>::iterator> pos;
    int faults = 0;
    for (int page : trace) {
        auto it = pos.find(page);
        if (it == pos.end()) {
            faults++;
            if (static_cast<int>(lru.size()) == frames) {
                int victim = lru.back();
                lru.pop_back();
                pos.erase(victim);
            }
            lru.push_front(page);
            pos[page] = lru.begin();
        } else {
            lru.splice(lru.begin(), lru, it->second);
        }
    }
    return faults;
}

void M1Monitor::runPageReplacementExperiment() {
    pthread_mutex_lock(&stats_mutex_);
    std::vector<int> trace = sampled_trace_;
    pthread_mutex_unlock(&stats_mutex_);

    QVector<QPointF> fifoPts, lruPts;
    for (int f = 2; f <= 12; ++f) {
        fifoPts.append(QPointF(f, simulateFIFO(trace, f)));
        lruPts.append(QPointF(f, simulateLRU(trace, f)));
    }
    emit experimentCompleted(fifoPts, lruPts);
    
}
