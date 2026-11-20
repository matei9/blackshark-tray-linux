#include "headset.h"
#include "audio.h"
#include "mic.h"
#include "spatial.h"
#include "startup.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

namespace {

void check(bool passed, const char *message)
{
    if (passed) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}

void protocol()
{
    using enum headset::Link;
    const auto request = headset::request(0x60, Wireless, 0x21);
    check(request[0] == 2 && request[2] == 0x60 && request[6] == 4
        && request[9] == 0x80 && request[10] == 0x21 && request[12] == 0 && request[62] == 0xc7,
        "Wireless battery GET does not match the known frame.");
    const auto wired = headset::request(0x65, Wired, 0x2a);
    check(wired[9] == 0 && wired[10] == 0x2a && wired[62] == (2 ^ 0x65 ^ 4 ^ 0x2a),
        "Wired charging GET does not use the wired domain.");
    const auto preset = headset::request(0x7f, Wired, 0x93, std::array<std::uint8_t, 1>{0});
    check(preset[6] == 5 && preset[12] == 1 && preset[13] == 0,
        "Flat preset (zero value) must still have one payload byte.");

    auto reply = request;
    reply[8] = 0x80;
    reply[11] = 1;
    reply[12] = 1;
    reply[13] = 87;
    reply[62] ^= 0x80 ^ 87 ^ 2;
    check(headset::isReply(reply, 0x60, 0x21), "Valid payload-only checksum was rejected.");
    reply[62] ^= 2;
    check(headset::isReply(reply, 0x60, 0x21), "Valid report-inclusive checksum was rejected.");
    check(!headset::isReply(reply, 0x61, 0x21) && !headset::isReply(reply, 0x60, 0x2a)
        && !headset::isReply(std::span(reply).first(63), 0x60, 0x21),
        "Unrelated or truncated report was accepted.");
    reply[13] ^= 1;
    check(!headset::isReply(reply, 0x60, 0x21), "Bad checksum was accepted.");
}

void customEq()
{
    const headset::Curve gains{1, 2, 3, 4, 5, 6, -1, -2, -3, -9};
    const std::array<std::uint8_t, 10> expectedWrites{0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x04, 0x03, 0x02, 0xfc};
    const std::array<std::uint8_t, 10> readback{0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0xff, 0xfe, 0xfd, 0xf7};
    const auto bytes = headset::encodeCurve(gains);
    check(bytes == expectedWrites, "Custom EQ wire bytes do not match the hardware capture.");
    check(headset::decodeCurve(readback) == gains, "Custom EQ signed readback decoded incorrectly.");
    check(!headset::decodeCurve(std::span(readback).first(9)), "A short Custom EQ reply was accepted.");
    auto invalid = readback;
    invalid[0] = 0x7f;
    check(!headset::decodeCurve(invalid), "An out-of-range Custom EQ reply was accepted.");
    const auto frame = headset::request(0x7f, headset::Link::Wireless, 0x95, bytes);
    check(frame[6] == 14 && frame[9] == 0x80 && frame[10] == 0x95 && frame[12] == 10
        && std::equal(bytes.begin(), bytes.end(), frame.begin() + 13), "Bad ten-band Custom EQ write frame.");
    check(headset::presetName(0x07) == "Game" && headset::presetName(0x08) == "Music"
        && headset::presetName(0x09) == "Movie" && headset::presetName(0xff) == "Custom",
        "SmartSwitch preset IDs do not match.");
}

void microphoneAndPower()
{
    const auto timer = headset::controlSpec(headset::Control::IdleMinutes);
    const auto led = headset::controlSpec(headset::Control::DongleLed);
    const auto sidetone = headset::controlSpec(headset::Control::SidetoneLevel);
    check(timer && timer->readRegister == 0x2c && timer->maxValue == 255 && !timer->local,
        "Wrong headset shutoff timer register.");
    check(led && led->readRegister == 0x66 && led->maxValue == 3 && led->local,
        "Dongle LED must address the receiver, not the RF headset.");
    check(sidetone && sidetone->readRegister == 0x19 && sidetone->maxValue == 15,
        "Wrong hardware sidetone level register.");
    mic::Effects effects{75, 40, 30, -55, {1, 0, -2, 3, 0}};
    const auto config = mic::makeConfig("blackshark_test_input", effects);
    check(config.contains("\"target.object\":\"blackshark_test_input\"")
        && config.contains("\"media.class\":\"Audio/Source\"")
        && config.contains("\"node.dont-fallback\":true")
        && config.contains("\"node.passive\":true"),
        "The mic processor must never fall back to another microphone.");
    check(config.contains("\"plugin\":\"urn:blackshark-tray:mic\"")
        && config.contains("\"denoise\":0.75") && config.contains("\"gate\":-55")
        && config.contains("\"presence\":3"), "Mic settings were not passed to the plugin.");
}

void autostart()
{
    QTemporaryDir config;
    check(config.isValid(), "Could not make test configuration directory.");
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    const auto entry = startup::entryPath();
    check(entry.startsWith(config.path() + "/"), "Autostart test not isolated.");
    check(startup::execArgument("/home/test/folder with spaces/$100%.AppImage")
        == R"("/home/test/folder with spaces/\\$100%%.AppImage")", "Exec path escaping failed.");
    const auto executable = config.filePath("App Image 100%.AppImage");
    QFile stub(executable);
    check(stub.open(QIODevice::WriteOnly) && stub.setPermissions(
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner), "Could not make test app.");
    stub.close();
    QString error;
    check(!startup::setEnabled(true, executable + "-missing", error), "Missing executable accepted.");
    check(startup::setEnabled(true, executable, error), "Could not enable test autostart.");
    QFile desktop(entry);
    check(desktop.open(QIODevice::ReadOnly), "Autostart entry missing.");
    check(desktop.readAll().contains(("Exec=" + startup::execArgument(executable)
        + " --autostart\n").toUtf8()), "Autostart entry does not use the stable executable path.");
    desktop.close();
    check(startup::setEnabled(false, executable, error) && !QFileInfo::exists(entry),
        "Could not disable test autostart.");
}

void spatialConfig()
{
    const auto config = spatial::makeConfig("alsa_headset", "/some test/hrtf.sofa");
    check(config.contains("\"target.object\":\"alsa_headset\""), "Output target missing.");
    check(config.contains("\"node.dont-fallback\":true"), "Output could fall back to a different device.");
    check(config.count("\"type\":\"sofa\"") == 4 && config.contains("\"audio.channels\":8")
        && config.contains("\"audio.channels\":2") && config.contains("/some test/hrtf.sofa"),
        "7.1 input or binaural output configuration is incomplete.");
    check(config.contains("\"audio.position\":[\"FL\",\"FR\",\"FC\",\"LFE\",\"RL\",\"RR\",\"SL\",\"SR\"]")
        && config.contains("\"inputs\":[\"frontL:In\",\"frontR:In\",\"dialogue:In\",\"sub:In\",")
        && config.contains("\"channelmix.upmix\":false"),
        "Stereo and dialogue must stay dry and should not be upmixed.");
    check(config.count("\"Gain 1\":1,") == 2
        && config.count("\"output\":\"peakGain:Out\"") == 2
        && config.contains("\"control\":{\"Max\":100,\"Min\":1}"),
        "Spatial needs unity front gain and one shared peak guard for both ears.");
}

int spatialLifecycle(QCoreApplication &app)
{
    // Live smoke test; use separate PipeWire and Pulse sockets, never the desktop defaults.
    check(!qEnvironmentVariableIsEmpty("PIPEWIRE_RUNTIME_DIR")
        && !qEnvironmentVariableIsEmpty("PULSE_SERVER"), "Isolate the audio servers first.");
    const auto getDefault = [] {
        QProcess process;
        process.start("pactl", {"get-default-sink"});
        return process.waitForFinished(2500) ? process.readAllStandardOutput().trimmed() : QByteArray{};
    };
    const auto initial = getDefault();
    check(initial == "blackshark_fixture", "Set the fixture sink as the isolated audio default.");
    spatial::Worker worker;
    worker.initialize();
    bool active = false;
    QObject::connect(&worker, &spatial::Worker::stateChanged, &app, [&](const QString &state) {
        qInfo("%s", qPrintable(state));
        if (!state.startsWith("Active") || active)
            return;
        active = true;
        check(getDefault() == spatial::sinkName, "Active spatial sink was not selected.");
        QTimer::singleShot(1000, &app, [&] {
            worker.setEnabled(false);
            check(getDefault() == initial, "Disabling spatial audio did not restore the previous sink.");
            QProcess process;
            process.start("pactl", {"list", "short", "sinks"});
            check(process.waitForFinished(2500)
                && !process.readAllStandardOutput().contains(spatial::sinkName), "Spatial sink was not removed.");
            app.quit();
        });
    });
    QTimer::singleShot(0, &app, [&] { worker.setEnabled(true); });
    QTimer::singleShot(14000, &app, [&] { worker.stop(); app.exit(1); });
    return app.exec();
}

int micLifecycle(QCoreApplication &app)
{
    check(!qEnvironmentVariableIsEmpty("PIPEWIRE_RUNTIME_DIR")
        && !qEnvironmentVariableIsEmpty("PULSE_SERVER"), "Isolate the audio servers first.");
    constexpr auto input = audio::Kind::Capture;
    const auto initial = audio::defaultDevice(input);
    check(initial == "blackshark_other_input", "Set the default to the isolated alternate microphone.");
    const auto sources = audio::devices(input);
    check(sources && audio::blackshark(*sources, input).value("name").toString() == "blackshark_fixture",
        "The isolated fixture needs BlackShark USB properties.");
    mic::Worker worker;
    worker.initialize();
    bool active = false;
    QObject::connect(&worker, &mic::Worker::actionFailed, &app, [&](const QString &message) {
        std::fprintf(stderr, "%s\n", qPrintable(message));
        app.exit(1);
    });
    QObject::connect(&worker, &mic::Worker::changed, &app, [&](const mic::Status &status) {
        std::printf("%s\n", qPrintable(status.message));
        if (active || !status.message.startsWith("Active")) return;
        active = true;
        QTimer::singleShot(0, &app, [&, target = status.target] {
            check(audio::defaultDevice(input) == mic::sourceName, "Processed microphone is not default.");
            worker.setLevel(target, 63);
            worker.setMuted(target, true);
            const auto raw = audio::pactl({"get-source-mute", target});
            const auto gain = audio::pactl({"get-source-volume", target});
            check(raw && raw->contains("yes") && gain && gain->contains("63%"), "Raw input volume or mute failed.");
            worker.configure(false, {});
            check(audio::defaultDevice(input) == initial, "Disabling processing did not restore the previous mic.");
            check(!audio::names(audio::devices(input).value_or(QJsonArray{})).contains(mic::sourceName),
                "Processed microphone was not removed.");
            app.quit();
        });
    });
    QTimer::singleShot(0, &app, [&] { worker.configure(true, {}); });
    QTimer::singleShot(14000, &app, [&] { worker.stop(); app.exit(1); });
    return app.exec();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 4 && args[1] == "--spatial-config") {
        const auto config = spatial::makeConfig(args[2], args[3]);
        return std::fwrite(config.constData(), 1, config.size(), stdout) == size_t(config.size()) ? 0 : 1;
    }
    if (args.size() == 3 && args[1] == "--mic-config") {
        const auto config = mic::makeConfig(args[2], {});
        return std::fwrite(config.constData(), 1, config.size(), stdout) == size_t(config.size()) ? 0 : 1;
    }
    if (args.size() == 2 && args[1] == "--spatial-lifecycle")
        return spatialLifecycle(app);
    if (args.size() == 2 && args[1] == "--mic-lifecycle")
        return micLifecycle(app);
    protocol();
    customEq();
    microphoneAndPower();
    autostart();
    spatialConfig();
}
