#pragma once

#include <QObject>
#include <QString>
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace headset {

enum class Link { None, Wireless, Wired };
enum class State { Searching, NoDevice, NoAccess, NoReply, Connected };
enum class Control { Sidetone, SidetoneLevel, IdleMinutes, DongleLed, BluetoothDnd };

struct ControlSpec {
    int readRegister;
    int maxValue;
    bool local;
};
std::optional<ControlSpec> controlSpec(Control control);

inline constexpr int minGain = -9;
inline constexpr int maxGain = 6;
inline constexpr int customPreset = 0xff;
inline constexpr std::array frequencies{31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
using Curve = std::array<int, frequencies.size()>;

struct Status {
    State state = State::Searching;
    Link link = Link::None;
    int battery = -1;
    std::optional<bool> charging;
    int preset = -1;
    std::optional<Curve> customCurve;
    bool controlsRead = false;
    std::optional<int> micMuted;
    std::optional<int> sidetone;
    std::optional<int> sidetoneLevel;
    std::optional<int> idleMinutes;
    std::optional<int> dongleLed;
    std::optional<int> bluetoothDnd;
    QString detail;
    QString devicePath;
};

struct Preset { int id; const char *name; };
inline constexpr std::array presets{
    Preset{0x07, "Game"}, Preset{0x09, "Movie"}, Preset{0x08, "Music"},
    Preset{customPreset, "Custom"}, Preset{0x00, "Flat"},
};

using Report = std::array<std::uint8_t, 64>;
Report request(int sequence, Link link, int command, std::span<const std::uint8_t> values = {});
bool isReply(std::span<const std::uint8_t> report, int sequence, int command);
std::array<std::uint8_t, frequencies.size()> encodeCurve(const Curve &curve);
std::optional<Curve> decodeCurve(std::span<const std::uint8_t> bytes);
std::optional<Curve> referenceCurve(int preset);
QString presetName(int preset);
Status probe(bool includeControls = false);
QString linkName(Link link);

class Worker : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

public slots:
    void refresh(bool includeControls);
    void applyPreset(int preset, const QString &path, headset::Link link);
    void saveCustom(const headset::Curve &curve, const QString &path, headset::Link link);
    void writeControl(headset::Control control, int value, const QString &path, headset::Link link);

signals:
    void statusReady(const headset::Status &status);
    void writeFinished(const headset::Status &status, const QString &message, bool success);
};

} // namespace headset

Q_DECLARE_METATYPE(headset::Curve)
Q_DECLARE_METATYPE(headset::Control)
