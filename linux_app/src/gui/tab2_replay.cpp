#include "tab2_replay.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QMessageBox>

Tab2Replay::Tab2Replay(M2Replay* backend, QWidget* parent)
    : QWidget(parent), backend_(backend) {
    auto* root = new QVBoxLayout(this);

    auto* btnRow = new QHBoxLayout();
    recBtn_ = new QPushButton("Start Recording (SIGUSR1)");
    replayBtn_ = new QPushButton("Replay Workload");
    saveBtn_ = new QPushButton("Save Trace");
    loadBtn_ = new QPushButton("Load Trace");
    expBtn_ = new QPushButton("Run SJF vs RR Experiment");
    pgidLabel_ = new QLabel("Replay PGID: -");
    btnRow->addWidget(recBtn_);
    btnRow->addWidget(replayBtn_);
    btnRow->addWidget(saveBtn_);
    btnRow->addWidget(loadBtn_);
    btnRow->addWidget(expBtn_);
    btnRow->addWidget(pgidLabel_);
    btnRow->addStretch();
    root->addLayout(btnRow);

    warnLabel_ = new QLabel("FIFO 2 Status: Ready");
    warnLabel_->setStyleSheet("padding:4px; color:#1E293B; background:#F1F5F9;");
    root->addWidget(warnLabel_);

    traceList_ = new QListWidget();
    traceList_->addItem("Default seed trace ready (4 jobs). Toggle Record or click Replay.");
    root->addWidget(traceList_, 2);

    chart_ = new SimpleChart();
    chart_->setLabels("CPU Scheduling: SJF vs Round Robin (q=100ms)", "Number of Jobs", "Avg Waiting Time (ms)");
    root->addWidget(chart_, 2);

    connect(recBtn_, &QPushButton::clicked, backend_, &M2Replay::toggleRecording);
    connect(replayBtn_, &QPushButton::clicked, [this]() { backend_->triggerReplay(); });
    connect(saveBtn_, &QPushButton::clicked, [this]() { backend_->saveTraceToFile(); });
    connect(loadBtn_, &QPushButton::clicked, [this]() { backend_->loadTraceFromFile(); });
    connect(expBtn_, &QPushButton::clicked, backend_, &M2Replay::runSchedulingExperiment);

    connect(backend_, &M2Replay::recordingStateChanged, this, [this](bool rec) {
        recBtn_->setText(rec ? "Stop Recording (ON)" : "Start Recording (SIGUSR1)");
        recBtn_->setStyleSheet(rec ? "background:#FEE2E2; color:#B91C1C; font-weight:bold;" : "");
    });
    connect(backend_, &M2Replay::traceUpdated, this, [this](int, const QString& entry) {
        traceList_->addItem(entry);
        traceList_->scrollToBottom();
    });
    connect(backend_, &M2Replay::replayStatus, this, [this](const QString& msg) {
        traceList_->addItem(msg);
        traceList_->scrollToBottom();
    });
    connect(backend_, &M2Replay::pgidUpdated, this, [this](pid_t pgid) {
        pgidLabel_->setText(QString("Replay PGID: %1").arg(pgid));
    });
    connect(backend_, &M2Replay::brokenPipeWarning, this, [this](const QString& msg) {
        warnLabel_->setText("WARNING: " + msg);
        warnLabel_->setStyleSheet("padding:4px; color:#B91C1C; background:#FEE2E2; font-weight:bold;");
        QMessageBox::warning(this, "Broken Pipe Handled", msg);
    });
    connect(backend_, &M2Replay::experimentCompleted, this, [this](const QVector<QPointF>& s1, const QVector<QPointF>& s2) {
        chart_->setSeries("SJF Avg Wait", s1, "Round Robin Avg Wait", s2);
    });
}
