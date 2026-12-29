#pragma once

#include <QObject>
#include <QTemporaryDir>
#include <array>

class QProcess;
class QTimer;

namespace mic {

inline constexpr auto sourceName = "blackshark_tray_mic";
inline constexpr auto captureName = "blackshark_tray_mic_capture";
inline constexpr auto description = "BlackShark Mic (Processed)";
inline constexpr std::array eqFrequencies{175, 350, 1000, 2800, 6500};
using Eq = std::array<int, eqFrequencies.size()>;
struct Effects {
    int denoise = 65;
    int clarity = 50;
    int normalize = 0;
    int gate = -90; // -90 is off.
    Eq eq{};
    bool operator==(const Effects &) const = default;
};

struct Status {
    QString message;
    QString target;
    int volume = -1;
    int muted = -1;
    bool operator==(const Status &) const = default;
};

QString pluginDirectory();
QByteArray makeConfig(const QString &target, const Effects &effects);

class Worker : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

public slots:
    void initialize();
    void watch(bool visible);
    void configure(bool enabled, const mic::Effects &effects);
    void setLevel(const QString &target, int percent);
    void setMuted(const QString &target, bool muted);
    void stop();

signals:
    void changed(const mic::Status &status);
    void actionFailed(const QString &message);

private:
    void refresh();
    void publish(Status state);
    void stopFilter(const QStringList &sources);
    bool startFilter(const QString &target);
    void updateTimer();

    QProcess *filter = nullptr;
    QTimer *timer = nullptr;
    QTemporaryDir directory;
    Effects effects;
    Status last;
    QString activeTarget;
    QString previousDefault;
    bool wanted = false;
    bool watching = false;
    bool selected = false;
    int startupChecks = 0;
    int retryChecks = 0;
};

} // namespace mic

Q_DECLARE_METATYPE(mic::Effects)
Q_DECLARE_METATYPE(mic::Status)
