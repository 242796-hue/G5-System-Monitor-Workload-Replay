#include "m2_replay.h"
#include "signal_bus.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <fstream>
#include <algorithm>
#include <numeric>

static constexpr unsigned int MAX_REPLAY_SLOTS = 32;

M2Replay::M2Replay(QObject* parent) : QObject(parent) {
    pthread_mutex_init(&queue_mutex_, nullptr);
    sem_init(&sem_free_slots_, 0, MAX_REPLAY_SLOTS);
    sem_init(&sem_filled_slots_, 0, 0);

    // Seed sample workload so Replay works immediately even before recording
    recorded_trace_ = {
        {1, 800, 30, 4096},
        {2, 600, 25, 2048},
        {3, 1000, 40, 8192},
        {4, 700, 35, 4096}
    };
}

M2Replay::~M2Replay() {
    stop();
    pthread_mutex_destroy(&queue_mutex_);
    sem_destroy(&sem_free_slots_);
    sem_destroy(&sem_filled_slots_);
}

bool M2Replay::start() {
    ensureFifoExists(FIFO_M1_M2);
    ensureFifoExists(FIFO_M2_M3);
    QDir().mkpath("traces");

    fifo1_rd_fd_ = ::open(FIFO_M1_M2, O_RDWR | O_NONBLOCK);
    // Open FIFO2 WRONLY|NONBLOCK when M3 is listening; fallback RDWR if M3 not ready yet
    fifo2_wr_fd_ = ::open(FIFO_M2_M3, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fifo2_wr_fd_ < 0 && errno == ENXIO) {
        fifo2_wr_fd_ = ::open(FIFO_M2_M3, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    }

    running_ = true;

    // M4 Requirement: Both threads MUST use 2 MB stack via pthread_attr_setstacksize
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 2 * 1024 * 1024);

    pthread_create(&recorder_tid_, &attr, &M2Replay::traceRecorderEntry, this);
    pthread_create(&replayer_tid_, &attr, &M2Replay::replayRunnerEntry, this);
    pthread_attr_destroy(&attr);

    return true;
}

void M2Replay::stop() {
    if (!running_.exchange(false)) return;

    saveTraceToFile();

    // Wake any blocked threads
    for (int i = 0; i < 4; ++i) {
        sem_post(&sem_filled_slots_);
        sem_post(&sem_free_slots_);
    }

    pthread_mutex_lock(&queue_mutex_);
    for (pid_t p : active_jobs_) {
        if (p > 0) kill(p, SIGKILL);
    }
    pthread_mutex_unlock(&queue_mutex_);

    if (fifo1_rd_fd_ >= 0) { ::close(fifo1_rd_fd_); fifo1_rd_fd_ = -1; }
    if (fifo2_wr_fd_ >= 0) { ::close(fifo2_wr_fd_); fifo2_wr_fd_ = -1; }

    pthread_join(recorder_tid_, nullptr);
    pthread_join(replayer_tid_, nullptr);
    ::unlink(FIFO_M2_M3);
}

void M2Replay::toggleRecording() {
    bool now = !recording_.load();
    recording_ = now;
    emit recordingStateChanged(now);
    emit replayStatus(now ? "[M2] Recording ON (SIGUSR1/Button)" : "[M2] Recording OFF — saving trace");
    if (!now) saveTraceToFile();
}

void M2Replay::onSigUsr1() {
    toggleRecording();
}

bool M2Replay::writeFifo2Safe(const std::string& msg) {
    int err = 0;
    if (!writeFifoLine(fifo2_wr_fd_, msg, err)) {
        if (err == EPIPE || err == ENXIO || err == EBADF) {
            static bool warned = false;
            if (!warned) {
                warned = true;
                emit brokenPipeWarning("Broken pipe on /tmp/g5_m2_m3.fifo (reader closed) — handled safely without crash!");
            }
        }
        return false;
    }
    return true;
}

void M2Replay::triggerReplay(int numJobsOverride) {
    pthread_mutex_lock(&queue_mutex_);
    std::vector<TraceJob> jobs = recorded_trace_;
    pthread_mutex_unlock(&queue_mutex_);

    if (numJobsOverride > 0) {
        jobs.clear();
        for (int i = 1; i <= numJobsOverride; ++i) {
            jobs.push_back({i, 1200 + (i % 4) * 300, 30, 4096});
        }
    }
    if (jobs.empty()) return;

    replay_pgid_ = -1; // Fresh process group for this replay batch
    for (const auto& j : jobs) {
        sem_wait(&sem_free_slots_);
        pthread_mutex_lock(&queue_mutex_);
        replay_queue_.push(j);
        pthread_mutex_unlock(&queue_mutex_);
        sem_post(&sem_filled_slots_);
    }
    emit replayStatus(QString("[M2] Queued %1 workload jobs for replay").arg(jobs.size()));
}

