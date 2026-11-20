#include "headset.h"
#include "window.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QSessionManager>
#include <QStandardPaths>
#include <QTextStream>

namespace {

QString realExecutable()
{
    const auto appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty())
        return QFileInfo(appImage).absoluteFilePath();
    return QCoreApplication::applicationFilePath();
}

int commandLine(const QStringList &args)
{
    QTextStream out(stdout);
    if (args.contains("--print-udev-rule")) {
        QFile rules(":/71-blackshark-tray.rules");
        if (!rules.open(QIODevice::ReadOnly)) return 1;
        out << rules.readAll();
        return 0;
    }
    if (args.contains("--status")) {
        const bool controls = args.contains("--controls");
        const auto status = headset::probe(controls);
        if (status.state != headset::State::Connected) {
            out << status.detail << '\n';
            return 1;
        }
        out << headset::linkName(status.link) << ": " << status.battery << '%';
        if (status.charging.value_or(false)) out << " charging";
        else if (!status.charging) out << " (charging status unknown)";
        if (status.preset >= 0)
            for (const auto &preset : headset::presets)
                if (preset.id == status.preset) out << " · EQ: " << preset.name;
        out << '\n';
        if (controls) {
            const auto print = [&out](const QString &name, const std::optional<int> &value) {
                out << name << ": " << (value ? QString::number(*value) : QString("unavailable")) << '\n';
            };
            print("Idle power-off (minutes; 0 = off)", status.idleMinutes);
            print("Sidetone enabled", status.sidetone);
            print("Sidetone level", status.sidetoneLevel);
            print("Hardware mic switch muted", status.micMuted);
            print("Dongle LED mode", status.dongleLed);
            print("Bluetooth call blocking", status.bluetoothDnd);
        }
        return 0;
    }
    if (args.contains("--version")) {
        out << "BlackShark Tray " << QCoreApplication::applicationVersion() << '\n';
        return 0;
    }
    out << "BlackShark Tray\n"
           "  --autostart         Launch using the tray-only startup preference\n"
           "  --status            Read battery, connection and EQ (add --controls for hardware settings)\n"
           "  --print-udev-rule   Print the USB access rule without installing it\n"
           "  --version           Print the app version\n";
    return (args.contains("--help") || args.contains("-h")) ? 0 : 2;
}

void identify()
{
    QCoreApplication::setOrganizationName("BlackSharkTray");
    QCoreApplication::setApplicationName("BlackShark Tray");
    QCoreApplication::setApplicationVersion(BLACKSHARK_VERSION);
}

} // namespace

int main(int argc, char **argv)
{
    // The diagnostics and permission rule must also work in a terminal without a display.
    const QByteArray flag = argc > 1 ? QByteArray(argv[1]) : QByteArray{};
    if (flag == "--status" || flag == "--print-udev-rule" || flag == "--version"
        || flag == "--help" || flag == "-h") {
        QCoreApplication app(argc, argv);
        identify();
        return commandLine(app.arguments());
    }

    QApplication app(argc, argv);
    identify();
    app.setDesktopFileName("blackshark-tray");
    app.setQuitOnLastWindowClosed(false);
    QObject::connect(&app, &QApplication::commitDataRequest, &app, [](QSessionManager &manager) {
        manager.setRestartHint(QSessionManager::RestartNever);
    });
    QObject::connect(&app, &QApplication::saveStateRequest, &app, [](QSessionManager &manager) {
        manager.setRestartHint(QSessionManager::RestartNever);
    });
    const bool autoLaunch = app.arguments().contains("--autostart");

    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const auto endpoint = runtime + "/blackshark-tray";
    QLockFile lock(endpoint + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(300)) {
        if (autoLaunch) return 0;
        QLocalSocket socket;
        socket.connectToServer(endpoint);
        if (!socket.waitForConnected(600)) {
            qWarning("Could not contact the existing BlackShark Tray instance.");
            return 1;
        }
        return 0;
    }

    QLocalServer::removeServer(endpoint);
    QLocalServer singleInstance;
    singleInstance.setSocketOptions(QLocalServer::UserAccessOption);
    if (!singleInstance.listen(endpoint)) {
        qWarning("Could not start the BlackShark Tray session socket: %s",
            qPrintable(singleInstance.errorString()));
        return 1;
    }
    Window window(realExecutable());
    QObject::connect(&singleInstance, &QLocalServer::newConnection, &window, [&] {
        while (auto *client = singleInstance.nextPendingConnection())
            client->deleteLater();
        window.showPanel();
    });
    window.launch(autoLaunch);
    return app.exec();
}
