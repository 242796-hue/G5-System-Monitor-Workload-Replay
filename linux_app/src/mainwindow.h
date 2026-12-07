
#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSlider>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>

#include "m1_monitor.h"
#include "m2_replay.h"
#include "m3_controller.h"
#include "gui/simple_chart.h"

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(M1Monitor* m1,
               M2Replay* m2,
               M3Controller* m3,
               QWidget* parent = nullptr);

private slots:
    void runGroupExperiment();

private:
    M1Monitor* m1_;
    M2Replay* m2_;
    M3Controller* m3_;

    QSlider* cpuSlider_;
    QLabel* sliderValLabel_;
    QCheckBox* autoFreezeChk_;
    QLabel* groupBadge_;
    SimpleChart* groupChart_;
};

#endif // MAINWINDOW_H
