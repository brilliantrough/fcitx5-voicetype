#pragma once
#include "config_models.h"
#include <optional>

namespace vt {
bool hasActiveProfile(const QString &dir);
std::optional<bool> readPolishEnabled(const QString &dir);
bool togglePolishEnabled(const QString &dir, bool enabled, QString &error);
QList<QuickProfileItem> readQuickProfiles(const QString &voiceConfigDir);
bool switchActivePolishProfile(const QString &voiceConfigDir,
                               const QString &profileId, QString &error);
std::optional<bool> readWordBookEnabled(const QString &voiceConfigDir);
bool toggleWordBookEnabled(const QString &voiceConfigDir, bool enabled,
                           QString &error);
} // namespace vt
