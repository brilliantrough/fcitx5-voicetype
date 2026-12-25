#pragma once

#include <QDialog>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSettings>
#include <QString>
#include <QUrl>

class QCloseEvent;
class QLabel;
class QNetworkReply;
class QProgressBar;
class QPushButton;

namespace vt {

struct ReleaseAsset {
  QString name;
  QString downloadUrl;
  qint64 sizeBytes = 0;
};

struct ReleaseInfo {
  QString version;
  QString notes;
  QString htmlUrl;
  ReleaseAsset installerAsset;
  ReleaseAsset portableAsset;
  ReleaseAsset linuxBundleAsset;
  ReleaseAsset checksumAsset;

  ReleaseAsset preferredAssetForPlatform(bool isWindows) const;
  ReleaseAsset preferredAsset() const;
  bool hasDirectDownload() const;
};

class UpdateDialog;

class UpdateManager final : public QObject {
  Q_OBJECT
public:
  explicit UpdateManager(QSettings &settings, QObject *parent = nullptr);
  ~UpdateManager() override;

  static QString currentVersion();
  static QString releasesPageUrl();
  static QString normalizeVersion(const QString &raw);
  static bool isNewerVersion(const QString &remoteVersion,
                             const QString &current);
  static QString sanitizeAssetFileName(const QString &rawName);
  static bool isAllowedHttpsUrl(const QUrl &url);
  static ReleaseInfo parseGitHubRelease(const QByteArray &jsonBytes);
  static QString parseSha256ForFile(const QByteArray &sumsBytes,
                                    const QString &fileName);

  void checkForUpdates(bool silent = false);
  void showUpdateDialog(const ReleaseInfo &info,
                        QWidget *parentWidget = nullptr);

signals:
  void updateAvailable(const vt::ReleaseInfo &info, bool silent);
  void upToDate(const QString &currentVersion, bool silent);
  void checkFailed(const QString &error, bool silent);
  void restartRequiredForUpdate();

private:
  QSettings &settings_;
  QNetworkAccessManager network_;
  QPointer<QNetworkReply> checkReply_;
  QPointer<UpdateDialog> activeDialog_;
};

class UpdateDialog final : public QDialog {
  Q_OBJECT
public:
  UpdateDialog(QSettings &settings, const ReleaseInfo &info,
               QWidget *parent = nullptr);
  ~UpdateDialog() override;

signals:
  void installStartedAndShouldQuit();

protected:
  void closeEvent(QCloseEvent *event) override;
  void reject() override;

private:
  void startDownload();
  void cancelDownload();
  void resetUiAfterFailure(const QString &message);
  void fetchChecksumThenDownload(const ReleaseAsset &asset);
  void downloadAsset(const ReleaseAsset &asset, const QString &expectedSha256);
#ifdef Q_OS_WIN
  void launchWindowsUpdate(const QString &downloadedFilePath,
                           const QString &safeName);
#elif defined(Q_OS_LINUX)
  void launchLinuxUpdate(const QString &downloadedFilePath,
                         const QString &safeName);
#endif

  QSettings &settings_;
  ReleaseInfo info_;
  QNetworkAccessManager network_;
  QPointer<QNetworkReply> activeReply_;
  QLabel *statusLabel_ = nullptr;
  QProgressBar *progressBar_ = nullptr;
  QPushButton *updateBtn_ = nullptr;
  QPushButton *skipBtn_ = nullptr;
  QPushButton *laterBtn_ = nullptr;
};

} // namespace vt
