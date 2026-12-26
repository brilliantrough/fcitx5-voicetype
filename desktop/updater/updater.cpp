#include "updater/updater.h"
#include "ui/skin.h"

#include <QApplication>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#ifdef Q_OS_LINUX
#include <QDirIterator>
#endif
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPalette>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>

#ifndef VOICETYPE_VERSION
#error VOICETYPE_VERSION must come from the build
#endif

namespace vt {
namespace {

constexpr auto kGitHubOwner = "brilliantrough";
constexpr auto kGitHubRepo = "fcitx5-voicetype";
constexpr auto kSkippedVersionKey = "updates/skippedVersion";

void abortReply(QPointer<QNetworkReply> &slot) {
  if (slot) {
    auto *reply = slot.data();
    slot.clear();
    reply->abort();
  }
}

QString formatSizeMb(qint64 bytes) {
  if (bytes <= 0)
    return {};
  return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0), 'f',
                         1) +
         QStringLiteral(" MB");
}

QNetworkRequest makeGitHubRequest(const QUrl &url, int timeoutMs) {
  QNetworkRequest req(url);
  req.setTransferTimeout(timeoutMs);
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::NoLessSafeRedirectPolicy);
  req.setHeader(
      QNetworkRequest::UserAgentHeader,
      QStringLiteral("VoiceType/%1").arg(UpdateManager::currentVersion()));
  return req;
}

} // namespace

ReleaseAsset ReleaseInfo::preferredAssetForPlatform(bool isWindows) const {
  if (isWindows) {
    if (!installerAsset.downloadUrl.isEmpty())
      return installerAsset;
    return portableAsset;
  }
  return linuxBundleAsset;
}

ReleaseAsset ReleaseInfo::preferredAsset() const {
#ifdef Q_OS_WIN
  return preferredAssetForPlatform(true);
#else
  return preferredAssetForPlatform(false);
#endif
}

bool ReleaseInfo::hasDirectDownload() const {
  return !preferredAsset().downloadUrl.isEmpty() &&
         !checksumAsset.downloadUrl.isEmpty();
}

UpdateManager::UpdateManager(QSettings &settings, QObject *parent)
    : QObject(parent), settings_(settings), network_(this) {}

UpdateManager::~UpdateManager() {
  abortReply(checkReply_);
  delete activeDialog_.data();
}

QString UpdateManager::currentVersion() {
  return QStringLiteral(VOICETYPE_VERSION);
}

QString UpdateManager::releasesPageUrl() {
  return QStringLiteral("https://github.com/%1/%2/releases")
      .arg(QString::fromLatin1(kGitHubOwner), QString::fromLatin1(kGitHubRepo));
}

QString UpdateManager::normalizeVersion(const QString &raw) {
  QString v = raw.trimmed();
  if (v.startsWith('v') || v.startsWith('V'))
    v.remove(0, 1);
  for (QChar sep : {QChar('-'), QChar('+')}) {
    const int idx = v.indexOf(sep);
    if (idx > 0)
      v = v.left(idx);
  }
  return v.trimmed();
}

bool UpdateManager::isNewerVersion(const QString &remoteVersion,
                                   const QString &current) {
  const QStringList pa = normalizeVersion(remoteVersion).split('.');
  const QStringList pb = normalizeVersion(current).split('.');
  const auto count = std::max(pa.size(), pb.size());
  for (qsizetype i = 0; i < count; ++i) {
    const int va = i < pa.size() ? pa.at(i).toInt() : 0;
    const int vb = i < pb.size() ? pb.at(i).toInt() : 0;
    if (va != vb)
      return va > vb;
  }
  return false;
}

QString UpdateManager::sanitizeAssetFileName(const QString &rawName) {
  const QString trimmed = rawName.trimmed();
  if (trimmed.isEmpty() || trimmed.size() > 128 ||
      trimmed == QStringLiteral(".") || trimmed.contains(QStringLiteral("..")))
    return {};
  static const QRegularExpression safeRe(QStringLiteral("^[A-Za-z0-9._-]+$"));
  if (!safeRe.match(trimmed).hasMatch())
    return {};
  return trimmed;
}

