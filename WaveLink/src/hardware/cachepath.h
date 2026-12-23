#pragma once
#include <QString>

namespace CachePath {
QString defaultDirectory();
QString directoryError(const QString &path);
QString writeError(const QString &path, const QString &detail);
QString prepareRecording(const QString &base);
}
