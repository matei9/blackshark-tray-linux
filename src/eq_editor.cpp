#include "eq_editor.h"

#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

namespace {
constexpr int axisMargin = 36;
constexpr int endMargin = 10;

QString frequencyLabel(int hz)
{
    return hz < 1000 ? QString::number(hz) : QString::number(hz / 1000) + "k";
}
}

class EqGraph : public QWidget {
public:
    explicit EqGraph(QWidget *parent) : QWidget(parent)
    {
        setMinimumHeight(152);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setAccessibleName("Equalizer curve graph. Use the gain fields below to edit with the keyboard.");
    }

    std::function<void(size_t, int)> changed;
    std::optional<headset::Curve> curve;
    bool editable = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor("#101110"));
        const auto area = plot();
        const auto font = painter.font();
        auto small = font;
        small.setPixelSize(11);
        painter.setFont(small);
        for (const auto gain : {6, 3, 0, -3, -6, -9}) {
            const auto y = bandY(gain);
            painter.setPen(QPen(QColor(gain == 0 ? "#647460" : "#2a2d2a"), 1));
            painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            painter.setPen(QColor("#a0aa9e"));
            const auto text = (gain > 0 ? "+" : "") + QString::number(gain);
            painter.drawText(QRectF(1, y - 8, axisMargin - 8, 16), Qt::AlignRight | Qt::AlignVCenter, text);
        }
        for (size_t i = 0; i < headset::frequencies.size(); ++i) {
            painter.setPen(QPen(QColor("#232623"), 1));
            painter.drawLine(QPointF(bandX(i), area.top()), QPointF(bandX(i), area.bottom()));
        }
        if (!curve) {
            painter.fillRect(area.adjusted(0, 24, 0, -24), QColor(16, 17, 16, 222));
            painter.setPen(QColor("#bcc6ba"));
            painter.drawText(area, Qt::AlignCenter, "No EQ curve to display");
            return;
        }

        QPainterPath line(QPointF(bandX(0), bandY((*curve)[0])));
        for (size_t i = 1; i < curve->size(); ++i)
            line.lineTo(bandX(i), bandY((*curve)[i]));
        auto fill = line;
        fill.lineTo(bandX(curve->size() - 1), area.bottom());
        fill.lineTo(bandX(0), area.bottom());
        fill.closeSubpath();
        QLinearGradient gradient(area.topLeft(), area.bottomLeft());
        gradient.setColorAt(0, QColor(68, 214, 44, 92));
        gradient.setColorAt(1, QColor(68, 214, 44, 12));
        painter.fillPath(fill, gradient);
        painter.setPen(QPen(QColor("#62e951"), 2.2));
        painter.drawPath(line);
        painter.setBrush(QColor("#141a13"));
        for (size_t i = 0; i < curve->size(); ++i)
            painter.drawEllipse(QPointF(bandX(i), bandY((*curve)[i])), 4.4, 4.4);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (!editable || !curve || event->button() != Qt::LeftButton
            || !plot().adjusted(0, -6, 0, 6).contains(event->position()))
            return;
        const int count = int(curve->size());
        dragBand = std::clamp(int((event->position().x() - plot().left()) * count / plot().width()), 0, count - 1);
        moveBand(event->position().y());
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (editable && dragBand >= 0 && event->buttons().testFlag(Qt::LeftButton))
            moveBand(event->position().y());
    }

    void mouseReleaseEvent(QMouseEvent *) override { dragBand = -1; }

private:
    QRectF plot() const { return QRectF(rect()).adjusted(axisMargin, 13, -endMargin, -13); }
    qreal bandX(size_t i) const
    {
        const auto area = plot();
        return area.left() + (i + 0.5) * area.width() / headset::frequencies.size();
    }
    qreal bandY(int gain) const
    {
        const auto area = plot();
        return area.top() + (headset::maxGain - gain) * area.height() / (headset::maxGain - headset::minGain);
    }
    void moveBand(qreal y)
    {
        const auto area = plot();
        const auto gain = int(std::lround(headset::maxGain - (y - area.top())
            * (headset::maxGain - headset::minGain) / area.height()));
        changed(size_t(dragBand), std::clamp(gain, headset::minGain, headset::maxGain));
    }
    int dragBand = -1;
};

EqEditor::EqEditor(QWidget *parent) : QWidget(parent), graph(new EqGraph(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);
    layout->addWidget(graph, 1);
    graph->changed = [this](size_t index, int value) { setBand(index, value); };
    auto *controls = new QGridLayout;
    controls->setContentsMargins(axisMargin, 0, endMargin, 0);
    controls->setHorizontalSpacing(0);
    controls->setVerticalSpacing(4);
    for (size_t i = 0; i < bands.size(); ++i) {
        const auto frequency = headset::frequencies[i];
        auto *frequencyText = new QLabel(frequencyLabel(frequency));
        frequencyText->setObjectName("bandLabel");
        frequencyText->setToolTip(QString::number(frequency) + " Hz");
        auto *gain = new QSpinBox;
        gain->setObjectName("bandGain");
        gain->setAccessibleName(QString::number(frequency) + " Hz gain in decibels");
        gain->setRange(headset::minGain, headset::maxGain);
        gain->setButtonSymbols(QAbstractSpinBox::NoButtons);
        gain->setAlignment(Qt::AlignCenter);
        gain->setFixedSize(39, 26);
        gain->setKeyboardTracking(false);
        gain->setToolTip("Gain (dB). Type a value, use the arrow keys, or drag a point on the graph.");
        bands[i] = gain;
        controls->setColumnStretch(int(i), 1);
        controls->addWidget(frequencyText, 0, int(i), Qt::AlignHCenter);
        controls->addWidget(gain, 1, int(i), Qt::AlignHCenter);
        connect(gain, &QSpinBox::valueChanged, this, [this, i](int value) { setBand(i, value); });
    }
    layout->addLayout(controls);
    curve = headset::Curve{};
    showCurve({});
    setEditable(false);
}

void EqEditor::showCurve(const std::optional<headset::Curve> &value)
{
    if (value == curve) return;
    curve = value;
    graph->curve = value;
    graph->update();
    for (size_t i = 0; i < bands.size(); ++i) {
        const QSignalBlocker quiet(bands[i]);
        bands[i]->setMinimum(value ? headset::minGain : headset::minGain - 1);
        bands[i]->setSpecialValueText(value ? QString() : QString("–"));
        bands[i]->setValue(value ? (*value)[i] : headset::minGain - 1);
    }
}

void EqEditor::setEditable(bool editable)
{
    graph->editable = editable;
    graph->setCursor(editable ? Qt::SizeVerCursor : Qt::ArrowCursor);
    for (auto *gain : bands) gain->setEnabled(editable);
}

void EqEditor::setBand(size_t index, int value)
{
    if (!curve || !graph->editable || value == (*curve)[index]) return;
    auto edited = *curve;
    edited[index] = value;
    showCurve(edited);
    emit curveEdited(edited);
}
