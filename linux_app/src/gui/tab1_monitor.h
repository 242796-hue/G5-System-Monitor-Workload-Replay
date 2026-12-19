#ifndef TAB1_MONITOR_H
#define TAB1_MONITOR_H

#include <QWidget>
#include <QProgressBar>
#include <QLabel>
#include <QTableWidget>
#include <QPushButton>
#include <QPlainTextEdit>
#include "m1_monitor.h"
#include "simple_chart.h"

class Tab1Monitor : public QWidget {
    Q_OBJECT
public:
    explicit Tab1Monitor(M1Monitor* backend, QWidget* parent = nullptr);

private slots:
    void onStatsUpdated(const SystemStats& stats);
    void onFrozenChanged(bool frozen);
    void onExperimentDone(const QVector<QPointF>& fifoPts, const QVector<QPointF>& lruPts);

private:
    M1Monitor* backend_;
    QProgressBar* cpuBar_;
    QProgressBar* ramBar_;
    QLabel* statusLabel_;
    QTableWidget* procTable_;
    QPushButton* expBtn_;
    SimpleChart* chart_;
    QPlainTextEdit* logBox_;
};

#endif // TAB1_MONITOR_H
