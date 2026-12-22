#ifndef M2_REPLAY_H
#define M2_REPLAY_H

#include <QObject>
#include <QVector>
#include <QPointF>
#include <QString>
#include <vector>
#include <queue>
#include <atomic>
#include <pthread.h>
#include <semaphore.h>
#include "ipc_protocol.h"

class M2Replay : public QObject {
    Q_OBJECT
public:
    explicit M2Replay(QObject* parent = nullptr);
    ~M2Replay() override;

    bool start();
    void stop();

    void toggleRecording();
    void onSigUsr1();
    void triggerReplay(int numJobsOverride = -1);
    void saveTraceToFile(const QString& path = "traces/recorded_trace.txt");
    bool loadTraceFromFile(const QString& path = "traces/recorded_trace.txt");
    void onChildExited(pid_t pid, int status);

    pid_t currentPgid() const { return replay_pgid_.load(); }

    // M6 Algorithms: SJF vs Round Robin
    static double simulateSJF(std::vector<int> bursts_ms);
    static double simulateRoundRobin(std::vector<int> bursts_ms, int quantum_ms);
    void runSchedulingExperiment();

signals:
    void recordingStateChanged(bool recording);
    void traceUpdated(int count, const QString& lastEntry);
    void replayStatus(const QString& msg);
    void pgidUpdated(pid_t pgid);
    void brokenPipeWarning(const QString& msg);
    void experimentCompleted(const QVector<QPointF>& sjfPts, const QVector<QPointF>& rrPts);

private:
    static void* traceRecorderEntry(void* arg);
    static void* replayRunnerEntry(void* arg);
    void traceRecorderLoop();
    void replayRunnerLoop();
    bool writeFifo2Safe(const std::string& msg);

    std::atomic<bool> running_{false};
    std::atomic<bool> recording_{false};
    std::atomic<pid_t> replay_pgid_{-1};

    int fifo1_rd_fd_ = -1;
    int fifo2_wr_fd_ = -1;

    pthread_t recorder_tid_{};
    pthread_t replayer_tid_{};

    // M5 Sync: Mutex locks trace/replay queue; Semaphores count free/filled slots
    pthread_mutex_t queue_mutex_{};
    sem_t sem_free_slots_{};
    sem_t sem_filled_slots_{};

    std::vector<TraceJob> recorded_trace_;
    std::queue<TraceJob> replay_queue_;
    std::vector<pid_t> active_jobs_;
};


#endif // M2_REPLAY_H

