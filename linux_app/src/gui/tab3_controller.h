#ifndef TAB3_CONTROLLER_H
#define TAB3_CONTROLLER_H

#include <QWidget>
#include <QSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QTableWidget>
#include "m3_controller.h"
#include "simple_chart.h"

class Tab3Controller : public QWidget {
    Q_OBJECT
public:
    explicit Tab3Controller(M3Controller* backend, QWidget* parent = nullptr);

private:
    M3Controller* backend_;
    QSpinBox* pidInput_;
    QSpinBox* niceInput_;
    QSpinBox* r0In_;
    QSpinBox* r1In_;
    QSpinBox* r2In_;
    QLabel* feedbackLabel_;
    QTableWidget* resTable_;
    SimpleChart* chart_;
};

#endif // TAB3_CONTROLLER_H
