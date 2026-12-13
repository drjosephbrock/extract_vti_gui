#pragma once

#include "app/project.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QSlider;

// The opacity curve over the colour map and a histogram of the data (ADR 0009). Click empty space
// to add a point, drag a point to move it, right-click or Delete to remove it (the end points stay).
class OpacityCurve : public QWidget {
    Q_OBJECT
public:
    explicit OpacityCurve(QWidget* parent = nullptr);
    void setFunction(const TransferFunction& tf);
    void setHistogram(std::vector<double> counts); // bins across the range
    QSize sizeHint() const override { return {260, 150}; }

signals:
    void opacityEdited(const std::vector<QPointF>& points, bool finished);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    bool event(QEvent* e) override; // takes Delete/Backspace before the window's Delete Box

private:
    QRectF plot() const;
    QPointF toScreen(const QPointF& p) const;
    QPointF fromScreen(const QPointF& s) const;
    int pointAt(const QPointF& s) const;

    TransferFunction m_tf;
    std::vector<double> m_histogram;
    int m_dragging = -1, m_current = -1;
};

// The transfer function of the coloured variable: preset, range (automatic or typed, optional
// log scale), opacity curve and opacity scale. One per variable, shared by all boxes.
class TransferFunctionPanel : public QWidget {
    Q_OBJECT
public:
    explicit TransferFunctionPanel(Project* project, QWidget* parent = nullptr);

private:
    void refresh();
    void edit(const std::function<void(TransferFunction&)>& change);

    Project* m_project;
    QLabel* m_variable = nullptr;
    QComboBox* m_preset = nullptr;
    QCheckBox* m_auto = nullptr;
    QCheckBox* m_log = nullptr;
    QLineEdit* m_min = nullptr;
    QLineEdit* m_max = nullptr;
    OpacityCurve* m_curve = nullptr;
    QSlider* m_scale = nullptr;
    bool m_refreshing = false;
};
