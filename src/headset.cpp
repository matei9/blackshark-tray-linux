#include "headset.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QStringList>
#include <QThread>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

namespace headset {
namespace {

constexpr int batteryCommand = 0x21;
constexpr int chargingCommand = 0x2a;
constexpr int presetCommand = 0x13;
constexpr int setPresetCommand = 0x93;
constexpr int readCurveCommand = 0x15;
constexpr int writeCurveCommand = 0x95;
constexpr int eqEnabledCommand = 0x1e;
constexpr int setEqEnabledCommand = 0x9e;
constexpr int reportId = 0x02;

struct Device {
    QString path;
    Link link;
    int priority;
};

std::uint8_t payloadXor(std::span<const std::uint8_t> bytes)
{
    std::uint8_t sum = 0;
    for (auto byte : bytes.subspan(1, 61))
        sum ^= byte;
    return sum;
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QList<Device> devices()
{
    QDir sys("/sys/class/hidraw");
    QList<Device> found;
    for (const auto &name : sys.entryList({"hidraw*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto base = sys.filePath(name + "/device/");
        auto properties = readFile(base + "uevent").split('\n');
        Link link = Link::None;
        if (properties.contains("HID_ID=0003:00001532:0000056E"))
            link = Link::Wired;
        else if (properties.contains("HID_ID=0003:00001532:00000565"))
            link = Link::Wireless;
        else
            continue;

        const auto descriptor = readFile(base + "report_descriptor");
        const int primary = descriptor.indexOf(QByteArray::fromHex("0614ff0901a101"));
        const int fallback = descriptor.indexOf(QByteArray::fromHex("0600ff0901a101"));
        const int collection = primary >= 0 ? primary : fallback;
        if (collection < 0 || descriptor.indexOf(QByteArray::fromHex("8502"), collection) < 0)
            continue;
        found.append({"/dev/" + name, link,
            (link == Link::Wired ? 0 : 2) + (primary >= 0 ? 0 : 1)});
    }
    std::stable_sort(found.begin(), found.end(), [](const Device &a, const Device &b) {
        return a.priority < b.priority;
    });
    return found;
}

class Transport {
public:
    explicit Transport(const Device &d)
        : fd(::open(QFile::encodeName(d.path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC)),
          openError(fd < 0 ? errno : 0), link(d.link) {}
    ~Transport() { if (fd >= 0) ::close(fd); }
    Transport(const Transport &) = delete;
    Transport &operator=(const Transport &) = delete;

    const int fd;
    const int openError;

    std::optional<int> get(int opcode, bool local = false)
    {
        const auto reply = transact(opcode, {}, local);
        if (!reply || (*reply)[12] < 1)
            return {};
        return (*reply)[13];
    }

    std::optional<Curve> readCurve()
    {
        const auto reply = transact(readCurveCommand);
        if (!reply) return {};
        return decodeCurve(std::span(*reply).subspan(13, (*reply)[12]));
    }

    bool set(int opcode, int value, bool local = false)
    {
        return transact(opcode, std::array{std::uint8_t(value)}, local).has_value();
    }

    bool set(int opcode, std::span<const std::uint8_t> values)
    {
        return transact(opcode, values).has_value();
    }

private:
    std::optional<Report> transact(int opcode, std::span<const std::uint8_t> values = {}, bool local = false)
    {
        static thread_local int counter = 0;
        const int sequence = 0x60 | (counter++ & 0x1f);
        counter &= 0x1f;
        const auto command = request(sequence, local ? Link::Wired : link, opcode, values);
        if (::write(fd, command.data(), command.size()) != ssize_t(command.size()))
            return {};

        QElapsedTimer time;
        time.start();
        const int timeout = values.empty() ? 550 : 800;
        std::array<std::uint8_t, 256> input;
        while (time.elapsed() < timeout) {
            pollfd event{fd, POLLIN, 0};
            const auto ready = ::poll(&event, 1, qMax(0, timeout - int(time.elapsed())));
            if (ready < 0 && errno == EINTR)
                continue;
            if (ready <= 0 || !(event.revents & POLLIN))
                return {};
            const auto n = ::read(fd, input.data(), input.size());
            if (n < 0 && (errno == EINTR || errno == EAGAIN))
                continue;
            if (n <= 0)
                return {};
            const auto bytes = std::span(input).first(size_t(n));
            if (isReply(bytes, sequence, opcode)) {
                Report reply;
                std::copy(bytes.begin(), bytes.end(), reply.begin());
                return reply;
            }
        }
        return {};
    }

    Link link;
};

} // namespace

Report request(int sequence, Link link, int command, std::span<const std::uint8_t> values)
{
    Report frame{};
    const auto count = qMin<size_t>(values.size(), 48);
    frame[0] = reportId;
    frame[2] = sequence;
    frame[6] = 4 + count;
    frame[9] = link == Link::Wireless ? 0x80 : 0x00;
    frame[10] = command;
    frame[12] = count;
    std::copy_n(values.begin(), count, frame.begin() + 13);
    frame[62] = payloadXor(frame) ^ reportId;
    return frame;
}

bool isReply(std::span<const std::uint8_t> report, int sequence, int command)
{
    if (report.size() != 64 || report[0] != reportId || (report[2] & 0x1f) != (sequence & 0x1f)
        || report[10] != command || report[11] != 1 || report[12] > 48)
        return false;
    const auto sum = payloadXor(report);
    return report[62] == sum || report[62] == (sum ^ reportId);
}

std::array<std::uint8_t, frequencies.size()> encodeCurve(const Curve &curve)
{
    std::array<std::uint8_t, frequencies.size()> values;
    std::transform(curve.begin(), curve.end(), values.begin(), [](int gain) {
        return std::uint8_t(std::clamp(gain, minGain, maxGain) + 5);
    });
    return values;
}

std::optional<Curve> decodeCurve(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < frequencies.size()) return {};
    Curve curve;
    for (size_t i = 0; i < curve.size(); ++i) {
        const int gain = bytes[i] < 128 ? bytes[i] : int(bytes[i]) - 256;
        if (gain < minGain || gain > maxGain) return {};
        curve[i] = gain;
    }
    return curve;
}

std::optional<Curve> referenceCurve(int preset)
{
    // Display approximations only. Factory presets themselves are always selected in ROM.
    switch (preset) {
    case 0x00: return Curve{};
    case 0x07: return Curve{-8, -6, -4, -4, 3, 4, -3, -4, -4, -4};
    case 0x09: return Curve{4, 2, 0, -2, 0, 2, 4, 3, 2, 1};
    case 0x08: return Curve{3, 2, 1, 0, 0, 0, 1, 2, 3, 2};
    default: return {};
    }
}

QString presetName(int preset)
{
    for (const auto &entry : presets)
        if (entry.id == preset) return QString::fromLatin1(entry.name);
    return {};
}

QString linkName(Link link)
{
    if (link == Link::Wired) return "USB-C wired";
    if (link == Link::Wireless) return "2.4 GHz wireless";
    return "Not connected";
}

std::optional<ControlSpec> controlSpec(Control control)
{
    switch (control) {
    case Control::Sidetone: return ControlSpec{0x18, 1, false};
    case Control::SidetoneLevel: return ControlSpec{0x19, 15, false};
    case Control::IdleMinutes: return ControlSpec{0x2c, 255, false};
    case Control::DongleLed: return ControlSpec{0x66, 3, true};
    case Control::BluetoothDnd: return ControlSpec{0x27, 1, false};
    }
    return {};
}

Status probe(bool includeControls)
{
    Status result;
    result.state = State::NoDevice;
    result.detail = "Plug in the 2.4 GHz receiver or a USB-C data cable.";
    bool denied = false;

    for (const auto &device : devices()) {
        Transport transport(device);
        if (transport.fd < 0) {
            if (transport.openError == EACCES || transport.openError == EPERM) {
                if (!denied) {
                    denied = true;
                    result.state = State::NoAccess;
                    result.link = device.link;
                    result.detail = "Linux blocked access to " + device.path
                        + ". Install the included udev rule, then reconnect the headset.";
                }
            } else if (result.state == State::NoDevice) {
                result.state = State::NoReply;
                result.link = device.link;
                result.detail = "Could not open " + device.path + ": "
                    + QString::fromLocal8Bit(std::strerror(transport.openError));
            }
            continue;
        }
        const auto battery = transport.get(batteryCommand);
        if (battery && *battery <= 100) {
            result.state = State::Connected;
            result.link = device.link;
            result.devicePath = device.path;
            result.detail.clear();
            result.battery = *battery;
            if (const auto charging = transport.get(chargingCommand))
                result.charging = *charging != 0;
            result.preset = transport.get(presetCommand).value_or(-1);
            if (result.preset == customPreset)
                result.customCurve = transport.readCurve();
            if (includeControls) {
                result.controlsRead = true;
                const auto read = [&transport](Control control) -> std::optional<int> {
                    const auto spec = *controlSpec(control);
                    const auto value = transport.get(spec.readRegister, spec.local);
                    return value && *value <= spec.maxValue ? value : std::nullopt;
                };
                result.micMuted = transport.get(0x55);
                result.sidetone = read(Control::Sidetone);
                result.sidetoneLevel = read(Control::SidetoneLevel);
                result.idleMinutes = read(Control::IdleMinutes);
                if (device.link == Link::Wireless) {
                    result.dongleLed = read(Control::DongleLed);
                    result.bluetoothDnd = read(Control::BluetoothDnd);
                }
            }
            return result;
        }
        if (result.state == State::NoDevice) {
            result.state = State::NoReply;
            result.link = device.link;
            result.detail = "No reply from the headset. Check that it is powered on and in range.";
        }
    }
    return result;
}

void Worker::refresh(bool includeControls)
{
    emit statusReady(probe(includeControls));
}

void Worker::applyPreset(int preset, const QString &path, Link link)
{
    QString message = "The headset changed or disconnected. Try again.";
    bool success = false;
    if (std::any_of(presets.begin(), presets.end(), [preset](auto p) { return p.id == preset; })) {
        for (const auto &device : devices()) {
            if (device.path != path || device.link != link)
                continue;
            Transport transport(device);
            if (transport.fd >= 0) {
                message = "The headset did not confirm the EQ change.";
                if (transport.set(setPresetCommand, preset)) {
                    const bool eqReady = preset == 0 || transport.get(eqEnabledCommand) == 1
                        || transport.set(setEqEnabledCommand, 1);
                    if (eqReady && transport.get(presetCommand) == preset) {
                        success = true;
                        message = "Headset EQ set to " + presetName(preset) + ".";
                    }
                }
            }
            break;
        }
    }
    emit writeFinished(probe(), message, success);
}

void Worker::saveCustom(const Curve &curve, const QString &path, Link link)
{
    QString message = "The headset changed or disconnected. Your edits are still here.";
    bool success = false;
    for (const auto &device : devices()) {
        if (device.path != path || device.link != link) continue;
        Transport transport(device);
        if (transport.fd < 0) break;
        message = "Could not confirm the Custom EQ write. Your edits are still here.";
        if (transport.set(setEqEnabledCommand, 1)
            && transport.set(setPresetCommand, customPreset)
            && transport.set(writeCurveCommand, encodeCurve(curve))) {
            QThread::msleep(40); // Commit the onboard curve before re-latching the slot.
            if (transport.set(setPresetCommand, customPreset)
                && transport.get(presetCommand) == customPreset
                && transport.readCurve() == curve) {
                success = true;
                message = "Custom EQ saved to the headset and selected.";
            }
        }
        break;
    }
    emit writeFinished(probe(), message, success);
}

void Worker::writeControl(Control control, int value, const QString &path, Link link)
{
    QString message = "The headset changed or disconnected. Try again.";
    bool success = false;
    const auto spec = controlSpec(control);
    if (!spec || value < 0 || value > spec->maxValue
        || ((control == Control::DongleLed || control == Control::BluetoothDnd) && link != Link::Wireless)) {
        emit writeFinished(probe(true), "That setting is not available in this mode.", false);
        return;
    }
    for (const auto &device : devices()) {
        if (device.path != path || device.link != link) continue;
        Transport transport(device);
        if (transport.fd < 0) break;
        success = transport.set(spec->readRegister | 0x80, value, spec->local)
            && transport.get(spec->readRegister, spec->local) == value;
        message = success ? "Setting saved to the headset."
            : "The headset did not confirm the change.";
        break;
    }
    emit writeFinished(probe(true), message, success);
}

} // namespace headset
