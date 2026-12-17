#include "window.h"
#include "eq_editor.h"
#include "mic_panel.h"
#include "spatial.h"
#include "startup.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QLabel *label(const QString &text, const QString &styleName)
{
    auto *widget = new QLabel(text);
    widget->setObjectName(styleName);
    widget->setTextFormat(Qt::PlainText);
    return widget;
}

QVBoxLayout *card(QVBoxLayout *parent)
{
    auto *frame = new QFrame;
    frame->setObjectName("card");
    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(17, 12, 17, 13);
    layout->setSpacing(7);
    parent->addWidget(frame);
    return layout;
}

QIcon trayIcon(int percentage, bool charging)
{
    QPixmap icon(64, 64);
    icon.fill(Qt::transparent);
    QPainter paint(&icon);
    paint.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    paint.setPen(QPen(QColor("#c4d4cd"), 2));
    paint.setBrush(QColor("#151915"));
    paint.drawRoundedRect(QRectF(2, 5, 60, 54), 11, 11);
    const auto color = QColor(percentage < 0 ? "#9aaba4" : percentage <= 20 ? "#ff9f81"
        : percentage <= 35 ? "#ffd48b" : "#44d62c");
    QFont font;
    font.setFamily("sans-serif");
    font.setBold(true);
    font.setPixelSize(percentage == 100 ? 23 : 29);
    paint.setFont(font);
    paint.setPen(QColor("#f3fff8"));
    paint.drawText(QRectF(3, 7, 58, 41), Qt::AlignCenter,
        percentage < 0 ? QString("–") : QString::number(percentage));
    paint.setPen(Qt::NoPen);
    paint.setBrush(QColor("#3a4b45"));
    paint.drawRoundedRect(QRectF(10, 47, 44, 5), 2.5, 2.5);
    if (percentage > 0) {
        paint.setBrush(color);
        paint.drawRoundedRect(QRectF(10, 47, qMax(3.0, 44.0 * percentage / 100), 5), 2.5, 2.5);
    }
    if (charging) {
        paint.setBrush(QColor("#ffd48b"));
        paint.drawEllipse(QRectF(46, 46, 17, 17));
        paint.setBrush(QColor("#312511"));
        paint.drawPolygon(QPolygonF{{55, 47}, {50, 55}, {54, 55}, {53, 61}, {60, 52}, {55, 52}});
    }
    paint.end();
    return QIcon(icon);
}

QString shellQuote(QString text)
{
    text.replace("'", "'\"'\"'");
    return "'" + text + "'";
}

