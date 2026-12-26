#include "general_page.h"
#include "platform_hooks.h"
#include "settings_theme.h"

#include <QApplication>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
namespace vt {
GeneralPage::GeneralPage(QSettings &prefs, bool unified)
    : settings(prefs), updater(prefs, this) {
  Q_UNUSED(unified);

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 20, 28, 24);
  layout->setSpacing(14);

  auto *inputCard = makeCard(
      "快捷键与音频采集",
      "短按（< 300ms）开关连续听写，长按松手结束；Esc 随时取消录音或润色");
  auto *form = new QFormLayout;
  form->setSpacing(10);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  auto *hotkeyBox = new QVBoxLayout;
  hotkeyBox->setSpacing(6);
  hotkeyEdit = new QLineEdit;
  hotkeyEdit->setObjectName("hotkey");
#ifdef Q_OS_WIN
  hotkeyEdit->setPlaceholderText("F1–F24、单键或组合键，例如 Ctrl+Alt+Space");
  auto *keyError =
      new QLabel("请填写有效快捷键，例如 F8、Alt_R 或 Ctrl+Shift+K");
  keyError->setProperty("badgeKind", "planned");
  connect(hotkeyEdit, &QLineEdit::textChanged, this,
          [keyError](const QString &text) {
            keyError->setVisible(!validHotkey(text));
          });
#else
  hotkeyEdit->setPlaceholderText("例如：F8 或 Alt_R（多个键用逗号分隔）");
#endif
  hotkeyBox->addWidget(hotkeyEdit);
  auto *presetRow = new QHBoxLayout;
  presetRow->setSpacing(6);
  auto *presetLbl = new QLabel("常用快捷键：");
  presetLbl->setProperty("mutedText", true);
  presetRow->addWidget(presetLbl);
#ifdef Q_OS_WIN
  hotkeyBox->addWidget(keyError);
  for (const auto *key : {"F8", "F9", "Ctrl+Alt+Space", "Alt_R"}) {
#else
  for (const auto *key : {"Alt_R", "F8", "F9", "Super_R"}) {
#endif
    auto *chip = new QPushButton(QString::fromLatin1(key));
    chip->setProperty("chipBtn", true);
    chip->setCursor(Qt::PointingHandCursor);
    connect(chip, &QPushButton::clicked, this,
            [this, k = QString::fromLatin1(key)] { hotkeyEdit->setText(k); });
    presetRow->addWidget(chip);
  }
  presetRow->addStretch(1);
  hotkeyBox->addLayout(presetRow);
  form->addRow("听写快捷键", hotkeyBox);

#ifdef Q_OS_WIN
  audioDevices = new QComboBox;
  audioDevices->setObjectName("audioDevice");
  audioDevices->setEditable(true);
  audioDevices->setInsertPolicy(QComboBox::NoInsert);
  audioDevices->addItem("系统默认设备");
  audioDevices->addItems(captureAudioDevices());
  form->addRow("音频输入设备", audioDevices);
  preRoll = new QCheckBox("常驻预录 500 ms（蓝牙耳机建议关闭）");
  preRoll->setObjectName("audioPreRoll");
  form->addRow("麦克风采集", preRoll);
  injectionMode = new QComboBox;
  injectionMode->setObjectName("injectionMode");
  injectionMode->addItem("Unicode 直输（不使用剪贴板）", "unicode");
  injectionMode->addItem("剪贴板安全粘贴", "clipboard");
  form->addRow("文本输入方式", injectionMode);
  previewPosition = new QComboBox;
  previewPosition->setObjectName("previewPosition");
  previewPosition->addItem("紧贴悬浮条（角落自动展开）", "bar");
  previewPosition->addItem("屏幕底部居中（字幕条）", "bottom");
  previewPosition->addItem("跟随输入框/光标（拿不到自动回退）", "caret");
  previewPosition->addItem("关闭实时预览", "off");
  form->addRow("实时预览字幕", previewPosition);
#else
  audioDeviceEdit = new QLineEdit;
  audioDeviceEdit->setPlaceholderText(
      "留空自动选择（优先 pipewire，其次系统默认麦克风）");
  form->addRow("音频输入设备", audioDeviceEdit);
  if (unified) {
    hotkeyEdit->setReadOnly(true);
    audioDeviceEdit->setReadOnly(true);
    for (int i = 0; i < presetRow->count(); ++i)
      if (auto *w = presetRow->itemAt(i)->widget())
        w->hide();
  }
#endif
  qobject_cast<QVBoxLayout *>(inputCard->layout())->addLayout(form);
  layout->addWidget(inputCard);

  auto *ctxCard = makeCard(
      "识别热词与语境提示",
      "热词和语境会发给语音识别服务以提升专有名词准确率；热词也会传给 AI 润色");
  auto *ctxForm = new QFormLayout;
  ctxForm->setSpacing(10);
  ctxForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  hotwordsEdit = new QPlainTextEdit;
  hotwordsEdit->setFixedHeight(78);
  hotwordsEdit->setPlaceholderText(
      "输入常见人名、产品名或技术词，用逗号或换行分隔，例如：Rust, Wayland, "
      "fcitx5");
  ctxForm->addRow("专业热词", hotwordsEdit);

  contextEdit = new QLineEdit;
  contextEdit->setPlaceholderText("例如：我是软件工程师，日常中英混说");
  ctxForm->addRow("识别语境", contextEdit);
  qobject_cast<QVBoxLayout *>(ctxCard->layout())->addLayout(ctxForm);
  layout->addWidget(ctxCard);

  auto *transfer = makeCard(
      "配置迁移",
      "导出文件包含明文密钥和错词本，请妥善保管。只导入可信来源的配置。");
  auto *buttons = new QHBoxLayout;
  auto *save = new QPushButton("导出配置 (config.json)");
  auto *load = new QPushButton("导入配置 (config.json)");
  for (auto *button : {save, load}) {
    button->setObjectName("secondaryBtn");
    buttons->addWidget(button);
  }
  qobject_cast<QVBoxLayout *>(transfer->layout())->addLayout(buttons);
  connect(save, &QPushButton::clicked, this, [this] {
    const auto path = QFileDialog::getSaveFileName(
        this, "导出配置", "config.json", "JSON (*.json)");
    if (path.isEmpty())
      return;
    emit exportRequested(path);
  });
  connect(load, &QPushButton::clicked, this, [this] {
    const auto path =
        QFileDialog::getOpenFileName(this, "导入配置", {}, "JSON (*.json)");
    if (path.isEmpty() ||
        QMessageBox::question(this, "导入配置",
                              "将立即替换当前配置（包括服务地址、密钥和上传开关"
                              "），并放弃未保存的编辑。确认导入？",
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
      return;
    emit importRequested(path);
  });
#ifndef Q_OS_WIN
  auto *note = new QLabel(
      unified
          ? "单文件模式：本机快捷键与音频设备仍由 Fcitx5 管理，请在 "
            "fcitx5-configtool 修改。"
          : "导入后将使用 "
            "config.json，原有分散文件保留。本机快捷键与音频设备仍由 Fcitx5 "
            "管理。");
  note->setProperty("mutedText", true);
  note->setWordWrap(true);
  transfer->layout()->addWidget(note);
#endif
  layout->addWidget(transfer);

  auto *updateCard =
      makeCard("版本与更新",
               QStringLiteral("当前版本 v%1 · 从 GitHub Release 检查新版本")
                   .arg(vt::UpdateManager::currentVersion()));
  auto *autoCheck = new QCheckBox("启动时自动静默检查 GitHub 新版本");
  autoCheck->setObjectName("autoCheckUpdates");
  autoCheck->setChecked(settings.value("updates/autoCheck", true).toBool());
  connect(autoCheck, &QCheckBox::toggled, this,
          [this](bool on) { settings.setValue("updates/autoCheck", on); });
  updateCard->layout()->addWidget(autoCheck);

  auto *updateStatus = new QLabel("点击检查是否有可用更新");
  updateStatus->setProperty("mutedText", true);
  updateStatus->setWordWrap(true);
  updateCard->layout()->addWidget(updateStatus);

  auto *updateBtns = new QHBoxLayout;
  auto *checkUpdateBtn = new QPushButton("检查更新");
  checkUpdateBtn->setObjectName("checkUpdateBtn");
  checkUpdateBtn->setProperty("accentOutline", true);
  checkUpdateBtn->setCursor(Qt::PointingHandCursor);
  auto *openReleasesBtn = new QPushButton("打开发布页");
  openReleasesBtn->setObjectName("secondaryBtn");
  openReleasesBtn->setCursor(Qt::PointingHandCursor);
  updateBtns->addWidget(checkUpdateBtn);
  updateBtns->addWidget(openReleasesBtn);
  updateBtns->addStretch(1);
  qobject_cast<QVBoxLayout *>(updateCard->layout())->addLayout(updateBtns);

  connect(checkUpdateBtn, &QPushButton::clicked, this,
          [this, checkUpdateBtn, updateStatus] {
            checkUpdateBtn->setEnabled(false);
            updateStatus->setText("正在检查 GitHub 最新版本…");
            updater.checkForUpdates(false);
          });
  connect(openReleasesBtn, &QPushButton::clicked, this, [] {
    QDesktopServices::openUrl(QUrl(vt::UpdateManager::releasesPageUrl()));
  });
  connect(
      &updater, &vt::UpdateManager::updateAvailable, this,
      [this, checkUpdateBtn, updateStatus](const vt::ReleaseInfo &info, bool) {
        checkUpdateBtn->setEnabled(true);
        updateStatus->setText(
            QStringLiteral("发现新版本 v%1").arg(info.version));
        updater.showUpdateDialog(info, this);
      });
  connect(&updater, &vt::UpdateManager::upToDate, this,
          [checkUpdateBtn, updateStatus](const QString &ver, bool) {
            checkUpdateBtn->setEnabled(true);
            updateStatus->setText(
                QStringLiteral("当前已是最新版本 v%1").arg(ver));
          });
  connect(&updater, &vt::UpdateManager::checkFailed, this,
          [checkUpdateBtn, updateStatus](const QString &err, bool) {
            checkUpdateBtn->setEnabled(true);
            updateStatus->setText(err);
          });
  connect(&updater, &vt::UpdateManager::restartRequiredForUpdate, qApp,
          &QApplication::quit);

  layout->addWidget(updateCard);
  layout->addStretch(1);
}

void GeneralPage::load(const VoiceConfig &source) {
  const bool unified = source.unified();
  if (unified) {
    const auto general = source.root.value("general").toObject();
    QStringList words;
    for (const auto &word : general["hotwords"].toArray())
      words << word.toString();
    hotwordsEdit->setPlainText(words.join('\n'));
    contextEdit->setText(general["context"].toString());
#ifdef Q_OS_WIN
    hotkeyEdit->setText(general["hotkey"].toString("F8"));
    const auto device = general["audio_device"].toString();
    if (!device.isEmpty())
      audioDevices->setCurrentText(device);
    preRoll->setChecked(general["audio_pre_roll"].toBool());
    injectionMode->setCurrentIndex(
        injectionMode->findData(general["injection_mode"].toString("unicode")));
    const int previewIdx =
        previewPosition->findData(source.root.value("ui")
                                      .toObject()
                                      .value("preview_position")
                                      .toString("bar"));
    previewPosition->setCurrentIndex(previewIdx >= 0 ? previewIdx : 0);
#endif
  }
}
#ifndef Q_OS_WIN
void GeneralPage::loadIni(const FcitxValues &values, bool unified) {
  hotkeyEdit->setText(values.hotkey);
  audioDeviceEdit->setText(values.audioDevice);
  if (!unified) {
    hotwordsEdit->setPlainText(values.hotwords);
    contextEdit->setText(values.context);
  }
}
void GeneralPage::collectIni(FcitxValues &values) const {
  values.hotkey = hotkeyEdit->text();
  values.audioDevice = audioDeviceEdit->text();
  values.hotwords = hotwordsEdit->toPlainText();
  values.context = contextEdit->text();
}
#endif
bool GeneralPage::collect(QJsonObject &doc, QString &error) const {
  auto general = doc.value("general").toObject();
  general["hotwords"] =
      QJsonArray::fromStringList(splitHotwords(hotwordsEdit->toPlainText()));
  general["context"] = contextEdit->text().trimmed();
#ifdef Q_OS_WIN
  if (!validHotkey(hotkeyEdit->text()) || injectionMode->currentIndex() < 0 ||
      previewPosition->currentIndex() < 0) {
    error = "请检查快捷键、文本输入方式及实时预览设置";
    return false;
  }
  general["hotkey"] = hotkeyEdit->text().trimmed();
  const auto device = audioDevices->currentText().trimmed();
  general["audio_device"] =
      device == audioDevices->itemText(0) ? QString() : device;
  general["audio_pre_roll"] = preRoll->isChecked();
  general["injection_mode"] = injectionMode->currentData().toString();
#else
  // Fcitx owns the local binding and device; keep the portable settings intact.
  Q_UNUSED(error);
  if (!general.contains("hotkey"))
    general["hotkey"] = "F8";
  if (!general.contains("audio_device"))
    general["audio_device"] = "";
  if (!general.contains("audio_pre_roll"))
    general["audio_pre_roll"] = false;
  if (!general.contains("injection_mode"))
    general["injection_mode"] = "unicode";
#endif
  doc["general"] = general;
#ifdef Q_OS_WIN
  auto ui = doc["ui"].toObject();
  ui["preview_position"] = previewPosition->currentData().toString();
  doc["ui"] = ui;
#endif

  return true;
}

} // namespace vt
