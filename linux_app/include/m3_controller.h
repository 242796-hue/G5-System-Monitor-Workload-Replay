
#ifndef M3_CONTROLLER_H
#define M3_CONTROLLER_H

#include <QObject>
#include <QVector>
#include <QPointF>
#include <QString>
#include <vector>
#include <map>
#include <queue>
#include <atomic>
#include <pthread.h>
#include <semaphore.h>
#include "ipc_protocol.h"

struct ManagedResource {
    int pid = 0;
    int pgid = 0;
    int alloc[3] = {0, 0, 0};
    int max_need[3] = {4, 4, 4};
    int request[3] = {0, 0, 0};
};

struct ControlCmd {
    std::string action; // renice, stop, resume, kill
    int pid = 0;
    int value = 0;
};

class M3Controller : public QObject {
    Q_OBJECT

public:
    explicit M3Controller(QObject* parent = nullptr);
    ~M3Controller() override;

    bool start();
    void stop();
    void onChildExited(pid_t pid, int status);

    void enqueueControlCommand(const std::string& action, int pid, int value = 0);
    bool submitResourceRequest(int pid, int r0, int r1, int r2, QString& outMsg);

    // Group Extra Feature: Freeze / Resume entire process group via killpg()
    void freezeGroup(pid_t pgid);
    void resumeGroup(pid_t pgid);
    void closeFifo2ReaderForTest();

    // M6 Algorithms: Banker's Algorithm & Wait-For Graph Detection
    static bool isBankerSafe(
        const std::vector<int>& avail,
        const std::vector<std::vector<int>>& alloc,
        const std::vector<std::vector<int>>& need
    );

    static bool detectWFGCycle(
        const std::vector<std::vector<int>>& adj,
        std::vector<int>& cycleNodes
    );

    void runDeadlockExperiment();

signals:
    void commandFeedback(const QString& msg, bool isError);
    void resourceTableUpdated(const QList<QStringList>& rows);
    void groupFrozenChanged(bool frozen);
    void experimentCompleted(
        const QVector<QPointF>& bankerPts,
        const QVector<QPointF>& wfgPts
    );

private:
    static void* commandWorkerEntry(void* arg);
    static void* watchdogEntry(void* arg);

    void commandWorkerLoop();
    void watchdogLoop();
    void emitResourceSnapshot();

    std::atomic<bool> running_{false};

    int fifo2_rd_fd_ = -1;
    int fifo3_wr_fd_ = -1;

    pthread_t worker_tid_{};
    pthread_t watchdog_tid_{};

    // M5 Sync: Mutex and Semaphores
    pthread_mutex_t table_mutex_{};
    sem_t sem_cmd_slots_{};
    sem_t sem_cmd_ready_{};

    std::queue<ControlCmd> cmd_queue_;
    std::map<int, ManagedResource> active_table_;

    int available_[3] = {10, 10, 10};
    pid_t last_pgid_ = -1;
};

#endif // M3_CONTROLLER_H
