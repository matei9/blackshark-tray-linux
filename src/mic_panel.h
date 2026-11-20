#pragma once

#include "headset.h"
#include "mic.h"
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSettings;
class QSlider;
class QSpinBox;

class MicPanel : public QWidget {
    Q_OBJECT
public:
    explicit MicPanel(QSettings &settings, QWidget *parent = nullptr);
    void renderDevice(const headset::Status &state, bool mayWrite);
    void loadEffects();

public slots:
    void renderAudio(const mic::Status &state);

signals:
    void configureEffects(bool enabled, const mic::Effects &effects);
    void changeVolume(const QString &target, int value);
    void changeMute(const QString &target, bool muted);
    void changeDeviceControl(headset::Control control, int value);

private:
    mic::Effects effects() const;
    void applyEffects();
    void showEq(const mic::Eq &curve);
    void updateDirty();
    void commitVolume(int percent);

    QSettings &settings;
    mic::Status audioStatus;
    mic::Effects saved;
    bool savedEnabled = false;
    std::optional<int> observedSidetone;
    QLabel *route;
    QLabel *physicalMute;
    QSlider *volume;
    QSpinBox *volumeInput;
    QCheckBox *mute;
    QCheckBox *processing;
    QSpinBox *denoise;
    QSpinBox *clarity;
    QSpinBox *normalize;
    QSpinBox *gate;
    QComboBox *eqPreset;
    std::array<QSpinBox *, mic::eqFrequencies.size()> eq{};
    QPushButton *apply;
    QCheckBox *sidetone;
    QSpinBox *sidetoneLevel;
    QPushButton *saveSidetoneLevel;
};
