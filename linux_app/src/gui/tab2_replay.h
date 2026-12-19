#ifndef TAB2_REPLAY_H
#define TAB2_REPLAY_H

#include <QWidget>
#include <QPushButton>
#include <QLabel>
#include <QListWidget>
#include "m2_replay.h"
#include "simple_chart.h"

class Tab2Replay : public QWidget {
    Q_OBJECT
public:
    explicit Tab2Replay(M2Replay* backend, QWidget* parent = nullptr);

private:
    M2Replay* backend_;
    QPushButton* recBtn_;
    QPushButton* replayBtn_;
    QPushButton* saveBtn_;
    QPushButton* loadBtn_;
    QPushButton* expBtn_;
    QLabel* warnLabel_;
    QLabel* pgidLabel_;
    QListWidget* traceList_;
    SimpleChart* chart_;
};

#endif // TAB2_REPLAY_H