bool UpdateManager::isAllowedHttpsUrl(const QUrl &url) {
  if (!url.isValid() ||
      url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0 ||
      !url.userInfo().isEmpty() || (url.port(-1) != -1 && url.port() != 443))
    return false;
  const QString host = url.host().toLower();
  return host == QStringLiteral("github.com") ||
         host.endsWith(QStringLiteral(".github.com")) ||
         host.endsWith(QStringLiteral(".githubusercontent.com"));
}

ReleaseInfo UpdateManager::parseGitHubRelease(const QByteArray &jsonBytes) {
  ReleaseInfo info;
  const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes);
  if (!doc.isObject())
    return info;
  const QJsonObject root = doc.object();
  info.version =
      normalizeVersion(root.value(QStringLiteral("tag_name")).toString());
  info.notes = root.value(QStringLiteral("body")).toString().trimmed();

  const QUrl htmlUrl(
      root.value(QStringLiteral("html_url")).toString().trimmed());
  if (isAllowedHttpsUrl(htmlUrl))
    info.htmlUrl = htmlUrl.toString();

  const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
  for (const QJsonValue &val : assets) {
    const QJsonObject obj = val.toObject();
    const QString safeName =
        sanitizeAssetFileName(obj.value(QStringLiteral("name")).toString());
    const QUrl downloadUrl(
        obj.value(QStringLiteral("browser_download_url")).toString().trimmed());
    const qint64 sz =
        static_cast<qint64>(obj.value(QStringLiteral("size")).toDouble(0));
    if (safeName.isEmpty() || !isAllowedHttpsUrl(downloadUrl))
      continue;
    const QString low = safeName.toLower();
    if (low == QStringLiteral("sha256sums.txt") ||
        low.endsWith(QStringLiteral("sha256.txt"))) {
      info.checksumAsset = {safeName, downloadUrl.toString(), sz};
    } else if (low.endsWith(QStringLiteral(".exe")) &&
               (low.contains(QStringLiteral("setup")) ||
                low.contains(QStringLiteral("installer")))) {
      info.installerAsset = {safeName, downloadUrl.toString(), sz};
    } else if (low.endsWith(QStringLiteral(".zip")) &&
               (low.contains(QStringLiteral("win")) ||
                low.contains(QStringLiteral("portable")))) {
      info.portableAsset = {safeName, downloadUrl.toString(), sz};
    } else if (low.endsWith(QStringLiteral(".tar.gz")) &&
               low.contains(QStringLiteral("linux"))) {
      info.linuxBundleAsset = {safeName, downloadUrl.toString(), sz};
    }
  }
  return info;
}

