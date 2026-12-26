#pragma once
#include <QString>
namespace vt {
// Empty on successful handoff, otherwise a message for the update dialog.
#ifdef Q_OS_WIN
QString launchWindowsUpdate(const QString &downloadedFilePath,
                            const QString &safeName);
#else
QString launchLinuxUpdate(const QString &downloadedFilePath,
                          const QString &safeName);
#endif
} // namespace vt
