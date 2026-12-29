#pragma once

#include <QString>

namespace startup {
QString entryPath();
QString execArgument(QString path);
bool setEnabled(bool enabled, const QString &executable, QString &error);
}
