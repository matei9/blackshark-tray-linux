#include "spatial.h"
#include "audio.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <array>

namespace spatial {
namespace {

constexpr auto kind = audio::Kind::Playback;

} // namespace

QByteArray makeConfig(const QString &target, const QString &sofa)
{
    struct Surround { const char *name; int azimuth; };
    constexpr std::array surrounds{
        Surround{"RL", 150}, Surround{"RR", 210}, Surround{"SL", 90}, Surround{"SR", 270},
    };
    QJsonArray nodes, links, inputs{"frontL:In", "frontR:In", "dialogue:In", "sub:In"};
    QJsonArray positions{"FL", "FR", "FC", "LFE"};
    const auto builtin = [&nodes](const QString &name, const QString &label, const QJsonObject &control = {}) {
        QJsonObject node{{"type", "builtin"}, {"label", label}, {"name", name}};
        if (!control.isEmpty()) node.insert("control", control);
        nodes.append(node);
    };
    const auto link = [&links](const QString &output, const QString &input) {
        links.append(QJsonObject{{"output", output}, {"input", input}});
    };

    // Keep the front image neutral: regular stereo uses these dry paths only.
    for (const auto name : {"frontL", "frontR", "dialogue"})
        builtin(name, "copy");
    builtin("sub", "bq_lowpass", {{"Freq", 120}, {"Q", 0.707}});
    for (const auto &ch : surrounds) {
        const auto node = QString("sp") + ch.name;
        nodes.append(QJsonObject{
            {"type", "sofa"}, {"label", "spatializer"}, {"name", node},
            {"config", QJsonObject{{"filename", sofa}, {"gain", 0.50}}},
            {"control", QJsonObject{{"Azimuth", ch.azimuth}, {"Elevation", 0}, {"Radius", 1.4}}},
        });
        inputs.append(node + ":In");
        positions.append(ch.name);
        const QString number = QString::number(positions.size() - 4);
        link(node + ":Out L", "surroundL:In " + number);
        link(node + ":Out R", "surroundR:In " + number);
    }
    for (const auto &ear : {QStringLiteral("L"), QStringLiteral("R")}) {
        builtin("surround" + ear, "mixer");
        // Mild common compensation for the KEMAR set, applied only to the wet
        // buses. Identical filtering on both ears preserves directional cues.
        builtin("warmth" + ear, "bq_lowshelf", {{"Freq", 550}, {"Q", 0.707}, {"Gain", 6}});
        builtin("presence" + ear, "bq_peaking", {{"Freq", 2600}, {"Q", 0.9}, {"Gain", -5}});
        // Match regular stereo at 100% and preserve the relative surround mix.
        builtin("mix" + ear, "mixer", {{"Gain 1", 1.0}, {"Gain 2", 0.48 / 0.68},
            {"Gain 3", 0.22 / 0.68}, {"Gain 4", 1.0 / 0.68}});
        builtin("level" + ear, "abs");
        builtin("output" + ear, "mult");
        link("surround" + ear + ":Out", "warmth" + ear + ":In");
        link("warmth" + ear + ":Out", "presence" + ear + ":In");
        link("front" + ear + ":Out", "mix" + ear + ":In 1");
        link("dialogue:Out", "mix" + ear + ":In 2");
        link("sub:Out", "mix" + ear + ":In 3");
        link("presence" + ear + ":Out", "mix" + ear + ":In 4");
        link("mix" + ear + ":Out", "level" + ear + ":In");
        link("mix" + ear + ":Out", "output" + ear + ":In 1");
        link("peakGain:Out", "output" + ear + ":In 2");
    }
    // Both ears share 1 / max(1, |left|, |right|). It is exactly unity
    // below full scale and preserves the stereo balance on summed peaks.
    builtin("peak", "max");
    builtin("aboveUnity", "clamp", {{"Min", 1}, {"Max", 100}});
    builtin("peakGain", "recip");
    link("levelL:Out", "peak:In 1");
    link("levelR:Out", "peak:In 2");
    link("peak:Out", "aboveUnity:In");
    link("aboveUnity:Out", "peakGain:In");
    const QJsonObject args{
        {"node.description", "BlackShark Spatial (7.1)"},
        {"filter.graph", QJsonObject{{"nodes", nodes}, {"links", links}, {"inputs", inputs},
            {"outputs", QJsonArray{"outputL:Out", "outputR:Out"}}}},
        {"capture.props", QJsonObject{
            {"node.name", sinkName}, {"media.class", "Audio/Sink"},
            {"node.virtual", true}, {"priority.session", 1},
            {"audio.channels", 8}, {"audio.position", positions},
            {"channelmix.upmix", false},
        }},
        {"playback.props", QJsonObject{
            {"node.name", playbackName}, {"target.object", target},
            {"node.passive", true}, {"node.dont-fallback", true}, {"node.dont-reconnect", true},
            {"audio.channels", 2}, {"audio.position", QJsonArray{"FL", "FR"}},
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

void Worker::setEnabled(bool enabled)
{
    wanted = enabled;
    if (enabled) {
        retryChecks = 0;
        timer->start();
        refresh();
    } else {
        stop();
        publish("Off · Stereo playback");
    }
}

void Worker::stop()
{
    if (timer) timer->stop();
    wanted = false;
    if (!activeTarget.isEmpty())
        stopFilter(audio::names(audio::devices(kind).value_or(QJsonArray{})));
}

void Worker::publish(const QString &message)
{
    if (message == lastMessage) return;
    lastMessage = message;
    emit stateChanged(message);
}

void Worker::refresh()
{
    if (!wanted) return;
    const auto sofa = QString("/usr/share/libmysofa/default.sofa");
    if (QStandardPaths::findExecutable("pipewire").isEmpty()
        || QStandardPaths::findExecutable("pactl").isEmpty()
        || !QFileInfo::exists(sofa)) {
        publish("Spatial audio needs pipewire-audio, pipewire-pulse, libpulse and libmysofa.");
        return;
    }

    const auto sinks = audio::devices(kind);
    if (!sinks) {
        publish("Waiting for PipeWire’s audio service…");
        return;
    }
    const auto available = audio::names(*sinks);
    const auto target = audio::blackshark(*sinks, kind).value("name").toString();
    if (!activeTarget.isEmpty() && activeTarget != target) {
        stopFilter(available);
        // Let WirePlumber finish removing the old sink before reusing its name.
        return;
    }
    if (target.isEmpty()) {
        publish("Waiting for the headset’s USB audio output…");
        return;
    }
    if (retryChecks > 0) {
        --retryChecks;
        return;
    }
    if (activeTarget.isEmpty()) {
        if (!available.contains(sinkName))
            startFilter(target, sofa);
        else
            publish("Waiting for the previous spatial output to close…");
        return;
    }
    if (filter->state() == QProcess::NotRunning || ++startupChecks > 7) {
        if (filter->state() == QProcess::NotRunning || !available.contains(sinkName)) {
            stopFilter(available);
            retryChecks = 4;
            publish("PipeWire could not start spatial audio. See terminal output for details.");
            return;
        }
        startupChecks = 7;
    }
    if (!available.contains(sinkName)) return;
    if (!activated) {
        const auto oldDefault = audio::defaultDevice(kind);
        previousDefault = oldDefault == sinkName ? QString() : oldDefault;
        if (!audio::setDefaultDevice(kind, sinkName)) {
            publish("Spatial output exists, but could not be selected as default.");
            return;
        }
        activated = true;
    }
    publish(audio::defaultDevice(kind) == sinkName
        ? "Active · BlackShark Spatial (7.1)"
        : "Ready · Select BlackShark Spatial (7.1) in sound settings");
}

void Worker::startFilter(const QString &target, const QString &sofa)
{
    const auto config = makeConfig(target, sofa);
    QSaveFile file(directory.filePath("blackshark-spatial.conf"));
    if (!directory.isValid() || !file.open(QIODevice::WriteOnly)
        || file.write(config) != config.size() || !file.commit()) {
        publish("Could not write the temporary PipeWire configuration.");
        return;
    }
    activeTarget = target;
    startupChecks = 0;
    filter->start("pipewire", {"-c", file.fileName()});
    publish("Starting PipeWire spatial audio…");
}

void Worker::stopFilter(const QStringList &knownSinks)
{
    if (audio::defaultDevice(kind) == sinkName) {
        const QString restore = knownSinks.contains(previousDefault) ? previousDefault : activeTarget;
        if (knownSinks.contains(restore))
            audio::setDefaultDevice(kind, restore);
    }
    audio::stopFilterChild(*filter);
    activeTarget.clear();
    previousDefault.clear();
    activated = false;
}

} // namespace spatial
