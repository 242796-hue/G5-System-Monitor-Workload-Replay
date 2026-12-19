#include "simple_chart.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

SimpleChart::SimpleChart(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(210);
    setAutoFillBackground(true);
}

void SimpleChart::setLabels(const QString& title, const QString& xLabel, const QString& yLabel) {
    title_ = title;
    xLabel_ = xLabel;
    yLabel_ = yLabel;
    update();
}

void SimpleChart::setSeries(const QString& name1, const QVector<QPointF>& s1,
                            const QString& name2, const QVector<QPointF>& s2) {
    name1_ = name1;
    s1_ = s1;
    name2_ = name2;
    s2_ = s2;
    update();
}

void SimpleChart::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), Qt::white);

    const int left = 56, right = 20, top = 34, bottom = 40;
    QRect plot(left, top, std::max(10, width() - left - right), std::max(10, height() - top - bottom));

    // Title
    p.setPen(QColor("#1B365D"));
    QFont f = p.font();
    f.setBold(true);
    f.setPointSize(10);
    p.setFont(f);
    p.drawText(QRect(0, 4, width(), 24), Qt::AlignCenter, title_);

    // Plot box
    p.setPen(QColor("#CBD5E1"));
    p.drawRect(plot);

    double minX = 1e18, maxX = -1e18, minY = 0.0, maxY = -1e18;
    auto scan = [&](const QVector<QPointF>& v) {
        for (const auto& pt : v) {
            minX = std::min(minX, pt.x());
            maxX = std::max(maxX, pt.x());
            maxY = std::max(maxY, pt.y());
        }
    };
    scan(s1_);
    scan(s2_);

    if (s1_.isEmpty() && s2_.isEmpty()) {
        p.setPen(Qt::gray);
        p.drawText(plot, Qt::AlignCenter, "Click Run Experiment to plot results");
        return;
    }

    if (std::abs(maxX - minX) < 1e-6) { minX -= 1; maxX += 1; }
    if (maxY <= 0.0) maxY = 1.0;
    maxY *= 1.15;

    auto mapPt = [&](const QPointF& pt) -> QPointF {
        double nx = (pt.x() - minX) / (maxX - minX);
        double ny = (pt.y() - minY) / (maxY - minY);
        return QPointF(plot.left() + nx * plot.width(), plot.bottom() - ny * plot.height());
    };

    // Grid & ticks
    f.setBold(false);
    f.setPointSize(8);
    p.setFont(f);
    for (int i = 0; i <= 4; ++i) {
        double frac = i / 4.0;
        int y = plot.bottom() - static_cast<int>(frac * plot.height());
        p.setPen(QColor("#E2E8F0"));
        p.drawLine(plot.left(), y, plot.right(), y);
        p.setPen(QColor("#475569"));
        p.drawText(4, y - 7, left - 8, 14, Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(minY + frac * (maxY - minY), 'f', 1));
    }
    for (int i = 0; i <= 4; ++i) {
        double frac = i / 4.0;
        int x = plot.left() + static_cast<int>(frac * plot.width());
        p.setPen(QColor("#475569"));
        p.drawText(x - 20, plot.bottom() + 4, 40, 14, Qt::AlignCenter,
                   QString::number(minX + frac * (maxX - minX), 'f', 0));
    }

    // Axis labels
    p.setPen(QColor("#1E293B"));
    p.drawText(QRect(left, height() - 18, plot.width(), 16), Qt::AlignCenter, xLabel_);
    p.save();
    p.translate(14, plot.center().y());
    p.rotate(-90);
    p.drawText(QRect(-80, -8, 160, 16), Qt::AlignCenter, yLabel_);
    p.restore();

    auto drawSeries = [&](const QVector<QPointF>& v, const QColor& col) {
        if (v.isEmpty()) return;
        QPen pen(col, 2.2);
        p.setPen(pen);
        QPainterPath path;
        for (int i = 0; i < v.size(); ++i) {
            QPointF mp = mapPt(v[i]);
            if (i == 0) path.moveTo(mp);
            else path.lineTo(mp);
        }
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        p.setBrush(col);
        for (const auto& pt : v) {
            p.drawEllipse(mapPt(pt), 3.5, 3.5);
        }
    };

    drawSeries(s1_, QColor("#2563EB"));
    drawSeries(s2_, QColor("#DC2626"));

    // Legend
    int lx = plot.right() - 180, ly = plot.top() + 8;
    if (!name1_.isEmpty()) {
        p.setPen(QColor("#2563EB"));
        p.drawText(lx, ly, 175, 16, Qt::AlignRight, "● " + name1_);
    }
    if (!name2_.isEmpty()) {
        p.setPen(QColor("#DC2626"));
        p.drawText(lx, ly + 16, 175, 16, Qt::AlignRight, "● " + name2_);
    }
}
