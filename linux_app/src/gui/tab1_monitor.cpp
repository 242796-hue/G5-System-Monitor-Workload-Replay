#include "tab1_monitor.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>

Tab1Monitor::Tab1Monitor(M1Monitor* backend, QWidget* parent)
    : QWidget(parent), backend_(backend) {
    auto* root = new QVBoxLayout(this);

    auto* barsRow = new QHBoxLayout();
    cpuBar_ = new QProgressBar();
    cpuBar_->setRange(0, 100);
    cpuBar_->setFormat("CPU: %p%");
    ramBar_ = new QProgressBar();
    ramBar_->setRange(0, 100);
    ramBar_->setFormat("RAM: %p%");
    statusLabel_ = new QLabel("Status: Normal");
    statusLabel_->setStyleSheet("font-weight:bold; color:#15803D; padding:4px 8px;");
    barsRow->addWidget(new QLabel("Live CPU:"));
    barsRow->addWidget(cpuBar_, 1);
    barsRow->addWidget(new QLabel("Live RAM:"));
    barsRow->addWidget(ramBar_, 1);
    barsRow->addWidget(statusLabel_);
    root->addLayout(barsRow);

    procTable_ = new QTableWidget(0, 6);
    procTable_->setHorizontalHeaderLabels({"PID", "Name", "CPU %", "RAM (MB)", "State", "M3 Status"});
    procTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    root->addWidget(procTable_, 2);

    auto* expRow = new QHBoxLayout();
    expBtn_ = new QPushButton("Run FIFO vs LRU Experiment (2-12 Frames)");
    expRow->addWidget(expBtn_);
    expRow->addStretch();
    root->addLayout(expRow);

    chart_ = new SimpleChart();
    chart_->setLabels("Page Replacement: FIFO vs LRU", "Number of Frames (2-12)", "Total Page Faults");
    root->addWidget(chart_, 2);

    logBox_ = new QPlainTextEdit();
    logBox_->setReadOnly(true);
    logBox_->setMaximumHeight(80);
    root->addWidget(logBox_);

    connect(expBtn_, &QPushButton::clicked, backend_, &M1Monitor::runPageReplacementExperiment);
    connect(backend_, &M1Monitor::statsUpdated, this, &Tab1Monitor::onStatsUpdated);
    connect(backend_, &M1Monitor::frozenStatusChanged, this, &Tab1Monitor::onFrozenChanged);
    connect(backend_, &M1Monitor::experimentCompleted, this, &Tab1Monitor::onExperimentDone);
    connect(backend_, &M1Monitor::logMessage, logBox_, &QPlainTextEdit::appendPlainText);
}

void Tab1Monitor::onStatsUpdated(const SystemStats& stats) {
    cpuBar_->setValue(static_cast<int>(stats.total_cpu_pct));
    int ramPct = (stats.ram_total_mb > 0) ? static_cast<int>(100.0 * stats.ram_used_mb / stats.ram_total_mb) : 0;
    ramBar_->setValue(ramPct);
    ramBar_->setFormat(QString("RAM: %1 / %2 MB (%3%)")
                       .arg(stats.ram_used_mb, 0, 'f', 0)
                       .arg(stats.ram_total_mb, 0, 'f', 0)
                       .arg(ramPct));

    procTable_->setRowCount(static_cast<int>(stats.processes.size()));
    for (int i = 0; i < static_cast<int>(stats.processes.size()); ++i) {
        const auto& pr = stats.processes[i];
        procTable_->setItem(i, 0, new QTableWidgetItem(QString::number(pr.pid)));
        procTable_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(pr.name)));
        procTable_->setItem(i, 2, new QTableWidgetItem(QString::number(pr.cpu_pct, 'f', 1)));
        procTable_->setItem(i, 3, new QTableWidgetItem(QString::number(pr.mem_mb, 'f', 1)));
        procTable_->setItem(i, 4, new QTableWidgetItem(QString::fromStdString(pr.state)));
        procTable_->setItem(i, 5, new QTableWidgetItem(QString::fromStdString(pr.m3_status)));
    }
}

void Tab1Monitor::onFrozenChanged(bool frozen) {
    if (frozen) {
        statusLabel_->setText("Status: Frozen");
        statusLabel_->setStyleSheet("font-weight:bold; color:#DC2626; background:#FEE2E2; padding:4px 8px;");
    } else {
        statusLabel_->setText("Status: Normal");
        statusLabel_->setStyleSheet("font-weight:bold; color:#15803D; padding:4px 8px;");
    }
}

void Tab1Monitor::onExperimentDone(const QVector<QPointF>& fifoPts, const QVector<QPointF>& lruPts) {
    chart_->setSeries("FIFO Faults", fifoPts, "LRU Faults", lruPts);
}
