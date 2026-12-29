#pragma once
#include "settings/settings_dialog.h"
#include <QEventLoop>
#include <QTimer>

// Without a running bar this process owns the upload, even after dialog.exec().
inline void runStandaloneSettings(SettingsDialog &dialog, WebDavSync &sync) {
  dialog.attachSync(sync);
  dialog.exec();
  if (sync.busy()) {
    QEventLoop wait;
    QObject::connect(&sync, &WebDavSync::finished, &wait, &QEventLoop::quit);
    QTimer::singleShot(5000, &wait, &QEventLoop::quit);
    wait.exec();
    sync.cancel();
  }
}
