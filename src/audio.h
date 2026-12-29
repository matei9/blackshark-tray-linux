#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <optional>

class QProcess;

namespace audio {
enum class Kind { Playback, Capture };

std::optional<QByteArray> run(const QString &program, const QStringList &arguments);
std::optional<QByteArray> pactl(const QStringList &arguments);
std::optional<QJsonArray> devices(Kind kind);
QString defaultDevice(Kind kind);
bool setDefaultDevice(Kind kind, const QString &name);
QStringList names(const QJsonArray &devices);
QJsonObject blackshark(const QJsonArray &devices, Kind kind);
QByteArray filterConfig(const QJsonObject &args);
void manageFilterChild(QProcess &process);
void stopFilterChild(QProcess &process);
}
