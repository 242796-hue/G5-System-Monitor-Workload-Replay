#ifndef M1_MONITOR_H
#define M1_MONITOR_H

#include <QObject>
#include <QVector>
#include <QPointF>
#include <map>
#include <atomic>
#include <pthread.h>
#include <semaphore.h>
#include "ipc_protocol.h"

class M1Monitor : public QObject {
    Q_OBJECT
public:
    explicit M1Monitor(QObject* parent = nullptr);
    ~M1Monitor() override;

    bool start();
    void stop();
    void onSigAlrm();
    void onChildExited(pid_t pid, int status);

    void setCpuLimit(double limitPct);
    void setAutoFreeze(bool enabled);
    void setFrozenState(bool frozen);

    // M6 Algorithms: FIFO vs LRU Page Replacement
    static int simulateFIFO(const std::vector<int>& trace, int frames);
    static int simulateLRU(const std::vector<int>& trace, int frames);
    void runPageReplacementExperiment();

signals:
    void statsUpdated(const SystemStats& stats);
    void logMessage(const QString& msg);
    void overloadDetected(double cpuPct, double limitPct);
    void frozenStatusChanged(bool frozen);
    void experimentCompleted(const QVector<QPointF>& fifoPts, const QVector<QPointF>& lruPts);

private:
    bool spawnProcReader();
    static void* statsReaderEntry(void* arg);
    static void* alertCheckerEntry(void* arg);
    static void* fifo3ReaderEntry(void* arg);

    void statsReaderLoop();
    void alertCheckerLoop();
    void fifo3ReaderLoop();

    std::atomic<bool> running_{false};
    std::atomic<double> cpu_limit_{75.0};
    std::atomic<bool> auto_freeze_{true};
    std::atomic<bool> frozen_state_{false};

    pid_t child_pid_ = -1;
    int pipe_to_child_[2] = {-1, -1};
    int pipe_from_child_[2] = {-1, -1};
    int fifo1_wr_fd_ = -1;
    int fifo3_rd_fd_ = -1;

    pthread_t reader_tid_{};
    pthread_t alert_tid_{};
    pthread_t fifo3_tid_{};

    pthread_mutex_t stats_mutex_{};
    sem_t stats_sem_{};
    SystemStats shared_stats_;
    std::map<int, std::string> m3_status_map_;
    std::vector<int> sampled_trace_;
};


#endif // M1_MONITOR_H
