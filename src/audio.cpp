#include "audio.h"

#include <QJsonDocument>
#include <QProcess>
#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>

namespace audio {

std::optional<QByteArray> run(const QString &program, const QStringList &arguments)
{
    QProcess process;
    process.start(program, arguments, QIODevice::ReadOnly);
    if (!process.waitForStarted(400))
        return {};
    if (!process.waitForFinished(900)) {
        process.kill();
        process.waitForFinished(400);
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return {};
    return process.readAllStandardOutput().trimmed();
}

std::optional<QByteArray> pactl(const QStringList &arguments)
{
    return run("pactl", arguments);
}

std::optional<QJsonArray> devices(Kind kind)
{
    const auto data = pactl({"-f", "json", "list", kind == Kind::Playback ? "sinks" : "sources"});
    if (!data) return {};
    const auto content = QJsonDocument::fromJson(*data);
    if (!content.isArray()) return {};
    return content.array();
}

QString defaultDevice(Kind kind)
{
    return QString::fromUtf8(pactl({kind == Kind::Playback ? "get-default-sink" : "get-default-source"})
        .value_or(QByteArray{}));
}

bool setDefaultDevice(Kind kind, const QString &name)
{
    return pactl({kind == Kind::Playback ? "set-default-sink" : "set-default-source", name}).has_value();
}

QStringList names(const QJsonArray &devices)
{
    QStringList list;
    for (const auto device : devices)
        list.append(device.toObject().value("name").toString());
    return list;
}

QJsonObject blackshark(const QJsonArray &devices, Kind kind)
{
    QJsonObject wireless;
    for (const auto entry : devices) {
        const auto device = entry.toObject();
        const auto props = device.value("properties").toObject();
        const auto name = device.value("name").toString();
        if (kind == Kind::Capture && (name.endsWith(".monitor") || device.value("monitor_of_sink").isDouble()))
            continue;
        if (props.value("device.vendor.id").toString().toLower() != "0x1532")
            continue;
        const auto product = props.value("device.product.id").toString().toLower();
        if (product == "0x056e") return device;
        if (product == "0x0565") wireless = device;
    }
    return wireless;
}

QByteArray filterConfig(const QJsonObject &args)
{
    return QByteArray("context.spa-libs = {\n"
        "  audio.convert.* = audioconvert/libspa-audioconvert\n"
        "  support.* = support/libspa-support\n"
        "}\ncontext.modules = [\n"
        "  { name = libpipewire-module-rt flags = [ ifexists nofail ] }\n"
        "  { name = libpipewire-module-protocol-native }\n"
        "  { name = libpipewire-module-client-node }\n"
        "  { name = libpipewire-module-adapter }\n"
        "  { name = libpipewire-module-filter-chain args = ")
        + QJsonDocument(args).toJson(QJsonDocument::Compact) + " }\n]\n";
}

void manageFilterChild(QProcess &process)
{
    process.setStandardOutputFile(QProcess::nullDevice());
    const auto parent = ::getpid();
    process.setChildProcessModifier([parent] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != parent) ::_exit(1);
    });
    QObject::connect(&process, &QProcess::readyReadStandardError, &process, [&process] {
        const auto output = process.readAllStandardError().trimmed();
        if (!output.isEmpty()) qWarning("%s", output.constData());
    });
}

void stopFilterChild(QProcess &process)
{
    if (process.state() == QProcess::NotRunning) return;
    process.terminate();
    if (!process.waitForFinished(800)) {
        process.kill();
        process.waitForFinished(400);
    }
}

} // namespace audio