constexpr auto panelStyle = R"(
QMainWindow, QWidget#root, QMenu { background: #151515; color: #f1f3f1; }
QFrame#masthead { background: #101010; border-bottom: 2px solid #44d62c; }
QLabel, QCheckBox { color: #f1f3f1; font-size: 13px; }
QLabel#kicker { color: #62e951; font-size: 11px; font-weight: 700; letter-spacing: 1px; }
QLabel#title { font-size: 26px; font-weight: 750; }
QLabel#section { font-size: 17px; font-weight: 700; }
QLabel#muted, QLabel#bandLabel { color: #b4b9b4; font-size: 12px; }
QLabel#battery { font-size: 25px; font-weight: 750; color: #e9f7e8; }
QLabel#link { color: #82ed72; font-weight: 650; }
QLabel#link[online="false"] { color: #b4b9b4; }
QLabel#feedback { color: #b3e5ad; font-size: 12px; }
QFrame#card { border: 1px solid #383b38; border-radius: 4px; background: #202120; }
QFrame#notice { border: 1px solid #59462d; background: #2c251b; }
QFrame#notice QLabel { color: #f6dcb6; }
QProgressBar { border: none; border-radius: 2px; background: #3a3f39; }
QProgressBar::chunk { border-radius: 2px; background: #44d62c; }
QPushButton {
  border: 1px solid #4d514d; border-radius: 3px; padding: 5px 11px;
  background: #292b29; color: #eef2ee; font-size: 13px;
}
QPushButton:hover { background: #363d35; border-color: #71a76a; }
QPushButton:checked { background: #263c23; border-color: #44d62c; color: #90f681; }
QPushButton:focus, QSpinBox:focus, QComboBox:focus { border-color: #adf0a4; }
QPushButton#primary { background: #44d62c; color: #0e1b0b; border-color: #44d62c; font-weight: 700; }
QPushButton#primary:hover { background: #72eb60; }
QPushButton:disabled, QPushButton#primary:disabled, QSpinBox:disabled {
  background: #242624; color: #929992; border-color: #3c403c;
}
QPushButton:checked:disabled { background: #263725; color: #a4bc9f; border-color: #587252; }
QSpinBox, QComboBox { background: #181918; border: 1px solid #484d48; border-radius: 3px; color: #e9ede9; padding: 3px; }
QComboBox QAbstractItemView { background: #262a26; color: #e9ede9; selection-background-color: #345330; }
QSlider::groove:horizontal { height: 5px; background: #373e36; border-radius: 2px; }
QSlider::sub-page:horizontal { background: #44d62c; border-radius: 2px; }
QSlider::handle:horizontal { background: #9af38f; width: 12px; margin: -4px 0; border-radius: 6px; }
QSlider::handle:disabled, QSlider::sub-page:disabled { background: #4e584c; }
QScrollArea#micScroll, QWidget#micScrollHost { background: #151515; border: none; }
QTabWidget::pane { border: 0; border-top: 1px solid #363936; }
QTabBar::tab { background: #151515; color: #bbc1bb; padding: 9px 20px; border-bottom: 2px solid transparent; font-weight: 650; }
QTabBar::tab:hover { color: #eaf6e8; }
QTabBar::tab:selected { color: #6de85a; border-color: #44d62c; }
QMenu::item:selected { background: #2a4527; }
)";
} // namespace

Window::Window(QString path)
    : executable(std::move(path)), spatialWorker(new spatial::Worker), micWorker(new mic::Worker),
      tray(new QSystemTrayIcon(this))
{
    setWindowTitle("BlackShark Tray");
    setWindowIcon(QIcon(":/blackshark-tray.svg"));
    setStyleSheet(panelStyle);
    auto *root = new QWidget;
    root->setObjectName("root");
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    setCentralWidget(root);
    resize(810, 705);
    setMinimumWidth(660);

    auto *masthead = new QFrame;
    masthead->setObjectName("masthead");
    auto *brand = new QHBoxLayout(masthead);
    brand->setContentsMargins(19, 6, 19, 6);
    auto *mark = label("", "brandIcon");
    mark->setPixmap(windowIcon().pixmap(26, 26));
    brand->addWidget(mark);
    brand->addWidget(label("BLACKSHARK TRAY", "kicker"));
    brand->addStretch();
    brand->addWidget(label("LINUX HEADSET CONTROL", "muted"));
    layout->addWidget(masthead);

    auto *device = new QHBoxLayout;
    device->setContentsMargins(19, 10, 19, 9);
    auto *deviceName = new QVBoxLayout;
    deviceName->setSpacing(0);
    deviceName->addWidget(label("DEVICE  /  AUDIO", "kicker"));
    deviceName->addWidget(label("BlackShark V2 HyperSpeed", "title"));
    connection = label("Checking for headset…", "link");
    deviceName->addWidget(connection);
    device->addLayout(deviceName);
    device->addStretch();
    auto *charge = new QVBoxLayout;
    charge->setSpacing(1);
    charge->addWidget(label("BATTERY", "muted"), 0, Qt::AlignRight);
    battery = label("—", "battery");
    charge->addWidget(battery, 0, Qt::AlignRight);
    meter = new QProgressBar;
    meter->setRange(0, 100);
    meter->setTextVisible(false);
    meter->setFixedSize(99, 5);
    charge->addWidget(meter, 0, Qt::AlignRight);
    device->addLayout(charge);
    layout->addLayout(device);

    auto *notice = new QFrame;
    notice->setObjectName("notice");
    auto *noticeLayout = new QHBoxLayout(notice);
    noticeLayout->setContentsMargins(19, 4, 19, 4);
    detail = label("", "muted");
    detail->setWordWrap(true);
    noticeLayout->addWidget(detail, 1);
    setup = new QPushButton("Copy USB setup command");
    noticeLayout->addWidget(setup);
    layout->addWidget(notice);

    tabs = new QTabWidget;
    layout->addWidget(tabs, 1);
    auto tabPage = [this](const QString &name) {
        auto *page = new QWidget;
        auto *body = new QVBoxLayout(page);
        body->setContentsMargins(19, 10, 19, 3);
        body->setSpacing(9);
        tabs->addTab(page, name);
        return body;
    };

    auto *sound = tabPage("SOUND");
    auto *playback = card(sound);
    auto *playbackRow = new QHBoxLayout;
    playbackRow->addWidget(label("Playback mode", "section"));
    playbackRow->addStretch();
    stereoToggle = new QPushButton("Stereo");
    spatialToggle = new QPushButton("Spatial 7.1");
    for (auto *toggle : {stereoToggle, spatialToggle}) {
        toggle->setCheckable(true);
        playbackRow->addWidget(toggle);
    }
    playback->addLayout(playbackRow);
    spatialStatus = label("Off · Stereo playback", "muted");
    spatialStatus->setWordWrap(true);
    playback->addWidget(spatialStatus);
    auto *note = label("Spatial 7.1 keeps stereo clear and adds direction to surround channels. Uses PipeWire, not THX.", "muted");
    note->setWordWrap(true);
    playback->addWidget(note);

    auto *equalizer = card(sound);
    auto *eqHead = new QHBoxLayout;
    eqHead->addWidget(label("Audio equalizer", "section"));
    eqHead->addStretch();
    eqHead->addWidget(label("ONBOARD DSP   /   10 BANDS", "kicker"));
    equalizer->addLayout(eqHead);
    auto *presets = new QHBoxLayout;
    for (size_t i = 0; i < presetButtons.size(); ++i) {
        const auto preset = headset::presets[i];
        auto *button = new QPushButton(preset.name);
        button->setCheckable(true);
        connect(button, &QPushButton::clicked, this, [this, preset] { choosePreset(preset.id); });
        presetButtons[i] = button;
        presets->addWidget(button, 1);
    }
    equalizer->addLayout(presets);
    eqState = label("", "muted");
    eqState->setWordWrap(true);
    equalizer->addWidget(eqState);
    eqEditor = new EqEditor;
    equalizer->addWidget(eqEditor, 1);

    auto *editActions = new QHBoxLayout;
    resetEq = new QPushButton("Reset to 0 dB");
    discardEq = new QPushButton("Discard edits");
    saveEq = new QPushButton("Save to headset");
    saveEq->setObjectName("primary");
    editActions->addWidget(resetEq);
    editActions->addStretch();
    editActions->addWidget(discardEq);
    editActions->addWidget(saveEq);
    equalizer->addLayout(editActions);
    sound->setStretchFactor(equalizer->parentWidget(), 1);

    auto *mic = tabPage("MIC");
    micPage = mic->parentWidget();
    auto *micScroll = new QScrollArea;
    micScroll->setObjectName("micScroll");
    micScroll->setWidgetResizable(true);
    micScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    micPanel = new MicPanel(settings);
    micPanel->setObjectName("micScrollHost");
    micScroll->setWidget(micPanel);
    mic->addWidget(micScroll);

    auto *power = tabPage("POWER");
    powerPage = power->parentWidget();
    auto *powerCard = card(power);
    powerCard->addWidget(label("Headset battery", "section"));
    powerBattery = label("—", "battery");
    powerCard->addWidget(powerBattery);
    powerState = label("", "muted");
    powerCard->addWidget(powerState);
    powerLink = label("", "muted");
    powerCard->addWidget(powerLink);
    refreshButton = new QPushButton("Refresh");
    powerCard->addWidget(refreshButton, 0, Qt::AlignLeft);

    auto *sleep = card(power);
    sleep->addWidget(label("Wireless power saving", "section"));
    auto *sleepRow = new QHBoxLayout;
    auto *sleepText = label("Turn off after idle", "muted");
    sleepRow->addWidget(sleepText);
    sleepRow->addStretch();
    idleMinutes = new QSpinBox;
    idleMinutes->setRange(0, 255);
    idleMinutes->setSuffix(" min");
    idleMinutes->setSpecialValueText("Off");
    idleMinutes->setKeyboardTracking(false);
    idleMinutes->setAccessibleName("Headset auto power-off in minutes");
    sleepText->setBuddy(idleMinutes);
    sleepRow->addWidget(idleMinutes);
    saveIdle = new QPushButton("Set");
    sleepRow->addWidget(saveIdle);
    sleep->addLayout(sleepRow);
    idleCurrent = label("", "muted");
    sleep->addWidget(idleCurrent);
    sleep->addWidget(label("Stored on the headset. Counts wireless idle time on battery, not time since power-on.", "muted"));

    auto *wireless = card(power);
    wireless->addWidget(label("Wireless receiver", "section"));
    auto *ledRow = new QHBoxLayout;
    auto *ledText = label("Dongle LED", "muted");
    ledRow->addWidget(ledText);
    ledRow->addStretch();
    dongleLed = new QComboBox;
    dongleLed->setAccessibleName("Dongle LED mode");
    dongleLed->addItems({"Off", "Connection status", "Battery level", "Low battery warning"});
    ledText->setBuddy(dongleLed);
    ledRow->addWidget(dongleLed);
    wireless->addLayout(ledRow);
    bluetoothDnd = new QCheckBox("Block Bluetooth calls during 2.4 GHz use");
    wireless->addWidget(bluetoothDnd);
    wirelessControlsState = label("", "muted");
    wireless->addWidget(wirelessControlsState);
    power->addStretch();

    auto *settingsPage = tabPage("SETTINGS");
    auto *preferences = card(settingsPage);
    preferences->addWidget(label("Login & tray", "section"));
    autostart = new QCheckBox("Start at login");
    autostart->setChecked(QFileInfo::exists(startup::entryPath()));
    preferences->addWidget(autostart);
    minimizeAtLogin = new QCheckBox("Start in the tray only");
    minimizeAtLogin->setChecked(settings.value("minimizeAtLogin", true).toBool());
    minimizeAtLogin->setEnabled(autostart->isChecked());
    preferences->addWidget(minimizeAtLogin);
    preferences->addWidget(label("Closing the window keeps BlackShark Tray running in the system tray.", "muted"));

    auto *batteryAlerts = card(settingsPage);
    batteryAlerts->addWidget(label("Low battery notification", "section"));
    lowBatteryNotify = new QCheckBox("Show notification on low battery");
    lowBatteryNotify->setChecked(settings.value("lowBatteryNotify", false).toBool());
    batteryAlerts->addWidget(lowBatteryNotify);
    auto *thresholdRow = new QHBoxLayout;
    thresholdRow->setSpacing(10);
    thresholdRow->addWidget(label("Notify at or below", "muted"));
    lowBatteryPercent = new QSpinBox;
    lowBatteryPercent->setRange(5, 95);
    lowBatteryPercent->setSuffix("%");
    lowBatteryPercent->setKeyboardTracking(false);
    lowBatteryPercent->setValue(qBound(5, settings.value("lowBatteryPercent", 20).toInt(), 95));
    lowBatteryPercent->setEnabled(lowBatteryNotify->isChecked());
    thresholdRow->addWidget(lowBatteryPercent);
    thresholdRow->addStretch();
    batteryAlerts->addLayout(thresholdRow);
    settingsPage->addStretch();

    feedback = label("", "feedback");
    feedback->setWordWrap(true);
    feedback->setContentsMargins(19, 4, 19, 4);
    feedback->setMinimumHeight(24);
    layout->addWidget(feedback);

    auto *menu = new QMenu(this);
    trayStatus = menu->addAction("Checking for headset…");
    trayStatus->setEnabled(false);
    menu->addSeparator();
    menu->addAction("Open BlackShark Tray", this, &Window::showPanel);
    trayRefresh = menu->addAction("Refresh battery", this, &Window::refresh);
    traySpatial = menu->addAction("Spatial audio");
    traySpatial->setCheckable(true);
    menu->addSeparator();
    menu->addAction("Quit", qApp, &QApplication::quit);
    tray->setContextMenu(menu);
    connect(tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::DoubleClick || reason == QSystemTrayIcon::Trigger)
            showPanel();
    });

    auto *headsetWorker = new headset::Worker;
    headsetWorker->moveToThread(&headsetThread);
    connect(&headsetThread, &QThread::finished, headsetWorker, &QObject::deleteLater);
    connect(this, &Window::readHeadset, headsetWorker, &headset::Worker::refresh);
    connect(this, &Window::writePreset, headsetWorker, &headset::Worker::applyPreset);
    connect(this, &Window::writeCustom, headsetWorker, &headset::Worker::saveCustom);
    connect(this, &Window::writeDeviceControl, headsetWorker, &headset::Worker::writeControl);
    connect(headsetWorker, &headset::Worker::statusReady, this, [this](const auto &status) {
        polling = false;
        render(status);
    });
    connect(headsetWorker, &headset::Worker::writeFinished, this,
        [this](const auto &status, const QString &message, bool success) {
            if (savingDraft && success) draft.reset();
            writing = false;
            savingDraft = false;
            render(status);
            feedback->setText(message);
        });
    headsetThread.start();

    spatialWorker->moveToThread(&spatialThread);
    connect(&spatialThread, &QThread::started, spatialWorker, &spatial::Worker::initialize);
    connect(&spatialThread, &QThread::finished, spatialWorker, &QObject::deleteLater);
    connect(this, &Window::changeSpatial, spatialWorker, &spatial::Worker::setEnabled);
    connect(spatialWorker, &spatial::Worker::stateChanged, spatialStatus, &QLabel::setText);
    spatialThread.start();

    micWorker->moveToThread(&micThread);
    connect(&micThread, &QThread::started, micWorker, &mic::Worker::initialize);
    connect(&micThread, &QThread::finished, micWorker, &QObject::deleteLater);
    connect(this, &Window::watchMic, micWorker, &mic::Worker::watch);
    connect(micPanel, &MicPanel::configureEffects, micWorker, &mic::Worker::configure);
    connect(micPanel, &MicPanel::changeVolume, micWorker, &mic::Worker::setLevel);
    connect(micPanel, &MicPanel::changeMute, micWorker, &mic::Worker::setMuted);
    connect(micPanel, &MicPanel::changeDeviceControl, this, &Window::setDeviceControl);
    connect(micWorker, &mic::Worker::changed, micPanel, &MicPanel::renderAudio);
    connect(micWorker, &mic::Worker::actionFailed, feedback, &QLabel::setText);
    micThread.start();
    micPanel->loadEffects();

    connect(setup, &QPushButton::clicked, this, &Window::copySetupCommand);
    connect(refreshButton, &QPushButton::clicked, this, &Window::refresh);
    connect(autostart, &QCheckBox::toggled, this, &Window::saveStartup);
    connect(minimizeAtLogin, &QCheckBox::toggled, this, [this](bool value) {
        settings.setValue("minimizeAtLogin", value);
    });
    connect(lowBatteryNotify, &QCheckBox::toggled, this, [this](bool enabled) {
        settings.setValue("lowBatteryNotify", enabled);
        lowBatteryPercent->setEnabled(enabled);
        lowBatteryNotified = false;
        checkLowBatteryNotification();
    });
    connect(lowBatteryPercent, qOverload<int>(&QSpinBox::valueChanged), this, [this](int percent) {
        settings.setValue("lowBatteryPercent", percent);
        lowBatteryNotified = false;
        checkLowBatteryNotification();
    });
    connect(eqEditor, &EqEditor::curveEdited, this, [this](const auto &curve) {
        const auto base = activeCurve();
        if (base && *base == curve) draft.reset();
        else draft = curve;
        renderEq();
    });
    connect(resetEq, &QPushButton::clicked, this, [this] {
        draft = headset::Curve{};
        renderEq();
    });
    connect(discardEq, &QPushButton::clicked, this, [this] {
        draft.reset();
        feedback->clear();
        renderEq();
    });
    connect(saveEq, &QPushButton::clicked, this, &Window::saveCustom);
    connect(tabs, &QTabWidget::currentChanged, this, &Window::tabChanged);
    connect(saveIdle, &QPushButton::clicked, this, [this] {
        setDeviceControl(headset::Control::IdleMinutes, idleMinutes->value());
    });
    connect(dongleLed, &QComboBox::activated, this, [this](int index) {
        setDeviceControl(headset::Control::DongleLed, index);
    });
    connect(bluetoothDnd, &QCheckBox::clicked, this, [this](bool enabled) {
        setDeviceControl(headset::Control::BluetoothDnd, enabled ? 1 : 0);
    });

    connect(traySpatial, &QAction::triggered, this, &Window::setSpatial);
    connect(stereoToggle, &QPushButton::clicked, this, [this] { setSpatial(false); });
    connect(spatialToggle, &QPushButton::clicked, this, [this] { setSpatial(true); });
    setSpatial(settings.value("spatialEnabled", false).toBool());

    auto *timer = new QTimer(this);
    timer->setInterval(2300);
    connect(timer, &QTimer::timeout, this, &Window::refresh);
    timer->start();

    render(latest);
    refresh();
}

Window::~Window()
{
    QMetaObject::invokeMethod(micWorker, &mic::Worker::stop, Qt::BlockingQueuedConnection);
    micThread.quit();
    micThread.wait();
    QMetaObject::invokeMethod(spatialWorker, &spatial::Worker::stop, Qt::BlockingQueuedConnection);
    spatialThread.quit();
    spatialThread.wait();
    headsetThread.quit();
    headsetThread.wait();
}

void Window::launch(bool minimize)
{
    tray->show();
    if (!minimize || !settings.value("minimizeAtLogin", true).toBool()) {
        showPanel();
    } else if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        // Give the tray host time to register during a fresh desktop login.
        QTimer::singleShot(7000, this, [this] {
            if (!QSystemTrayIcon::isSystemTrayAvailable() && !isVisible())
                showPanel();
        });
    }
}

void Window::showPanel()
{
    if (isMinimized()) showNormal();
    else show();
    raise();
    activateWindow();
    tabChanged();
}

void Window::closeEvent(QCloseEvent *event)
{
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        event->ignore();
        hide();
        emit watchMic(false);
    } else {
        QApplication::quit();
        event->accept();
    }
}

void Window::refresh()
{
    if (polling || writing) return;
    polling = true;
    const auto *current = tabs->currentWidget();
    emit readHeadset(isVisible() && (current == micPage || current == powerPage));
}

void Window::tabChanged()
{
    emit watchMic(isVisible() && tabs->currentWidget() == micPage);
    refresh();
}

void Window::renderControls()
{
    const bool connected = latest.state == headset::State::Connected;
    const bool mayWrite = connected && !writing;
    micPanel->renderDevice(latest, mayWrite);
    idleMinutes->setEnabled(mayWrite && latest.idleMinutes.has_value());
    saveIdle->setEnabled(idleMinutes->isEnabled());
    if (latest.idleMinutes != observedIdle) {
        observedIdle = latest.idleMinutes;
        if (observedIdle) idleMinutes->setValue(*observedIdle);
    }
    idleCurrent->setText(!latest.idleMinutes ? "Current timer: unavailable"
        : (*latest.idleMinutes == 0 ? "Current timer: Off"
            : "Current timer: " + QString::number(*latest.idleMinutes) + " min"));
    const bool wireless = connected && latest.link == headset::Link::Wireless;
    dongleLed->setEnabled(mayWrite && wireless && latest.dongleLed.has_value());
    dongleLed->setCurrentIndex(latest.dongleLed.value_or(-1));
    bluetoothDnd->setEnabled(mayWrite && wireless && latest.bluetoothDnd.has_value());
    bluetoothDnd->setChecked(latest.bluetoothDnd.value_or(0) != 0);
    wirelessControlsState->setText(wireless ? "Applies while you use the 2.4 GHz receiver."
        : "Connect via the 2.4 GHz receiver to change these settings.");
}

void Window::setDeviceControl(headset::Control control, int value)
{
    std::optional<int> current;
    switch (control) {
    case headset::Control::Sidetone: current = latest.sidetone; break;
    case headset::Control::SidetoneLevel: current = latest.sidetoneLevel; break;
    case headset::Control::IdleMinutes: current = latest.idleMinutes; break;
    case headset::Control::DongleLed: current = latest.dongleLed; break;
    case headset::Control::BluetoothDnd: current = latest.bluetoothDnd; break;
    }
    if (writing || latest.state != headset::State::Connected || !current || *current == value) {
        renderControls();
        return;
    }
    writing = true;
    renderEq();
    renderControls();
    feedback->setText("Saving setting to the headset…");
    emit writeDeviceControl(control, value, latest.devicePath, latest.link);
}

void Window::setSpatial(bool enabled)
{
    const bool changed = spatialWanted != enabled;
    stereoToggle->setChecked(!enabled);
    spatialToggle->setChecked(enabled);
    traySpatial->setChecked(enabled);
    if (!changed) return;
    spatialWanted = enabled;
    if (enabled) spatialStatus->setText("Starting spatial audio…");
    settings.setValue("spatialEnabled", enabled);
    emit changeSpatial(enabled);
}

std::optional<headset::Curve> Window::activeCurve() const
{
    if (latest.state != headset::State::Connected) return {};
    return latest.preset == headset::customPreset
        ? latest.customCurve : headset::referenceCurve(latest.preset);
}

void Window::renderEq()
{
    const bool connected = latest.state == headset::State::Connected;
    const bool mayWrite = connected && !writing;
    for (size_t i = 0; i < presetButtons.size(); ++i) {
        auto *button = presetButtons[i];
        button->setChecked(connected && latest.preset == headset::presets[i].id);
        button->setEnabled(mayWrite);
    }

    const auto base = activeCurve();
    const auto shown = draft ? draft : base;
    eqEditor->showCurve(shown);
    eqEditor->setEditable(mayWrite && shown.has_value());
    resetEq->setEnabled(mayWrite);
    discardEq->setEnabled(!writing && draft.has_value());
    saveEq->setEnabled(mayWrite && draft.has_value());
    refreshButton->setEnabled(!writing);
    trayRefresh->setEnabled(!writing);

    const auto active = headset::presetName(latest.preset);
    if (draft) {
        const auto prefix = "Unsaved Custom curve";
        if (!connected)
            eqState->setText(QString(prefix) + " · reconnect the headset to save.");
        else if (active.isEmpty())
            eqState->setText(QString(prefix) + " · save to select Custom on the headset.");
        else
            eqState->setText(QString(prefix) + " · " + active + " is still active on the headset.");
    } else if (!connected) {
        eqState->setText("Connect the headset to select or edit its onboard EQ.");
    } else if (latest.preset == headset::customPreset) {
        eqState->setText(base ? "Custom is active · Drag a point or edit a gain (dB), then save."
            : "Custom is active, but the headset has not returned its curve.");
    } else if (base) {
        eqState->setText(active + (latest.preset == 0 ? " is active · Edit any band to create a Custom curve."
            : " is active · Factory curve shown as a guide; edit to create a Custom curve."));
    } else {
        eqState->setText("The active preset is unknown. Select a preset to load its curve.");
    }
}

void Window::choosePreset(int preset)
{
    renderEq(); // The highlighted button follows headset readback, not the click.
    if (writing || latest.state != headset::State::Connected || preset == latest.preset)
        return;
    if (draft && QMessageBox::question(this, "Discard unsaved EQ?",
        "Selecting another preset will discard your unsaved Custom curve. Continue?",
        QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Discard)
        return;
    if (latest.state != headset::State::Connected || preset == latest.preset)
        return;
    draft.reset();
    writing = true;
    renderEq();
    feedback->setText("Selecting " + headset::presetName(preset) + " on the headset…");
    emit writePreset(preset, latest.devicePath, latest.link);
}

void Window::saveCustom()
{
    if (writing || !draft || latest.state != headset::State::Connected) return;
    writing = true;
    savingDraft = true;
    renderEq();
    feedback->setText("Saving Custom to the headset…");
    emit writeCustom(*draft, latest.devicePath, latest.link);
}

void Window::render(const headset::Status &status)
{
    const bool updateIcon = !tray->isVisible() || status.battery != latest.battery
        || status.charging != latest.charging;
    const auto previous = latest;
    latest = status;
    if (!status.controlsRead && status.state == headset::State::Connected
        && previous.state == status.state && previous.devicePath == status.devicePath
        && previous.link == status.link) {
        latest.micMuted = previous.micMuted;
        latest.sidetone = previous.sidetone;
        latest.sidetoneLevel = previous.sidetoneLevel;
        latest.idleMinutes = previous.idleMinutes;
        latest.dongleLed = previous.dongleLed;
        latest.bluetoothDnd = previous.bluetoothDnd;
    }
    const bool connected = status.state == headset::State::Connected;
    const bool charging = status.charging.value_or(false);
    int displayBattery = status.battery;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (connected) {
        if (charging) {
            if (chargeStartMs < 0)
                chargeStartMs = nowMs;
        } else {
            if (chargeStartMs >= 0) {
                if (lastUnpluggedPct && *lastUnpluggedPct >= 0) {
                    const double elapsedMin = qMax(0.0, (nowMs - chargeStartMs) / 60000.0);
                    postChargeCapPct = qMin(100, qRound(*lastUnpluggedPct + elapsedMin * 1.0 + 8.0));
                    postChargeUntilMs = nowMs + 90000;
                }
                chargeStartMs = -1;
            }
            if (postChargeCapPct && nowMs < postChargeUntilMs && displayBattery > *postChargeCapPct) {
                displayBattery = *postChargeCapPct;
            } else {
                postChargeUntilMs = 0;
                postChargeCapPct.reset();
                if (displayBattery >= 0)
                    lastUnpluggedPct = displayBattery;
            }
        }
    }
    latest.battery = displayBattery;
    const auto value = connected ? QString::number(displayBattery) + '%' : QString("—");
    battery->setText(value);
    powerBattery->setText(value);
    meter->setValue(qMax(0, displayBattery));
    meter->setAccessibleName("Headset battery: " + value);
    QString summary, mode;
    QString chargeStatus = "Battery status unavailable";
    switch (status.state) {
    case headset::State::Connected:
        mode = headset::linkName(status.link);
        summary = mode;
        chargeStatus = charging ? "Charging"
            : !status.charging ? "Charging status unavailable" : "Not charging";
        if (charging) summary += " · Charging";
        break;
    case headset::State::NoAccess: summary = "USB access needed"; break;
    case headset::State::NoDevice: summary = "No headset detected"; break;
    case headset::State::NoReply: summary = "Headset not responding"; break;
    case headset::State::Searching: summary = "Checking for headset…"; break;
    }
    if (!connected && status.link != headset::Link::None) {
        mode = status.link == headset::Link::Wired ? "USB-C device detected" : "2.4 GHz receiver detected";
        summary = mode + " · " + summary;
    }
    powerState->setText(chargeStatus);
    powerLink->setText("Connection: " + (mode.isEmpty() ? summary : mode));
    connection->setText(summary);
    if (connection->property("online") != QVariant(connected)) {
        connection->setProperty("online", connected);
        connection->style()->unpolish(connection);
        connection->style()->polish(connection);
    }
    detail->setText(status.detail);
    detail->parentWidget()->setVisible(!status.detail.isEmpty());
    setup->setVisible(status.state == headset::State::NoAccess);
    const auto tooltip = connected ? value + " · " + summary : summary;
    trayStatus->setText(tooltip);
    tray->setToolTip("BlackShark V2 HyperSpeed\n" + tooltip);
    if (updateIcon) tray->setIcon(trayIcon(displayBattery, charging));
    renderEq();
    renderControls();
    checkLowBatteryNotification();
}

void Window::checkLowBatteryNotification()
{
    if (latest.state != headset::State::Connected || latest.battery < 0)
        return;
    if (latest.charging.value_or(false)) {
        lowBatteryNotified = false;
        return;
    }
    const int threshold = lowBatteryPercent->value();
    if (latest.battery > threshold) {
        lowBatteryNotified = false;
        return;
    }
    if (!lowBatteryNotify->isChecked() || lowBatteryNotified)
        return;
    lowBatteryNotified = true;
    tray->showMessage("BlackShark V2 HyperSpeed Low Battery",
                      QString("Headset battery is at %1%.").arg(latest.battery),
                      QSystemTrayIcon::Warning, 10000);
}

void Window::saveStartup(bool enabled)
{
    QString error;
    if (!startup::setEnabled(enabled, executable, error)) {
        QSignalBlocker block(autostart);
        autostart->setChecked(QFileInfo::exists(startup::entryPath()));
        QMessageBox::warning(this, "Could not update startup", error);
    }
    minimizeAtLogin->setEnabled(autostart->isChecked());
}

void Window::copySetupCommand()
{
    QApplication::clipboard()->setText(shellQuote(executable)
        + " --print-udev-rule | sudo tee /etc/udev/rules.d/71-blackshark-tray.rules >/dev/null"
          " && sudo udevadm control --reload-rules");
    feedback->setText("Command copied. Run it in a terminal, then unplug and reconnect the USB device.");
}