void M2Replay::saveTraceToFile(const QString& path) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    std::ofstream out(path.toStdString());
    if (!out) return;
    pthread_mutex_lock(&queue_mutex_);
    for (const auto& j : recorded_trace_) {
        out << j.job_id << "|" << j.burst_ms << "|" << j.cpu_need << "|" << j.mem_kb << "\n";
    }
    pthread_mutex_unlock(&queue_mutex_);
}

bool M2Replay::loadTraceFromFile(const QString& path) {
    std::ifstream in(path.toStdString());
    if (!in) return false;
    std::vector<TraceJob> loaded;
    std::string line;
    while (std::getline(in, line)) {
        auto parts = splitPipe(line);
        if (parts.size() >= 4) {
            loaded.push_back({std::stoi(parts[0]), std::stoi(parts[1]), std::stoi(parts[2]), std::stoi(parts[3])});
        }
    }
    if (!loaded.empty()) {
        pthread_mutex_lock(&queue_mutex_);
        recorded_trace_ = loaded;
        pthread_mutex_unlock(&queue_mutex_);
        emit traceUpdated(static_cast<int>(loaded.size()), QString("Loaded %1 jobs from file").arg(loaded.size()));
    }
    return !loaded.empty();
}

void M2Replay::onChildExited(pid_t pid, int) {
    pthread_mutex_lock(&queue_mutex_);
    active_jobs_.erase(std::remove(active_jobs_.begin(), active_jobs_.end(), pid), active_jobs_.end());
    pthread_mutex_unlock(&queue_mutex_);

    pid_t pg = replay_pgid_.load();
    writeFifo2Safe("JOB_DONE|" + std::to_string(pid) + "|" + std::to_string(pg));
}

void* M2Replay::traceRecorderEntry(void* arg) {
    static_cast<M2Replay*>(arg)->traceRecorderLoop();
    return nullptr;
}

void* M2Replay::replayRunnerEntry(void* arg) {
    static_cast<M2Replay*>(arg)->replayRunnerLoop();
    return nullptr;
}

void M2Replay::traceRecorderLoop() {
    std::string acc;
    char buf[512];
    int next_id = 100;

    while (running_) {
        if (fifo1_rd_fd_ < 0) { usleep(100000); continue; }
        ssize_t n = ::read(fifo1_rd_fd_, buf, sizeof(buf) - 1);
        if (n <= 0) { usleep(100000); continue; }
        buf[n] = '\0';
        acc.append(buf, static_cast<size_t>(n));

        size_t pos;
        while ((pos = acc.find('\n')) != std::string::npos) {
            std::string line = acc.substr(0, pos);
            acc.erase(0, pos + 1);
            auto parts = splitPipe(line);
            if (parts.empty()) continue;

            if (parts[0] == "STAT" && parts.size() >= 5 && recording_.load()) {
                double cpu = std::stod(parts[2]);
                double ram = std::stod(parts[3]);
                TraceJob j;
                j.job_id = next_id++;
                j.burst_ms = std::max(250, std::min(1800, static_cast<int>(cpu * 15 + 300)));
                j.cpu_need = std::max(10, static_cast<int>(cpu));
                j.mem_kb = std::max(1024, static_cast<int>(ram) % 16384);

                pthread_mutex_lock(&queue_mutex_);
                recorded_trace_.push_back(j);
                int cnt = static_cast<int>(recorded_trace_.size());
                pthread_mutex_unlock(&queue_mutex_);

                emit traceUpdated(cnt, QString("Job #%1 | burst=%2ms | cpu=%3% | mem=%4KB")
                                  .arg(j.job_id).arg(j.burst_ms).arg(j.cpu_need).arg(j.mem_kb));
            } else if (parts[0] == "OVERLOAD" && parts.size() >= 3) {
                pid_t pg = replay_pgid_.load();
                if (pg > 0) {
                    writeFifo2Safe("FREEZE_REQ|" + std::to_string(pg) + "|" + parts[1]);
                }
            }
        }
    }
}

