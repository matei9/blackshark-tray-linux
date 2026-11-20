#include "startup.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace startup {

QString entryPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + "/autostart/blackshark-tray.desktop";
}

QString execArgument(QString path)
{
    // Escape first for Exec's quoting grammar, then for the key file string parser.
    path.replace('%', "%%");
    QString quoted;
    for (const auto ch : path) {
        if (ch == '\\' || ch == '"' || ch == '$' || ch == '`')
            quoted += '\\';
        quoted += ch;
    }
    quoted.replace("\\", "\\\\");
    return '"' + quoted + '"';
}

bool setEnabled(bool enabled, const QString &executable, QString &error)
{
    const auto path = entryPath();
    if (!enabled) {
        QFile entry(path);
        if (!entry.exists() || entry.remove())
            return true;
        error = entry.errorString();
        return false;
    }
    if (!QFileInfo(executable).isExecutable() || executable.contains('\n') || executable.contains('\r')) {
        error = "Move the app to a permanent, executable location before enabling login launch.";
        return false;
    }
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        error = "Could not create the desktop autostart directory.";
        return false;
    }
    QSaveFile entry(path);
    const auto data = (QString("[Desktop Entry]\nType=Application\nName=BlackShark Tray\n"
        "Comment=Monitor your BlackShark headset battery\nTerminal=false\nExec=")
        + execArgument(executable) + " --autostart\n").toUtf8();
    if (!entry.open(QIODevice::WriteOnly) || entry.write(data) != data.size() || !entry.commit()) {
        error = entry.errorString();
        return false;
    }
    return true;
}

} // namespace startup
