#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QStringList>

namespace DiagnosticDns {
QJsonObject measure(const QJsonObject &slot, const QStringList &used);
}
