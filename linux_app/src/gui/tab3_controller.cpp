#include "tab3_controller.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QTableWidgetItem>

Tab3Controller::Tab3Controller(M3Controller* backend, QWidget* parent)
    : QWidget(parent), backend_(backend) {

    auto* root = new QVBoxLayout(this);

    auto* ctrlRow = new QHBoxLayout();

    pidInput_ = new QSpinBox();
    pidInput_->setRange(1, 9999999);
    pidInput_->setValue(101);

    niceInput_ = new QSpinBox();
    niceInput_->setRange(-20, 19);
    niceInput_->setValue(5);

    auto* reniceBtn = new QPushButton("Renice");
    auto* stopBtn = new QPushButton("Stop (Pause)");
    auto* resumeBtn = new QPushButton("Resume");
    auto* killBtn = new QPushButton("Kill");

    ctrlRow->addWidget(new QLabel("PID:"));
    ctrlRow->addWidget(pidInput_);
    ctrlRow->addWidget(new QLabel("Nice:"));
    ctrlRow->addWidget(niceInput_);
    ctrlRow->addWidget(reniceBtn);
    ctrlRow->addWidget(stopBtn);
    ctrlRow->addWidget(resumeBtn);
    ctrlRow->addWidget(killBtn);
    ctrlRow->addStretch();

    root->addLayout(ctrlRow);

    auto* resRow = new QHBoxLayout();

    r0In_ = new QSpinBox();
    r0In_->setRange(0, 20);
    r0In_->setValue(9);

    r1In_ = new QSpinBox();
    r1In_->setRange(0, 20);
    r1In_->setValue(9);

    r2In_ = new QSpinBox();
    r2In_->setRange(0, 20);
    r2In_->setValue(9);

    auto* reqBtn =
        new QPushButton("Request Resources (Banker/WFG Check)");

    auto* expBtn =
        new QPushButton("Run Banker vs WFG Experiment (5-30 Procs)");

    resRow->addWidget(new QLabel("Req R0/R1/R2:"));
    resRow->addWidget(r0In_);
    resRow->addWidget(r1In_);
    resRow->addWidget(r2In_);
    resRow->addWidget(reqBtn);
    resRow->addWidget(expBtn);
    resRow->addStretch();

    root->addLayout(resRow);

    feedbackLabel_ = new QLabel("Status: Ready");
    feedbackLabel_->setStyleSheet(
        "padding:5px; background:#F1F5F9; color:#1E293B;"
    );
    root->addWidget(feedbackLabel_);

    resTable_ = new QTableWidget(0, 5);
    resTable_->setHorizontalHeaderLabels({
        "PID", "PGID", "Allocated", "Max Need", "System Available"
    });
    resTable_->horizontalHeader()->setSectionResizeMode(
        QHeaderView::Stretch
    );
    root->addWidget(resTable_, 2);

    chart_ = new SimpleChart();
    chart_->setLabels(
        "Deadlock Check Time: Banker's vs Wait-For Graph",
        "Number of Processes (5-30)",
        "Check Time\n(ms / 200 runs)"
    );
    root->addWidget(chart_, 2);

    connect(reniceBtn, &QPushButton::clicked, [this]() {
        backend_->enqueueControlCommand(
            "renice", pidInput_->value(), niceInput_->value()
        );
    });

    connect(stopBtn, &QPushButton::clicked, [this]() {
        backend_->enqueueControlCommand("stop", pidInput_->value());
    });

    connect(resumeBtn, &QPushButton::clicked, [this]() {
        backend_->enqueueControlCommand("resume", pidInput_->value());
    });

    connect(killBtn, &QPushButton::clicked, [this]() {
        backend_->enqueueControlCommand("kill", pidInput_->value());
    });

    connect(reqBtn, &QPushButton::clicked, [this]() {
        QString msg;
        backend_->submitResourceRequest(
            pidInput_->value(),
            r0In_->value(),
            r1In_->value(),
            r2In_->value(),
            msg
        );
    });

    connect(
        expBtn,
        &QPushButton::clicked,
        backend_,
        &M3Controller::runDeadlockExperiment
    );

    connect(
        backend_,
        &M3Controller::commandFeedback,
        this,
        [this](const QString& msg, bool err) {
            feedbackLabel_->setText(msg);
            feedbackLabel_->setStyleSheet(
                err
                    ? "padding:5px; background:#FEE2E2; color:#B91C1C; font-weight:bold;"
                    : "padding:5px; background:#DCFCE7; color:#166534; font-weight:bold;"
            );
        }
    );

    connect(
        backend_,
        &M3Controller::resourceTableUpdated,
        this,
        [this](const QList<QStringList>& rows) {
            resTable_->setRowCount(rows.size());

            for (int i = 0; i < rows.size(); ++i) {
                for (int c = 0; c < 5; ++c) {
                    resTable_->setItem(
                        i, c, new QTableWidgetItem(rows[i][c])
                    );
                }
            }
        }
    );

    connect(
        backend_,
        &M3Controller::experimentCompleted,
        this,
        [this](const QVector<QPointF>& b, const QVector<QPointF>& w) {
            chart_->setSeries(
                "Banker's Algorithm", b,
                "Wait-For Graph", w
            );
        }
    );
}
