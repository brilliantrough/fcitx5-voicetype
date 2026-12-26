#pragma once
#include "ui/ui_style.h"
#include <QApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include "windows/win_secfile.h"
#endif
inline void seedPrivateFile(const QString &file, const QByteArray &data) {
#ifdef Q_OS_WIN
  std::string reason;
  if (!vt::writePrivateFileAtomic(file.toStdWString(), data.toStdString(),
                                  reason))
    qFatal("Cannot write private test configuration");
#else
  QFile f(file);
  if (!f.open(QIODevice::WriteOnly) ||
      !f.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
      f.write(data) != data.size())
    qFatal("Cannot seed private configuration");
#endif
}
inline void assertCrispFonts() {
  if (QApplication::font().hintingPreference() != QFont::PreferNoHinting ||
      !(QApplication::font().styleStrategy() & QFont::PreferAntialias))
    qFatal("App font lost PreferNoHinting or PreferAntialias");
  for (const char *cls : {"QAbstractItemView", "QMenu", "QMenuBar",
                          "QMessageBox", "QStatusBar"}) {
    if (QApplication::font(cls).hintingPreference() != QFont::PreferNoHinting)
      qFatal("Per-class font lost PreferNoHinting: %s", cls);
  }
}
struct TestEnv {
  QTemporaryDir dir;
  QString originalPath;
  int &prepare(int &argc) {
    if (!dir.isValid())
      qFatal("Cannot create isolated skin directory");
    QFile outputs(dir.filePath("screens.conf"));
    if (!outputs.open(QIODevice::WriteOnly))
      qFatal("Cannot configure Qt offscreen outputs");
    outputs.write(R"({"screens":[{"name":"left","width":1920,"height":1080},
    {"name":"right","x":1920,"width":1920,"height":1080}]})");
    outputs.close();
    qunsetenv("QT_SCALE_FACTOR");
    qunsetenv("QT_SCREEN_SCALE_FACTORS");
    originalPath = QDir::currentPath();
    if (!QDir::setCurrent(dir.path()))
      qFatal("Cannot enter temporary directory");
    qputenv("QT_QPA_PLATFORM", "offscreen:configfile=screens.conf");
    vt::configureHighDpi();
    return argc;
  }
  QApplication app;
  QSettings settings;
  TestEnv(int &argc, char **argv)
      : app(prepare(argc), argv),
        settings(dir.filePath("settings.ini"), QSettings::IniFormat) {
    vt::applyAppFont(app);
    if (QGuiApplication::highDpiScaleFactorRoundingPolicy() !=
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough)
      qFatal("Expected PassThrough HiDPI scale rounding policy");
    assertCrispFonts();
    if (!QDir::setCurrent(originalPath))
      qFatal("Cannot restore working directory");
  }
};
