#pragma once

#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QString>
#include <QTimer>

namespace spatial {

inline constexpr auto sinkName = "blackshark_tray_spatial";
inline constexpr auto playbackName = "blackshark_tray_spatial_playback";
QByteArray makeConfig(const QString &target, const QString &sofa);

class Worker : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

public slots:
    void initialize();
    void setEnabled(bool enabled);
    void stop();

signals:
    void stateChanged(const QString &message);

private:
    void refresh();
    void startFilter(const QString &target, const QString &sofa);
    void stopFilter(const QStringList &knownSinks);
    void publish(const QString &message);

    QProcess *filter = nullptr;
    QTimer *timer = nullptr;
    QTemporaryDir directory;
    QString activeTarget;
    QString previousDefault;
    QString lastMessage;
    bool wanted = false;
    bool activated = false;
    int startupChecks = 0;
    int retryChecks = 0;
};

} // namespace spatial
