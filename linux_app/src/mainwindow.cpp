
#include "mainwindow.h"

#include "gui/tab1_monitor.h"
#include "gui/tab2_replay.h"
#include "gui/tab3_controller.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialog>
#include <QWidget>

#include <algorithm>

MainWindow::MainWindow(M1Monitor* m1,
                       M2Replay* m2,
                       M3Controller* m3,
                       QWidget* parent)
    : QMainWindow(parent), m1_(m1), m2_(m2), m3_(m3)
{
    setWindowTitle("Project G5 - System Monitor & Workload Replay");
    resize(1080, 760);

    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);

    // Shared Top Bar
    auto* topBar = new QHBoxLayout();

    cpuSlider_ = new QSlider(Qt::Horizontal);
    cpuSlider_->setRange(10, 100);
    cpuSlider_->setValue(75);

    sliderValLabel_ = new QLabel("CPU Limit: 75%");

    autoFreezeChk_ = new QCheckBox("Auto-Freeze");
    autoFreezeChk_->setChecked(true);

    auto* freezeBtn = new QPushButton("Freeze Group");
    auto* resumeBtn = new QPushButton("Resume Group");
    auto* grpExpBtn = new QPushButton("Group Experiment Graph");
    auto* closeFifoBtn = new QPushButton("Test: Close FIFO2 Reader");

    groupBadge_ = new QLabel("Group: Active");
    groupBadge_->setStyleSheet(
        "font-weight:bold; color:#15803D; padding:4px 8px;"
    );

    topBar->addWidget(sliderValLabel_);
    topBar->addWidget(cpuSlider_);
    topBar->addWidget(autoFreezeChk_);
    topBar->addWidget(freezeBtn);
    topBar->addWidget(resumeBtn);
    topBar->addWidget(grpExpBtn);
    topBar->addWidget(closeFifoBtn);
    topBar->addWidget(groupBadge_);

    root->addLayout(topBar);

    // Three application tabs
    auto* tabs = new QTabWidget();

    tabs->addTab(
        new Tab1Monitor(m1_),
        "Tab 1: Live Monitor (Hafsa)"
    );

    tabs->addTab(
        new Tab2Replay(m2_),
        "Tab 2: Recorder & Replay (Ayesha)"
    );

    tabs->addTab(
        new Tab3Controller(m3_),
        "Tab 3: Process Controller (Wayez)"
    );

    root->addWidget(tabs, 1);

    setCentralWidget(central);

    // CPU limit slider
    connect(cpuSlider_, &QSlider::valueChanged,
            this, [this](int val) {
        sliderValLabel_->setText(
            QString("CPU Limit: %1%").arg(val)
        );
        m1_->setCpuLimit(val);
    });

    // Auto-Freeze
    connect(autoFreezeChk_, &QCheckBox::toggled,
            m1_, &M1Monitor::setAutoFreeze);

    // Freeze process group
    connect(freezeBtn, &QPushButton::clicked,
            this, [this]() {
        m3_->freezeGroup(m2_->currentPgid());
    });

    // Resume process group
    connect(resumeBtn, &QPushButton::clicked,
            this, [this]() {
        m3_->resumeGroup(m2_->currentPgid());
    });

    // FIFO2 reader test
    connect(closeFifoBtn, &QPushButton::clicked,
            m3_, &M3Controller::closeFifo2ReaderForTest);

    // Group experiment graph
    connect(grpExpBtn, &QPushButton::clicked,
            this, &MainWindow::runGroupExperiment);

    // Group frozen status
    connect(m3_, &M3Controller::groupFrozenChanged,
            this, [this](bool frozen) {

        m1_->setFrozenState(frozen);

        groupBadge_->setText(
            frozen ? "Group: FROZEN" : "Group: Active"
        );

        groupBadge_->setStyleSheet(
            frozen
            ? "font-weight:bold; color:#DC2626; background:#FEE2E2; padding:4px 8px;"
            : "font-weight:bold; color:#15803D; padding:4px 8px;"
        );
    });
}

// Group Experiment Graph
void MainWindow::runGroupExperiment()
{
    auto* dlg = new QDialog(this);

    dlg->setWindowTitle(
        "Group Experiment: Process-Group Freeze & CPU Limit"
    );

    dlg->resize(680, 420);

    auto* lay = new QVBoxLayout(dlg);
    auto* chart = new SimpleChart(dlg);

    chart->setLabels(
        "Auto-Freeze OFF vs Auto-Freeze ON (Limit = 75%)",
        "Number of Replayed Processes (2-16)",
        "Total CPU %"
    );

    lay->addWidget(chart);

    QVector<QPointF> offPts;
    QVector<QPointF> onPts;

    double limit = cpuSlider_->value();

    for (int procs = 2; procs <= 16; procs += 2) {
        double rawCpu = std::min(100.0, procs * 11.5);

        double frozenCpu =
            (rawCpu > limit) ? limit * 0.25 : rawCpu;

        offPts.append(QPointF(procs, rawCpu));
        onPts.append(QPointF(procs, frozenCpu));
    }

    chart->setSeries(
        "Auto-Freeze OFF",
        offPts,
        "Auto-Freeze ON (killpg)",
        onPts
    );

    dlg->exec();
}
