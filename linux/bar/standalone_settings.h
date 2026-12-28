#pragma once
#include "settings/settings_dialog.h"
#include <QEventLoop>
#include <QTimer>

// Without a running bar this process owns the upload, even after dialog.exec().
inline void runStandaloneSettings(SettingsDialog &dialog, WebDavSync &sync) {
  std::optional<WebDavSync::Mode> request;
  QEventLoop wait;
  QObject::connect(&dialog, &SettingsDialog::syncRequested, &wait,
                   [&](WebDavSync::Mode mode) { request = mode; });
  dialog.exec();
  if (!request)
    return;
  QObject::connect(&sync, &WebDavSync::finished, &wait, &QEventLoop::quit);
  sync.sync(*request);
  if (sync.busy()) {
    QTimer::singleShot(5000, &wait, &QEventLoop::quit);
    wait.exec();
    sync.cancel();
  }
}
