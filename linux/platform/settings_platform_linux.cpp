#include "settings/platform_hooks.h"
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
void notifyFcitxReload() {
  if (QApplication::platformName() == "offscreen")
    return;
  auto msg = QDBusMessage::createMethodCall("org.fcitx.Fcitx5", "/controller",
                                            "org.fcitx.Fcitx.Controller1",
                                            "ReloadAddonConfig");
  msg << QStringLiteral("voicetype");
  QDBusConnection::sessionBus().call(msg, QDBus::Block, 500);
}
QString platformStatus(bool online) {
  return online ? "● 已连接" : "○ 未连接";
}
bool prepareSkinDirectory(VoiceConfig &, QString &) { return true; }
