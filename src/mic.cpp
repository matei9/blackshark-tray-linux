#include "mic.h"
#include "audio.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

namespace mic {
namespace {
constexpr auto kind = audio::Kind::Capture;

Status hardwareState(const QJsonObject &device)
{
    Status status;
    status.target = device.value("name").toString();
    if (status.target.isEmpty()) return status;
    const auto volume = device.value("volume").toObject();
    if (!volume.isEmpty()) {
        const auto item = volume.begin().value().toObject().value("value");
        if (item.isDouble()) status.volume = qRound(item.toDouble() * 100 / 65536);
    }
    if (device.value("mute").isBool()) status.muted = device.value("mute").toBool() ? 1 : 0;
    return status;
}
}

QString pluginDirectory()
{
    const auto dir = QCoreApplication::applicationDirPath();
    for (const auto &candidate : {dir + "/lv2", QDir::cleanPath(dir + "/../lib/lv2")}) {
        if (QFileInfo::exists(candidate + "/blackshark-mic.lv2/blackshark-mic.so"))
            return candidate;
    }
    return {};
}

QByteArray makeConfig(const QString &target, const Effects &effects)
{
    QJsonObject controls{
        {"denoise", qBound(0, effects.denoise, 100) / 100.0},
        {"clarity", qBound(0, effects.clarity, 100) / 100.0},
        {"normalize", qBound(0, effects.normalize, 100) / 100.0},
        {"gate", qBound(-90, effects.gate, -30)},
    };
    constexpr std::array ports{"low", "lowmid", "mid", "presence", "air"};
    for (size_t i = 0; i < ports.size(); ++i)
        controls.insert(ports[i], qBound(-9, effects.eq[i], 9));
    const QJsonObject voice{
        {"type", "lv2"}, {"name", "voice"}, {"plugin", "urn:blackshark-tray:mic"}, {"control", controls},
    };
    const QJsonObject args{
        {"node.description", description},
        {"filter.graph", QJsonObject{{"nodes", QJsonArray{voice}}}},
        {"capture.props", QJsonObject{
            {"node.name", captureName}, {"target.object", target},
            {"node.passive", true}, {"node.dont-fallback", true}, {"node.dont-reconnect", true},
            {"audio.channels", 1}, {"audio.position", QJsonArray{"MONO"}},
        }},
        {"playback.props", QJsonObject{
            {"node.name", sourceName}, {"media.class", "Audio/Source"},
            {"node.virtual", true}, {"priority.session", 1},
            {"audio.channels", 1}, {"audio.position", QJsonArray{"MONO"}},
        }},
    };
    return audio::filterConfig(args);
}

void Worker::initialize()
{
    filter = new QProcess(this);
    audio::manageFilterChild(*filter);
    timer = new QTimer(this);
    timer->setInterval(1500);
    connect(timer, &QTimer::timeout, this, &Worker::refresh);
}

void Worker::watch(bool visible)
{
    watching = visible;
    updateTimer();
    if (watching) refresh();
}

void Worker::configure(bool enabled, const Effects &newEffects)
{
    if (enabled != wanted || newEffects != effects || retryChecks > 0) {
        if (!activeTarget.isEmpty())
            stopFilter(audio::names(audio::devices(kind).value_or(QJsonArray{})));
        wanted = enabled;
        effects = newEffects;
        retryChecks = 0;
    }
    updateTimer();
    if (wanted || watching) refresh();
}

void Worker::updateTimer()
{
    if (wanted || watching) {
        if (!timer->isActive()) timer->start();
    } else {
        timer->stop();
    }
}

void Worker::setLevel(const QString &target, int percent)
{
    if (target.isEmpty() || target != last.target
        || !audio::pactl({"set-source-volume", target, QString::number(qBound(0, percent, 150)) + "%"})) {
        emit actionFailed("Could not change the BlackShark microphone volume.");
        emit changed(last);
    }
    refresh();
}

void Worker::setMuted(const QString &target, bool muted)
{
    if (target.isEmpty() || target != last.target || !audio::pactl({"set-source-mute", target, muted ? "1" : "0"})) {
        emit actionFailed("Could not change the BlackShark microphone mute.");
        emit changed(last);
    }
    refresh();
}

void Worker::stop()
{
    if (timer) timer->stop();
    wanted = false;
    watching = false;
    if (!activeTarget.isEmpty())
        stopFilter(audio::names(audio::devices(kind).value_or(QJsonArray{})));
}

void Worker::publish(Status state)
{
    if (last == state) return;
    last = std::move(state);
    emit changed(last);
}

void Worker::refresh()
{
    const auto sources = audio::devices(kind);
    if (!sources) {
        Status unavailable;
        unavailable.message = "Waiting for PipeWire’s microphone service…";
        publish(unavailable);
        return;
    }
    auto state = hardwareState(audio::blackshark(*sources, kind));
    const auto say = [this, &state](const QString &message) {
        state.message = message;
        publish(state);
    };
    const auto available = audio::names(*sources);
    if (!wanted) {
        say(state.target.isEmpty() ? "No BlackShark USB microphone detected." : "Effects off · Raw microphone");
        return;
    }
    if (!activeTarget.isEmpty() && activeTarget != state.target) {
        stopFilter(available);
        say("Waiting for the BlackShark USB microphone…");
        return;
    }
    if (state.target.isEmpty()) {
        say("Waiting for the BlackShark USB microphone…");
        return;
    }
    if (retryChecks > 0) {
        --retryChecks;
        state.message = last.message;
        publish(state);
        return;
    }
    if (activeTarget.isEmpty()) {
        if (available.contains(sourceName)) {
            say("Waiting for the previous processed microphone to close…");
        } else if (startFilter(state.target)) {
            say("Starting microphone effects…");
        } else {
            retryChecks = 5;
            say("Could not start effects. Check PipeWire, rnnoise and speexdsp.");
        }
        return;
    }
    if (filter->state() == QProcess::NotRunning || (!available.contains(sourceName) && ++startupChecks > 6)) {
        stopFilter(available);
        retryChecks = 5;
        say("Could not start effects. Check PipeWire, rnnoise and speexdsp.");
        return;
    }
    if (!available.contains(sourceName)) return;
    if (!selected) {
        const auto oldDefault = audio::defaultDevice(kind);
        if (oldDefault != sourceName) previousDefault = oldDefault;
        selected = audio::setDefaultDevice(kind, sourceName);
    }
    say(audio::defaultDevice(kind) == sourceName
        ? "Active · BlackShark Mic (Processed) is the default input."
        : "Ready · Select BlackShark Mic (Processed) in your recording app.");
}

bool Worker::startFilter(const QString &target)
{
    const auto plugins = pluginDirectory();
    if (plugins.isEmpty() || QStandardPaths::findExecutable("pipewire").isEmpty())
        return false;
    const auto config = makeConfig(target, effects);
    QSaveFile file(directory.filePath("blackshark-mic.conf"));
    if (!directory.isValid() || !file.open(QIODevice::WriteOnly)
        || file.write(config) != config.size() || !file.commit())
        return false;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LV2_PATH", plugins);
    filter->setProcessEnvironment(environment);
    activeTarget = target;
    startupChecks = 0;
    filter->start("pipewire", {"-c", file.fileName()});
    return true;
}

void Worker::stopFilter(const QStringList &sources)
{
    if (audio::defaultDevice(kind) == sourceName) {
        const auto restore = sources.contains(previousDefault) ? previousDefault : activeTarget;
        if (sources.contains(restore)) audio::setDefaultDevice(kind, restore);
    }
    audio::stopFilterChild(*filter);
    activeTarget.clear();
    previousDefault.clear();
    selected = false;
}

} // namespace mic
