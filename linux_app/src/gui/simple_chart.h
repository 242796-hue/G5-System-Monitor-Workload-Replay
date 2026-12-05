#ifndef SIMPLE_CHART_H
#define SIMPLE_CHART_H

#include <QWidget>
#include <QVector>
#include <QPointF>
#include <QString>

class SimpleChart : public QWidget {
    Q_OBJECT
public:
    explicit SimpleChart(QWidget* parent = nullptr);

    void setLabels(const QString& title, const QString& xLabel, const QString& yLabel);
    void setSeries(const QString& name1, const QVector<QPointF>& s1,
                   const QString& name2 = QString(), const QVector<QPointF>& s2 = {});

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString title_;
    QString xLabel_;
    QString yLabel_;
    QString name1_, name2_;
    QVector<QPointF> s1_, s2_;
};

#endif // SIMPLE_CHART_H
