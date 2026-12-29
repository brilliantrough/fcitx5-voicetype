#include "sync_page.h"
#include "config/secure_io.h"
#include "settings_theme.h"
#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QFormLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
namespace vt {
SyncPage::SyncPage(QString dir)
    : dir_(dir), loaded_(WebDavSync::settings(dir, loadError_)) {
  auto layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 20, 28, 24);
  layout->setSpacing(14);
  auto card = makeCard("WebDAV 同步",
                       "云端 JSON 明文保存语音识别和润色 API "
                       "密钥、热词、语境与错词本。请仅使用可信服务器和私人目录"
                       "。WebDAV 密码只保存在本机。");
  layout->addWidget(card);
  auto row = new QHBoxLayout;
  enable_ = new QCheckBox("启用云同步");
  enable_->setObjectName("syncEnabled");
  automatic_ = new QCheckBox("启动和保存设置时自动同步");
  row->addWidget(enable_);
  row->addWidget(automatic_);
  row->addStretch();
  static_cast<QVBoxLayout *>(card->layout())->addLayout(row);
  enable_->setChecked(loaded_.value("enabled").toBool());
  automatic_->setChecked(loaded_.value("auto_sync").toBool(true));
  auto form = new QFormLayout;
  base_ = new QLineEdit(loaded_.value("base_url").toString());
  base_->setObjectName("syncUrl");
  base_->setPlaceholderText("https://dav.example.org/");
  folder_ = new QLineEdit(loaded_.value("remote_dir").toString("/VoiceType"));
  user_ = new QLineEdit(loaded_.value("username").toString());
  form->addRow("服务器地址", base_);
  form->addRow("远端目录", folder_);
  form->addRow("用户名", user_);
  form->addRow("应用密码", makeSecretInput(password_, "建议使用专用应用密码"));
  password_->setText(loaded_.value("password").toString());
  insecure_ = new QCheckBox("允许局域网 HTTP（密码和配置未经加密传输）");
  insecure_->setObjectName("syncHttp");
  insecure_->setChecked(loaded_.value("allow_insecure_http").toBool());
  form->addRow(insecure_);
  static_cast<QVBoxLayout *>(card->layout())->addLayout(form);
  auto actions = makeCard(
      "同步状态",
      "保存当前配置并执行云同步。发生冲突时保留双方副本，可在本机查看。");
  layout->addWidget(actions);
  status_ = new QLabel;
  status_->setTextFormat(Qt::PlainText);
  status_->setWordWrap(true);
  status_->setObjectName("syncStatus");
  actions->layout()->addWidget(status_);
  refreshStatus();
  auto buttons = new QHBoxLayout;
  auto button = [buttons](QString text) {
    auto btn = new QPushButton(text);
    btn->setObjectName("secondaryBtn");
    buttons->addWidget(btn);
    return btn;
  };
  auto test = button("测试 WebDAV 连接");
  connect(test, &QPushButton::clicked, this, [this, test] {
    QString error;
    auto target = DavTarget::parse(values(), error);
    if (!error.isEmpty())
      return status_->setText(error);
    auto client = new WebDavClient(target, this);
    test->setEnabled(false);
    status_->setText("正在测试连接…");
    client->test([this, test, client](DavResult r) {
      client->deleteLater();
      test->setEnabled(true);
      status_->setText(r.error.isEmpty() ? "连接成功" : r.error);
    });
  });
  now_ = button("立即同步");
  force_ = button("覆盖上传（强制）");
  for (auto btn : {now_, force_})
    btn->setEnabled(enabled());
  connect(enable_, &QCheckBox::toggled, this, [this](bool on) {
    now_->setEnabled(on && !syncing_);
    force_->setEnabled(on && !syncing_);
  });
  connect(now_, &QPushButton::clicked, this,
          [this] { emit requested(WebDavSync::Manual); });
  connect(force_, &QPushButton::clicked, this, [this] {
    if (QMessageBox::warning(
            this, "确认覆盖上传",
            "若服务端没有强 "
            "ETag，将无条件写入合并结果，可能覆盖其他设备的并发修改。继续吗？",
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) == QMessageBox::Yes)
      emit requested(WebDavSync::Force);
  });
  connect(button("打开冲突备份目录"), &QPushButton::clicked, this, [this] {
    QString error;
    auto path = dir_ + "conflicts";
    if (!ensureConflictDirectory(path, error))
      status_->setText(error);
    else
      QDesktopServices::openUrl(QUrl::fromLocalFile(path));
  });
  buttons->addStretch();
  static_cast<QVBoxLayout *>(actions->layout())->addLayout(buttons);
  layout->addStretch();
}
bool SyncPage::enabled() const { return enable_->isChecked(); }
bool SyncPage::willSync(WebDavSync::Mode mode) const {
  return enabled() && (mode != WebDavSync::Automatic || automatic_->isChecked());
}
void SyncPage::setSyncing(bool syncing) {
  syncing_ = syncing;
  const bool allow = enabled() && !syncing_;
  now_->setEnabled(allow);
  force_->setEnabled(allow);
  if (syncing_)
    status_->setText("正在同步…");
  else
    refreshStatus();
}
void SyncPage::refreshStatus() {
  if (!loadError_.isEmpty())
    return status_->setText(loadError_);
  QString error;
  const auto state = WebDavSync::state(dir_, error);
  if (!error.isEmpty())
    return status_->setText(error);
  auto text = state.value("last_status").toString("尚未同步");
  const auto rawTime = state.value("last_sync_at").toString();
  if (!rawTime.isEmpty()) {
    const auto dt = QDateTime::fromString(rawTime, Qt::ISODateWithMs);
    text += "  " +
            (dt.isValid() ? dt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss")
                          : rawTime);
  }
  status_->setText(text);
}
QJsonObject SyncPage::values() const {
  return {{"webdav_schema_version", 1},
          {"enabled", enabled()},
          {"auto_sync", automatic_->isChecked()},
          {"base_url", base_->text().trimmed()},
          {"remote_dir", folder_->text().trimmed()},
          {"username", user_->text()},
          {"password", password_->text()},
          {"allow_insecure_http", insecure_->isChecked()}};
}
bool SyncPage::validate(QString &error) const {
  error = loadError_;
  if (!error.isEmpty())
    return false;
  if (WebDavSync::settings(dir_, error) != loaded_ || !error.isEmpty()) {
    error = "WebDAV 设置已改变，请重新打开设置";
    return false;
  }
  if (enabled())
    DavTarget::parse(values(), error);
  return error.isEmpty();
}
bool SyncPage::save(QString &error) {
  auto next = values();
  if (next == loaded_ ||
      (loaded_.isEmpty() && !enabled() && base_->text().isEmpty() &&
       user_->text().isEmpty() && password_->text().isEmpty()))
    return true;
  if (!writeOwnerOnlyFile(dir_ + "webdav.json", QJsonDocument(next).toJson(),
                          error))
    return false;
  loaded_ = next;
  return true;
}
} // namespace vt