QString UpdateManager::parseSha256ForFile(const QByteArray &sumsBytes,
                                          const QString &fileName) {
  const QString text = QString::fromUtf8(sumsBytes);
  const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
  static const QRegularExpression re(
      QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(.+)$"));
  for (const QString &line : lines) {
    const auto m = re.match(line.trimmed());
    if (!m.hasMatch())
      continue;
    const QString hash = m.captured(1).toLower();
    const QString name = QFileInfo(m.captured(2).trimmed()).fileName();
    if (name.compare(fileName, Qt::CaseInsensitive) == 0)
      return hash;
  }
  return {};
}

void UpdateManager::checkForUpdates(bool silent) {
  abortReply(checkReply_);
#ifdef VOICETYPE_FIXTURE
  emit upToDate(currentVersion(), silent);
  return;
#endif
  const QUrl url(
      QStringLiteral("https://api.github.com/repos/%1/%2/releases/latest")
          .arg(QString::fromLatin1(kGitHubOwner),
               QString::fromLatin1(kGitHubRepo)));
  QNetworkRequest req = makeGitHubRequest(url, 12000);
  req.setRawHeader("Accept", "application/vnd.github+json");

  QNetworkReply *reply = network_.get(req);
  checkReply_ = reply;
  connect(reply, &QNetworkReply::finished, this, [this, reply, silent] {
    const bool isCurrent = (checkReply_ == reply);
    if (isCurrent)
      checkReply_.clear();
    const int httpCode =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto err = reply->error();
    const QString errStr = reply->errorString();
    const QByteArray body = reply->readAll();
    reply->deleteLater();

    if (!isCurrent || err == QNetworkReply::OperationCanceledError)
      return;
    if (httpCode == 404) {
      emit upToDate(currentVersion(), silent);
      return;
    }
    if (err != QNetworkReply::NoError) {
      emit checkFailed(QStringLiteral("检查更新失败：%1").arg(errStr), silent);
      return;
    }

    const ReleaseInfo info = parseGitHubRelease(body);
    if (info.version.isEmpty()) {
      emit checkFailed(QStringLiteral("GitHub Release 响应缺少版本号。"),
                       silent);
      return;
    }
    if (isNewerVersion(info.version, currentVersion())) {
      const QString skipped =
          settings_.value(QString::fromLatin1(kSkippedVersionKey)).toString();
      if (silent && info.version == skipped) {
        emit upToDate(currentVersion(), silent);
        return;
      }
      emit updateAvailable(info, silent);
    } else {
      emit upToDate(currentVersion(), silent);
    }
  });
}

void UpdateManager::showUpdateDialog(const ReleaseInfo &info,
                                     QWidget *parentWidget) {
  if (activeDialog_) {
    activeDialog_->show();
    activeDialog_->raise();
    activeDialog_->activateWindow();
    return;
  }
  auto *dlg = new UpdateDialog(settings_, info, parentWidget);
  dlg->setAttribute(Qt::WA_DeleteOnClose);
  activeDialog_ = dlg;
  connect(dlg, &UpdateDialog::installStartedAndShouldQuit, this,
          &UpdateManager::restartRequiredForUpdate);
  dlg->show();
  dlg->raise();
  dlg->activateWindow();
}

UpdateDialog::UpdateDialog(QSettings &settings, const ReleaseInfo &info,
                           QWidget *parent)
    : QDialog(parent), settings_(settings), info_(info), network_(this) {
  setWindowTitle(QStringLiteral("发现新版本 · VoiceType"));
  setMinimumSize(500, 360);
  resize(540, 410);

  const bool dark =
      QApplication::palette().color(QPalette::Window).lightness() < 128;
  const QString bg = dark ? "#111318" : "#ffffff";
  const QString card = dark ? "#181c24" : "#f7f8fa";
  const QString border = dark ? "#272c38" : "#e4e4e7";
  const QString text = dark ? "#f4f4f5" : "#18181b";
  const QString muted = dark ? "#9ca3af" : "#64748b";
  const QString accent = dark ? "#3b82f6" : "#2563eb";
  const QString accentSoft = dark ? "#172554" : "#eff6ff";

  setStyleSheet(
      QStringLiteral(
          "QDialog{background:%1;color:%4;font-size:13px;}"
          "QLabel{color:%4;background:transparent;}"
          "QLabel#updateTitle{font-size:18px;font-weight:600;}"
          "QLabel#verBadge{background:%7;color:%6;border-radius:8px;padding:2px "
          "9px;font-size:12px;font-weight:600;}"
          "QLabel#mutedHint{color:%5;font-size:12px;}"
          "QPlainTextEdit{background:%2;color:%4;border:1px solid "
          "%3;border-radius:8px;padding:10px;}"
          "QPushButton{border-radius:7px;padding:6px 14px;font-weight:500;"
          "background:%2;color:%4;border:1px solid %3;}"
          "QPushButton#primaryUpdateBtn{background:%6;color:#ffffff;border:1px "
          "solid %6;font-weight:600;}"
          "QProgressBar{background:%2;border:1px solid %3;border-radius:6px;"
          "height:12px;text-align:center;color:%5;font-size:11px;}"
          "QProgressBar::chunk{background:%6;border-radius:5px;}")
          .arg(bg, card, border, text, muted, accent, accentSoft));
  setFont(uiFont(10.0));
  applyAppFont(*qApp);
  applyWindowsTitlebar(this, dark);

  auto *root = new QVBoxLayout(this);
  root->setContentsMargins(22, 18, 22, 18);
  root->setSpacing(12);

  auto *titleRow = new QHBoxLayout;
  titleRow->setSpacing(10);
  auto *titleLbl =
      new QLabel(QStringLiteral("发现新版本 v%1").arg(info_.version));
  titleLbl->setObjectName("updateTitle");
  auto *verBadge = new QLabel(QStringLiteral("当前 v%1 → v%2")
                                  .arg(UpdateManager::currentVersion(),
                                       info_.version));
  verBadge->setObjectName("verBadge");
  titleRow->addWidget(titleLbl);
  titleRow->addWidget(verBadge);
  titleRow->addStretch(1);
  root->addLayout(titleRow);

  auto *notesLbl = new QLabel(QStringLiteral("更新说明："));
  notesLbl->setObjectName("mutedHint");
  root->addWidget(notesLbl);

  auto *notesView = new QPlainTextEdit;
  notesView->setReadOnly(true);
  notesView->setFont(uiFont(9.5));
  notesView->setPlainText(
      info_.notes.isEmpty() ? QStringLiteral("此版本未附带详细更新日志。")
                            : info_.notes);
  root->addWidget(notesView, 1);

  statusLabel_ = new QLabel;
  statusLabel_->setObjectName("mutedHint");
  statusLabel_->setWordWrap(true);
  const ReleaseAsset chosen = info_.preferredAsset();
  if (info_.hasDirectDownload()) {
    const QString sz = formatSizeMb(chosen.sizeBytes);
#ifdef Q_OS_WIN
    const QString detail = QStringLiteral("校验 SHA-256 后原地升级，保留配置");
#else
    const QString detail =
        QStringLiteral("校验 SHA-256 后原地升级；纯悬浮条免提权，插件变动走 pkexec");
#endif
    statusLabel_->setText(
        sz.isEmpty()
            ? QStringLiteral("更新包：%1（%2）").arg(chosen.name, detail)
            : QStringLiteral("更新包：%1（%2，%3）")
                  .arg(chosen.name, sz, detail));
  } else if (!chosen.name.isEmpty()) {
    statusLabel_->setText(QStringLiteral(
        "此 Release 缺少 SHA256SUMS.txt 校验文件，为确保安全请点击「打开发布页」手动核对下载。"));
  } else {
#ifdef Q_OS_WIN
    statusLabel_->setText(QStringLiteral(
        "此 Release 未附带 Windows 安装包，请点击「打开发布页」查看。"));
#else
    statusLabel_->setText(QStringLiteral(
        "此 Release 未附带 Linux 预编译包，可在仓库执行 git pull && ./scripts/install 或点击「打开发布页」。"));
#endif
  }
  root->addWidget(statusLabel_);

  progressBar_ = new QProgressBar;
  progressBar_->setRange(0, 100);
  progressBar_->setValue(0);
  progressBar_->hide();
  root->addWidget(progressBar_);

  auto *btnRow = new QHBoxLayout;
  btnRow->setSpacing(8);

  skipBtn_ = new QPushButton(QStringLiteral("跳过此版本"));
  skipBtn_->setCursor(Qt::PointingHandCursor);
  connect(skipBtn_, &QPushButton::clicked, this, [this] {
    settings_.setValue(QString::fromLatin1(kSkippedVersionKey), info_.version);
    close();
  });
  btnRow->addWidget(skipBtn_);

  auto *openWebBtn = new QPushButton(QStringLiteral("打开发布页"));
  openWebBtn->setCursor(Qt::PointingHandCursor);
  const QString webTarget = info_.htmlUrl.isEmpty()
                                ? UpdateManager::releasesPageUrl()
                                : info_.htmlUrl;
  connect(openWebBtn, &QPushButton::clicked, this, [webTarget] {
    const QUrl url(webTarget);
    if (UpdateManager::isAllowedHttpsUrl(url))
      QDesktopServices::openUrl(url);
  });
  btnRow->addWidget(openWebBtn);
  btnRow->addStretch(1);

  laterBtn_ = new QPushButton(QStringLiteral("稍后提醒"));
  laterBtn_->setCursor(Qt::PointingHandCursor);
  connect(laterBtn_, &QPushButton::clicked, this, [this] {
    if (activeReply_)
      cancelDownload();
    else
      close();
  });
  btnRow->addWidget(laterBtn_);

  updateBtn_ = new QPushButton(QStringLiteral("立即更新"));
  updateBtn_->setObjectName("primaryUpdateBtn");
  updateBtn_->setCursor(Qt::PointingHandCursor);
  updateBtn_->setEnabled(info_.hasDirectDownload());
  connect(updateBtn_, &QPushButton::clicked, this, &UpdateDialog::startDownload);
  btnRow->addWidget(updateBtn_);

  root->addLayout(btnRow);
}

UpdateDialog::~UpdateDialog() { abortReply(activeReply_); }

void UpdateDialog::closeEvent(QCloseEvent *event) {
  abortReply(activeReply_);
  QDialog::closeEvent(event);
}

void UpdateDialog::reject() {
  abortReply(activeReply_);
  QDialog::reject();
  close();
}

void UpdateDialog::resetUiAfterFailure(const QString &message) {
  progressBar_->hide();
  updateBtn_->setEnabled(info_.hasDirectDownload());
  skipBtn_->setEnabled(true);
  laterBtn_->setText(QStringLiteral("稍后提醒"));
  statusLabel_->setText(message);
}

void UpdateDialog::startDownload() {
  const ReleaseAsset asset = info_.preferredAsset();
  if (!info_.hasDirectDownload() ||
      UpdateManager::sanitizeAssetFileName(asset.name).isEmpty()) {
    resetUiAfterFailure(QStringLiteral(
        "当前 Release 不支持自动下载校验，请点击「打开发布页」。"));
    return;
  }
  updateBtn_->setEnabled(false);
  skipBtn_->setEnabled(false);
  laterBtn_->setText(QStringLiteral("取消下载"));
  progressBar_->setRange(0, 0);
  progressBar_->show();
  statusLabel_->setText(QStringLiteral("正在获取 SHA256SUMS.txt 校验文件…"));
  fetchChecksumThenDownload(asset);
}

void UpdateDialog::cancelDownload() {
  abortReply(activeReply_);
  resetUiAfterFailure(QStringLiteral("已取消下载。"));
}

void UpdateDialog::fetchChecksumThenDownload(const ReleaseAsset &asset) {
  const QUrl url(info_.checksumAsset.downloadUrl);
  if (!UpdateManager::isAllowedHttpsUrl(url)) {
    resetUiAfterFailure(QStringLiteral("校验文件地址不受信任，已中止更新。"));
    return;
  }
  QNetworkReply *reply = network_.get(makeGitHubRequest(url, 15000));
  activeReply_ = reply;
  connect(reply, &QNetworkReply::finished, this, [this, reply, asset] {
    const bool isCurrent = (activeReply_ == reply);
    if (isCurrent)
      activeReply_.clear();
    const auto err = reply->error();
    const QByteArray bytes = reply->readAll();
    reply->deleteLater();
    if (!isCurrent || err == QNetworkReply::OperationCanceledError)
      return;
    if (err != QNetworkReply::NoError) {
      resetUiAfterFailure(
          QStringLiteral("获取 SHA256SUMS.txt 失败，已中止自动更新。"));
      return;
    }
    const QString expected =
        UpdateManager::parseSha256ForFile(bytes, asset.name);
    if (expected.isEmpty()) {
      resetUiAfterFailure(
          QStringLiteral("SHA256SUMS.txt 中未找到 %1 的校验值，已中止自动更新。")
              .arg(asset.name));
      return;
    }
    downloadAsset(asset, expected);
  });
}

void UpdateDialog::downloadAsset(const ReleaseAsset &asset,
                                 const QString &expectedSha256) {
  const QString safeName = UpdateManager::sanitizeAssetFileName(asset.name);
  const QUrl url(asset.downloadUrl);
  if (safeName.isEmpty() || !UpdateManager::isAllowedHttpsUrl(url)) {
    resetUiAfterFailure(QStringLiteral("更新包名称或地址不合法，已中止更新。"));
    return;
  }

  QString baseTmp =
#ifdef Q_OS_LINUX
      QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
#else
      QStandardPaths::writableLocation(QStandardPaths::TempLocation);
#endif
  if (baseTmp.isEmpty())
    baseTmp = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
  QTemporaryDir td(
      QDir(baseTmp).filePath(QStringLiteral("voicetype-update-XXXXXX")));
  if (!td.isValid()) {
    resetUiAfterFailure(QStringLiteral("无法创建临时目录，请检查磁盘权限。"));
    return;
  }
  td.setAutoRemove(false);
  const QString tempDir = td.path();
  const QString targetPath = QDir(tempDir).filePath(safeName);
  auto out = std::make_shared<QSaveFile>(targetPath);
  if (!out->open(QIODevice::WriteOnly)) {
    QDir(tempDir).removeRecursively();
    resetUiAfterFailure(QStringLiteral("无法写入临时更新文件，请检查权限。"));
    return;
  }
  auto hasher =
      std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
  auto writeError = std::make_shared<QString>();

  QNetworkReply *reply = network_.get(makeGitHubRequest(url, 180000));
  activeReply_ = reply;

  connect(reply, &QNetworkReply::readyRead, this,
          [reply, out, hasher, writeError] {
            const QByteArray chunk = reply->readAll();
            if (chunk.isEmpty() || !writeError->isEmpty())
              return;
            hasher->addData(chunk);
            if (out->write(chunk) != chunk.size()) {
              *writeError = out->errorString().isEmpty()
                                ? QStringLiteral("写入磁盘失败")
                                : out->errorString();
              reply->abort();
            }
          });

  connect(reply, &QNetworkReply::downloadProgress, this,
          [this, safeName](qint64 received, qint64 total) {
            if (total > 0) {
              progressBar_->setRange(0, 100);
              progressBar_->setValue(
                  static_cast<int>((received * 100) / total));
              statusLabel_->setText(QStringLiteral("正在下载 %1：%2 / %3")
                                        .arg(safeName, formatSizeMb(received),
                                             formatSizeMb(total)));
            } else {
              progressBar_->setRange(0, 0);
              statusLabel_->setText(
                  QStringLiteral("正在下载 %1：%2")
                      .arg(safeName, formatSizeMb(received)));
            }
          });

  connect(reply, &QNetworkReply::finished, this,
          [this, reply, safeName, tempDir, targetPath, expectedSha256, out,
           hasher, writeError] {
            const bool isCurrent = (activeReply_ == reply);
            if (isCurrent)
              activeReply_.clear();
            const QByteArray tail = reply->readAll();
            if (!tail.isEmpty() && writeError->isEmpty()) {
              hasher->addData(tail);
              if (out->write(tail) != tail.size()) {
                *writeError = out->errorString().isEmpty()
                                  ? QStringLiteral("写入磁盘失败")
                                  : out->errorString();
              }
            }
            const auto err = reply->error();
            const QString errStr = reply->errorString();
            reply->deleteLater();

            auto cleanupTemp = [&] {
              out->cancelWriting();
              out->commit();
              QDir(tempDir).removeRecursively();
            };

            if (!writeError->isEmpty()) {
              cleanupTemp();
              if (isCurrent)
                resetUiAfterFailure(
                    QStringLiteral("保存更新包失败：%1").arg(*writeError));
              return;
            }
            if (!isCurrent || err == QNetworkReply::OperationCanceledError) {
              cleanupTemp();
              return;
            }
            if (err != QNetworkReply::NoError) {
              cleanupTemp();
              resetUiAfterFailure(QStringLiteral("下载失败：%1").arg(errStr));
              return;
            }
            const QString actual =
                QString::fromLatin1(hasher->result().toHex()).toLower();
            if (actual != expectedSha256.toLower()) {
              cleanupTemp();
              resetUiAfterFailure(QStringLiteral(
                  "校验失败：安装包 SHA-256 不匹配，已中止更新。"));
              return;
            }
            if (!out->commit()) {
              cleanupTemp();
              resetUiAfterFailure(
                  QStringLiteral("保存安装包失败，请检查临时目录权限。"));
              return;
            }
#ifdef Q_OS_WIN
            launchWindowsUpdate(targetPath, safeName);
#elif defined(Q_OS_LINUX)
            launchLinuxUpdate(targetPath, safeName);
#endif
          });
}

#ifdef Q_OS_WIN
void UpdateDialog::launchWindowsUpdate(const QString &downloadedFilePath,
                                       const QString &safeName) {
  if (safeName.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
    statusLabel_->setText(
        QStringLiteral("校验通过，正在启动安装程序原地升级…"));
    const QStringList args = {QStringLiteral("/SILENT"),
                              QStringLiteral("/CLOSEAPPLICATIONS"),
                              QStringLiteral("/RESTARTAPPLICATIONS")};
    if (!QProcess::startDetached(downloadedFilePath, args)) {
      resetUiAfterFailure(
          QStringLiteral("无法启动安装程序，请点击「打开发布页」手动安装。"));
      return;
    }
    emit installStartedAndShouldQuit();
    close();
    return;
  }

  // Portable .zip fallback: static UTF-8 BOM script taking all paths as
  // explicit parameters with -LiteralPath to prevent glob/command injection.
  const QString appDir =
      QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
  const QString exePath =
      QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
  const QString zipPath = QDir::toNativeSeparators(downloadedFilePath);
  const QString workDir = QFileInfo(downloadedFilePath).absolutePath();
  const QString scriptPath =
      QDir::toNativeSeparators(workDir + QStringLiteral("/apply_update.ps1"));
  const qint64 pid = QCoreApplication::applicationPid();

  static const char *kUpdaterPs1 =
      "param(\r\n"
      "    [int]$PidToWait,\r\n"
      "    [string]$ZipPath,\r\n"
      "    [string]$AppDir,\r\n"
      "    [string]$ExePath\r\n"
      ")\r\n"
      "$ErrorActionPreference = 'Stop'\r\n"
      "for ($i = 0; $i -lt 60; $i++) {\r\n"
      "    if (-not (Get-Process -Id $PidToWait -ErrorAction SilentlyContinue)) { break }\r\n"
      "    Start-Sleep -Milliseconds 250\r\n"
      "}\r\n"
      "$stage = Join-Path $env:TEMP ('vt_stage_' + [guid]::NewGuid().ToString('N'))\r\n"
      "Expand-Archive -LiteralPath $ZipPath -DestinationPath $stage -Force\r\n"
      "$inner = Get-ChildItem -LiteralPath $stage -Force\r\n"
      "$src = if ($inner.Count -eq 1 -and $inner[0].PSIsContainer) { $inner[0].FullName } else { $stage }\r\n"
      "Get-ChildItem -LiteralPath $src -Force | ForEach-Object {\r\n"
      "    Copy-Item -LiteralPath $_.FullName -Destination $AppDir -Recurse -Force\r\n"
      "}\r\n"
      "Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue\r\n"
      "Remove-Item -LiteralPath $ZipPath -Force -ErrorAction SilentlyContinue\r\n"
      "Start-Process -FilePath $ExePath -WorkingDirectory $AppDir\r\n"
      "Remove-Item -LiteralPath $MyInvocation.MyCommand.Path -Force -ErrorAction SilentlyContinue\r\n";

  QByteArray scriptBytes("\xEF\xBB\xBF", 3);
  scriptBytes.append(kUpdaterPs1);

  QSaveFile sf(scriptPath);
  if (!sf.open(QIODevice::WriteOnly) ||
      sf.write(scriptBytes) != scriptBytes.size() || !sf.commit()) {
    resetUiAfterFailure(
        QStringLiteral("无法生成便携版更新脚本，请手动解压覆盖。"));
    return;
  }

  const QStringList args = {
      QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"),
      QStringLiteral("Bypass"),     QStringLiteral("-WindowStyle"),
      QStringLiteral("Hidden"),     QStringLiteral("-File"),
      scriptPath,                   QStringLiteral("-PidToWait"),
      QString::number(pid),         QStringLiteral("-ZipPath"),
      zipPath,                      QStringLiteral("-AppDir"),
      appDir,                       QStringLiteral("-ExePath"),
      exePath};
  if (!QProcess::startDetached(QStringLiteral("powershell.exe"), args)) {
    resetUiAfterFailure(
        QStringLiteral("无法启动便携版更新进程，请手动解压覆盖。"));
    return;
  }
  emit installStartedAndShouldQuit();
  close();
}
#elif defined(Q_OS_LINUX)
void UpdateDialog::launchLinuxUpdate(const QString &downloadedFilePath,
                                     const QString &safeName) {
  const QString workDir = QFileInfo(downloadedFilePath).absolutePath();
  auto fail = [&](const QString &msg) {
    QDir(workDir).removeRecursively();
    resetUiAfterFailure(msg);
  };
  if (!safeName.endsWith(QStringLiteral(".tar.gz"), Qt::CaseInsensitive)) {
    fail(QStringLiteral("不支持的 Linux 更新包格式，请点击「打开发布页」。"));
    return;
  }
  const QString stageDir = QDir(workDir).filePath(QStringLiteral("stage"));
  if (!QDir().mkpath(stageDir)) {
    fail(QStringLiteral("无法创建解压目录，请检查权限。"));
    return;
  }
  const QStringList tarArgs = {QStringLiteral("--no-same-owner"),
                               QStringLiteral("--no-same-permissions"),
                               QStringLiteral("-xzf"), downloadedFilePath,
                               QStringLiteral("-C"), stageDir};
  if (QProcess::execute(QStringLiteral("tar"), tarArgs) != 0) {
    fail(QStringLiteral("解压 Linux 更新包失败，已中止更新。"));
    return;
  }
  // Reject any symlink inside the extracted archive to block tar-slip/escapes.
  QDirIterator it(stageDir,
                  QDir::AllEntries | QDir::Hidden | QDir::System |
                      QDir::NoDotAndDotDot,
                  QDirIterator::Subdirectories);
  while (it.hasNext()) {
    it.next();
    if (it.fileInfo().isSymLink()) {
      fail(QStringLiteral("更新包包含非法符号链接，已中止更新。"));
      return;
    }
  }
  const QFileInfoList topEntries =
      QDir(stageDir).entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
  const QString srcRoot =
      (topEntries.size() == 1 && topEntries.first().isDir())
          ? topEntries.first().absoluteFilePath()
          : stageDir;
  for (const auto *req : {"libvoicetype.so", "voicetype-bar", "voicetype.conf",
                          "voicetype-bar.service", "install"}) {
    const QFileInfo fi(QDir(srcRoot).filePath(QString::fromLatin1(req)));
    if (fi.isSymLink() || !fi.isFile()) {
      fail(QStringLiteral("更新包缺少必要文件 %1，已中止更新。")
               .arg(QString::fromLatin1(req)));
      return;
    }
  }

  const QString scriptPath =
      QDir(workDir).filePath(QStringLiteral("apply_update.sh"));
  static const char *kUpdaterSh =
      "#!/bin/sh\n"
      "set -eu\n"
      "SRC=\"$1\"\n"
      "WORKDIR=\"$2\"\n"
      "LOG=\"${XDG_STATE_HOME:-$HOME/.local/state}/voicetype/last-update.log\"\n"
      "mkdir -p \"$(dirname \"$LOG\")\"\n"
      "trap 'rm -rf \"$WORKDIR\"' EXIT\n"
      "if python3 -I \"$SRC/install\" --from-dir \"$SRC\" -y --gui-elevate >\"$LOG\" 2>&1; then\n"
      "  command -v notify-send >/dev/null 2>&1 && notify-send \"VoiceType\" \"已升级到最新版本\" || true\n"
      "else\n"
      "  ERR=$(tail -n 3 \"$LOG\" 2>/dev/null || printf '%s' \"请查看 $LOG\")\n"
      "  command -v notify-send >/dev/null 2>&1 && notify-send -u critical -- \"VoiceType 更新失败\" \"$ERR\" || true\n"
      "  exit 1\n"
      "fi\n";
  QSaveFile sf(scriptPath);
  if (!sf.open(QIODevice::WriteOnly) || sf.write(kUpdaterSh) <= 0 ||
      !sf.commit()) {
    fail(QStringLiteral("无法生成 Linux 更新脚本，请检查权限。"));
    return;
  }

  // Launch outside voicetype-bar.service's cgroup so restarting the user
  // service during installation does not kill the updater mid-flight.
  const QString systemdRun =
      QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
  bool started = false;
  if (!systemdRun.isEmpty()) {
    started = QProcess::startDetached(
        systemdRun,
        {QStringLiteral("--user"), QStringLiteral("--scope"),
         QStringLiteral("--collect"), QStringLiteral("/bin/sh"), scriptPath,
         srcRoot, workDir});
  } else {
    started = QProcess::startDetached(QStringLiteral("/bin/sh"),
                                      {scriptPath, srcRoot, workDir});
  }
  if (!started) {
    fail(QStringLiteral("无法启动后台更新进程，请手动升级。"));
    return;
  }
  close();
}
#endif

} // namespace vt
