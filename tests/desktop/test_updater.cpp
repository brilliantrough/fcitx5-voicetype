#include "test_env.h"
#include "updater/updater.h"
#include <QPointer>
int main(int argc, char **argv) {
  TestEnv env(argc, argv);
  auto &settings = env.settings;
  // Exercise GitHub Release updater parsing, URL/filename sanitization,
  // SHA-256 parsing, and UpdateDialog font hinting offline.
  if (vt::UpdateManager::normalizeVersion("v0.2.1-beta") != "0.2.1" ||
      vt::UpdateManager::normalizeVersion("v0.2.1+build1") != "0.2.1" ||
      !vt::UpdateManager::isNewerVersion("v0.2.1+build1", "0.2.0") ||
      !vt::UpdateManager::isNewerVersion("v0.2.1", "0.2.0") ||
      !vt::UpdateManager::isNewerVersion("v1.0.0", "0.9.9") ||
      vt::UpdateManager::isNewerVersion("v0.2.0", "0.2.0") ||
      vt::UpdateManager::isNewerVersion("v0.1.9", "0.2.0"))
    qFatal("Unexpected UpdateManager version comparison");
  if (vt::UpdateManager::sanitizeAssetFileName(
          "voicetype-v0.3.0-win64-setup.exe") !=
          "voicetype-v0.3.0-win64-setup.exe" ||
      !vt::UpdateManager::sanitizeAssetFileName("../evil.exe").isEmpty() ||
      !vt::UpdateManager::sanitizeAssetFileName("a/b.exe").isEmpty() ||
      !vt::UpdateManager::sanitizeAssetFileName("a\\b.exe").isEmpty() ||
      !vt::UpdateManager::sanitizeAssetFileName("a:b.exe").isEmpty() ||
      !vt::UpdateManager::sanitizeAssetFileName("setup;calc.exe").isEmpty())
    qFatal("UpdateManager failed to sanitize asset filenames");
  if (!vt::UpdateManager::isAllowedHttpsUrl(QUrl(
          "https://github.com/brilliantrough/fcitx5-voicetype/releases/tag/"
          "v0.3.0")) ||
      !vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("https://objects.githubusercontent.com/asset")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("http://github.com/brilliantrough/fcitx5-voicetype")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("file:///C:/Windows/calc.exe")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("https://evil.example/setup.exe")) ||
      vt::UpdateManager::isAllowedHttpsUrl(QUrl("https://evil@github.com/a")) ||
      vt::UpdateManager::isAllowedHttpsUrl(QUrl("https://github.com:8443/a")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("https://github.com.evil.com/a")))
    qFatal("UpdateManager URL allowlist check failed");
  const QByteArray fakeRelease = R"JSON({
    "tag_name": "v0.3.0",
    "name": "VoiceType v0.3.0",
    "body": "- In-app updater\n- HiDPI fonts",
    "html_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/tag/v0.3.0",
    "assets": [
      {"name": "voicetype-v0.3.0-win64-setup.exe",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/voicetype-v0.3.0-win64-setup.exe",
       "size": 13000000},
      {"name": "voicetype-v0.3.0-win64-portable.zip",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/voicetype-v0.3.0-win64-portable.zip",
       "size": 17000000},
      {"name": "voicetype-v0.3.0-linux-x86_64-ubuntu2604.tar.gz",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/voicetype-v0.3.0-linux-x86_64-ubuntu2604.tar.gz",
       "size": 5200000},
      {"name": "SHA256SUMS.txt",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/SHA256SUMS.txt",
       "size": 200},
      {"name": "../evil-setup.exe",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/evil.exe",
       "size": 10},
      {"name": "hijack-setup.exe",
       "browser_download_url": "https://evil.example/hijack-setup.exe",
       "size": 10}
    ]
  })JSON";
  const auto rel = vt::UpdateManager::parseGitHubRelease(fakeRelease);
  if (rel.version != "0.3.0" ||
      rel.installerAsset.name != "voicetype-v0.3.0-win64-setup.exe" ||
      rel.portableAsset.name != "voicetype-v0.3.0-win64-portable.zip" ||
      rel.linuxBundleAsset.name !=
          "voicetype-v0.3.0-linux-x86_64-ubuntu2604.tar.gz" ||
      rel.checksumAsset.name != "SHA256SUMS.txt" || !rel.hasDirectDownload() ||
      rel.preferredAssetForPlatform(true).name !=
          "voicetype-v0.3.0-win64-setup.exe" ||
      rel.preferredAssetForPlatform(false).name !=
          "voicetype-v0.3.0-linux-x86_64-ubuntu2604.tar.gz")
    qFatal("Unexpected GitHub Release parsing result");
  auto noSum = rel;
  noSum.checksumAsset = {};
  if (noSum.hasDirectDownload())
    qFatal("Direct download must require SHA256SUMS.txt");
  auto zipOnly = rel;
  zipOnly.installerAsset = {};
  if (zipOnly.preferredAssetForPlatform(true).name !=
      "voicetype-v0.3.0-win64-portable.zip")
    qFatal("Windows should fall back to portable zip when installer is absent");
  const QByteArray fakeSums =
      "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef  "
      "voicetype-v0.3.0-win64-setup.exe\r\n"
      "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210 "
      "*voicetype-v0.3.0-win64-portable.zip\r\n";
  if (vt::UpdateManager::parseSha256ForFile(
          fakeSums, "voicetype-v0.3.0-win64-setup.exe") !=
          "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef" ||
      vt::UpdateManager::parseSha256ForFile(
          fakeSums, "voicetype-v0.3.0-win64-portable.zip") !=
          "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210" ||
      !vt::UpdateManager::parseSha256ForFile(fakeSums, "missing.exe").isEmpty())
    qFatal("Unexpected SHA256SUMS parsing result");
  {
    vt::UpdateDialog updateDlg(settings, rel);
    assertCrispFonts();
    if (updateDlg.font().hintingPreference() != QFont::PreferNoHinting ||
        updateDlg.styleSheet().contains("font-family", Qt::CaseInsensitive))
      qFatal("UpdateDialog broke PreferNoHinting font contract");
  }
  {
    QPointer<vt::UpdateDialog> tracked;
    {
      vt::UpdateManager mgr(settings);

#ifdef VOICETYPE_FIXTURE
      int replies = 0;
      QObject::connect(&mgr, &vt::UpdateManager::upToDate, &mgr,
                       [&](const QString &version, bool silent) {
                         if (version == vt::UpdateManager::currentVersion() &&
                             !silent)
                           ++replies;
                       });
      mgr.checkForUpdates(false);
      if (replies != 1)
        qFatal("Fixture update check did not short-circuit synchronously");
#endif
      mgr.showUpdateDialog(rel, nullptr);
      for (auto *w : QApplication::topLevelWidgets())
        if (auto *d = qobject_cast<vt::UpdateDialog *>(w))
          tracked = d;
      if (!tracked)
        qFatal("UpdateManager did not open UpdateDialog");
    }
    QCoreApplication::processEvents();
    if (tracked)
      qFatal("UpdateManager destructor leaked unparented UpdateDialog");
  }
  qInfo("PASS: updater");
}
