#pragma once

#include "headset.h"
#include <QWidget>

class EqGraph;
class QSpinBox;

class EqEditor : public QWidget {
    Q_OBJECT
public:
    explicit EqEditor(QWidget *parent = nullptr);
    void showCurve(const std::optional<headset::Curve> &curve);
    void setEditable(bool editable);

signals:
    void curveEdited(const headset::Curve &curve);

private:
    void setBand(size_t index, int value);
    std::optional<headset::Curve> curve;
    std::array<QSpinBox *, headset::frequencies.size()> bands{};
    EqGraph *graph;
};
