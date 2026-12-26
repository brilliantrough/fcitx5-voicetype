#pragma once
#include <QString>
namespace vt {
// Empty on successful handoff, otherwise a message for the update dialog.
QString launchUpdate(const QString &downloadedFilePath,
                     const QString &safeName);
} // namespace vt
