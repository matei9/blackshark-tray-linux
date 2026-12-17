#pragma once

#include "headset.h"
#include <QMainWindow>
#include <QSettings>
#include <QThread>

class QAction;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class EqEditor;
class MicPanel;
class QLabel;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QSystemTrayIcon;
class QTabWidget;

namespace spatial { class Worker; }
namespace mic { class Worker; }

class Window : public QMainWindow {
    Q_OBJECT
public:
    explicit Window(QString executable);
    ~Window() override;
    void launch(bool minimize);
    void showPanel();

signals:
    void readHeadset(bool includeControls);
    void writePreset(int preset, const QString &device, headset::Link link);
    void writeCustom(const headset::Curve &curve, const QString &device, headset::Link link);
    void changeSpatial(bool enabled);
    void watchMic(bool visible);
    void writeDeviceControl(headset::Control control, int value, const QString &device, headset::Link link);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void refresh();
    void render(const headset::Status &status);
    void renderEq();
    void renderControls();
    void setDeviceControl(headset::Control control, int value);
    void tabChanged();
    void choosePreset(int preset);
    void saveCustom();
    void setSpatial(bool enabled);
    std::optional<headset::Curve> activeCurve() const;
    void saveStartup(bool enabled);
    void checkLowBatteryNotification();
    void copySetupCommand();

    const QString executable;
    QSettings settings;
    QThread headsetThread;
    QThread spatialThread;
    QThread micThread;
    spatial::Worker *spatialWorker;
    mic::Worker *micWorker;
    MicPanel *micPanel;
    QTabWidget *tabs;
    QWidget *micPage;
    QWidget *powerPage;
    QSystemTrayIcon *tray;
    QAction *trayStatus;
    QAction *traySpatial;
    QAction *trayRefresh;
    QLabel *battery;
    QLabel *connection;
    QLabel *powerState;
    QLabel *powerLink;
    QLabel *powerBattery;
    QLabel *idleCurrent;
    QLabel *wirelessControlsState;
    QLabel *detail;
    QLabel *feedback;
    QLabel *spatialStatus;
    QProgressBar *meter;
    QLabel *eqState;
    EqEditor *eqEditor;
    std::array<QPushButton *, headset::presets.size()> presetButtons{};
    QPushButton *resetEq;
    QPushButton *discardEq;
    QPushButton *saveEq;
    QPushButton *saveIdle;
    QSpinBox *idleMinutes;
    QComboBox *dongleLed;
    QCheckBox *bluetoothDnd;
    QPushButton *setup;
    QPushButton *refreshButton;
    QPushButton *stereoToggle;
    QPushButton *spatialToggle;
    QCheckBox *autostart;
    QCheckBox *minimizeAtLogin;
    QCheckBox *lowBatteryNotify;
    QSpinBox *lowBatteryPercent;
    headset::Status latest;
    std::optional<headset::Curve> draft;
    std::optional<bool> spatialWanted;
    std::optional<int> observedIdle;
    bool polling = false;
    bool writing = false;
    bool savingDraft = false;
    bool lowBatteryNotified = false;
    std::optional<int> lastUnpluggedPct;
    qint64 chargeStartMs = -1;
    qint64 postChargeUntilMs = 0;
    std::optional<int> postChargeCapPct;
};