void M2Replay::replayRunnerLoop() {
    while (running_) {
        sem_wait(&sem_filled_slots_);
        if (!running_) break;

        std::vector<TraceJob> batch;
        pthread_mutex_lock(&queue_mutex_);
        if (!replay_queue_.empty()) {
            batch.push_back(replay_queue_.front());
            replay_queue_.pop();
        }
        while (!replay_queue_.empty()) {
            if (sem_trywait(&sem_filled_slots_) == 0) {
                batch.push_back(replay_queue_.front());
                replay_queue_.pop();
            } else {
                break;
            }
        }
        pthread_mutex_unlock(&queue_mutex_);

        if (batch.empty()) continue;

        struct LaunchedJob { pid_t pid; int read_fd; };
        std::vector<LaunchedJob> launched;

        for (const auto& job : batch) {
            sem_post(&sem_free_slots_);
            int timing_pipe[2];
            if (pipe(timing_pipe) != 0) continue;

            pid_t current_group = replay_pgid_.load();
            pid_t pid = fork();
            if (pid < 0) {
                close(timing_pipe[0]); close(timing_pipe[1]);
                continue;
            }

            if (pid == 0) {
                setpgid(0, (current_group > 0) ? current_group : 0);
                dup2(timing_pipe[1], STDOUT_FILENO);
                close(timing_pipe[0]); close(timing_pipe[1]);

                std::string exe = (QCoreApplication::applicationDirPath() + "/workload_job").toStdString();
                std::string s_id = std::to_string(job.job_id);
                std::string s_burst = std::to_string(job.burst_ms);
                std::string s_mem = std::to_string(job.mem_kb);
                char* argv[] = {
                    const_cast<char*>(exe.c_str()),
                    const_cast<char*>(s_id.c_str()),
                    const_cast<char*>(s_burst.c_str()),
                    const_cast<char*>(s_mem.c_str()),
                    nullptr
                };
                execv(exe.c_str(), argv);
                _exit(127);
            }

            if (current_group <= 0) {
                setpgid(pid, pid);
                replay_pgid_ = pid;
                current_group = pid;
                emit pgidUpdated(current_group);
            } else {
                setpgid(pid, current_group);
            }

            close(timing_pipe[1]);
            SignalBus::registerChild(pid, ChildOwner::M2_WORKLOAD_JOB);

            pthread_mutex_lock(&queue_mutex_);
            active_jobs_.push_back(pid);
            pthread_mutex_unlock(&queue_mutex_);

            std::string msg = "JOB|" + std::to_string(pid) + "|" + std::to_string(current_group) + "|" +
                              std::to_string(job.cpu_need) + "|" + std::to_string(job.mem_kb) + "|" +
                              std::to_string(job.burst_ms);
            writeFifo2Safe(msg);
            launched.push_back({pid, timing_pipe[0]});
        }

        // Read timing outputs after launching the batch concurrently
        for (const auto& lj : launched) {
            char buf[128];
            ssize_t rn = ::read(lj.read_fd, buf, sizeof(buf) - 1);
            if (rn > 0) {
                buf[rn] = '\0';
                emit replayStatus(QString("[M2] Job PID %1 (PGID %2): %3")
                                  .arg(lj.pid).arg(replay_pgid_.load()).arg(QString(buf).trimmed()));
            }
            close(lj.read_fd);
        }
    }
}

double M2Replay::simulateSJF(std::vector<int> bursts_ms) {
    if (bursts_ms.empty()) return 0.0;
    std::sort(bursts_ms.begin(), bursts_ms.end());
    double total_wait = 0.0, elapsed = 0.0;
    for (int b : bursts_ms) {
        total_wait += elapsed;
        elapsed += b;
    }
    return total_wait / bursts_ms.size();
}

double M2Replay::simulateRoundRobin(std::vector<int> bursts_ms, int quantum_ms) {
    if (bursts_ms.empty() || quantum_ms <= 0) return 0.0;
    int n = static_cast<int>(bursts_ms.size());
    std::vector<int> rem = bursts_ms;
    std::vector<int> finish(n, 0);
    std::queue<int> q;
    for (int i = 0; i < n; ++i) q.push(i);
    int t = 0;
    while (!q.empty()) {
        int idx = q.front();
        q.pop();
        int run = std::min(quantum_ms, rem[idx]);
        t += run;
        rem[idx] -= run;
        if (rem[idx] > 0) q.push(idx);
        else finish[idx] = t;
    }
    double total_wait = 0.0;
    for (int i = 0; i < n; ++i) total_wait += (finish[i] - bursts_ms[i]);
    return total_wait / n;
}

void M2Replay::runSchedulingExperiment() {
    pthread_mutex_lock(&queue_mutex_);
    std::vector<int> base;
    for (const auto& j : recorded_trace_) base.push_back(j.burst_ms);
    pthread_mutex_unlock(&queue_mutex_);
    if (base.empty()) base = {200, 500, 150, 900, 350};

    QVector<QPointF> sjfPts, rrPts;
    for (int n = 5; n <= 30; n += 5) {
        std::vector<int> sample;
        for (int i = 0; i < n; ++i) sample.push_back(base[i % base.size()]);
        sjfPts.append(QPointF(n, simulateSJF(sample)));
        rrPts.append(QPointF(n, simulateRoundRobin(sample, 100)));
    }
    emit experimentCompleted(sjfPts, rrPts);
}
