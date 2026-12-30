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

  auto *inputCard = makeCard("快捷键与输入");
  auto *form = new QFormLayout;
  form->setSpacing(10);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  auto *hotkeyBox = new QVBoxLayout;
  hotkeyBox->setSpacing(6);
  hotkeyEdit = new QLineEdit;
  hotkeyEdit->setObjectName("hotkey");
#ifdef Q_OS_WIN
  hotkeyEdit->setPlaceholderText("例如 F8、Ctrl+Alt+Space");
  auto *keyError = new QLabel("快捷键格式无效");
  keyError->setProperty("badgeKind", "planned");
  connect(hotkeyEdit, &QLineEdit::textChanged, this,
          [keyError](const QString &text) {
            keyError->setVisible(!validHotkey(text));
          });
#else
  hotkeyEdit->setPlaceholderText("例如 F8、Alt_R");
#endif
  hotkeyBox->addWidget(hotkeyEdit);
  auto *presetRow = new QHBoxLayout;
  presetRow->setSpacing(6);
  auto *presetLbl = new QLabel("常用：");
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
  form->addRow("快捷键", hotkeyBox);

#ifdef Q_OS_WIN
  audioDevices = new QComboBox;
  audioDevices->setObjectName("audioDevice");
  audioDevices->setEditable(true);
  audioDevices->setInsertPolicy(QComboBox::NoInsert);
  audioDevices->addItem("系统默认");
  audioDevices->addItems(captureAudioDevices());
  form->addRow("麦克风", audioDevices);
  preRoll = new QCheckBox("待机预录（蓝牙耳机建议关闭）");
  preRoll->setObjectName("audioPreRoll");
  form->addRow("音频预录", preRoll);
  injectionMode = new QComboBox;
  injectionMode->setObjectName("injectionMode");
  injectionMode->addItem("直接输入", "unicode");
  injectionMode->addItem("剪贴板粘贴", "clipboard");
  form->addRow("输入方式", injectionMode);
  previewPosition = new QComboBox;
  previewPosition->setObjectName("previewPosition");
  previewPosition->addItem("悬浮条旁", "bar");
  previewPosition->addItem("屏幕底部", "bottom");
  previewPosition->addItem("跟随光标", "caret");
  previewPosition->addItem("关闭", "off");
  form->addRow("实时预览", previewPosition);
#else
  audioDeviceEdit = new QLineEdit;
  audioDeviceEdit->setPlaceholderText("留空使用默认麦克风");
  form->addRow("麦克风", audioDeviceEdit);
  if (unified) {
    hotkeyEdit->setReadOnly(true);
    audioDeviceEdit->setReadOnly(true);
    for (int i = 0; i < presetRow->count(); ++i)
      if (auto *w = presetRow->itemAt(i)->widget())
        w->hide();
  }
#endif
  qobject_cast<QVBoxLayout *>(inputCard->layout())->addLayout(form);
#ifndef Q_OS_WIN
  if (unified) {
    auto *note = new QLabel("快捷键与麦克风请在 Fcitx5 设置中修改");
    note->setProperty("mutedText", true);
    inputCard->layout()->addWidget(note);
  }
#endif
  layout->addWidget(inputCard);

  auto *ctxCard = makeCard("热词与语境");
  auto *ctxForm = new QFormLayout;
  ctxForm->setSpacing(10);
  ctxForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  hotwordsEdit = new QPlainTextEdit;
  hotwordsEdit->setFixedHeight(78);
  hotwordsEdit->setPlaceholderText("常用人名、术语，逗号或换行分隔");
  ctxForm->addRow("热词", hotwordsEdit);

  contextEdit = new QLineEdit;
  contextEdit->setPlaceholderText("例如：日常中英混说");
  ctxForm->addRow("语境", contextEdit);
  qobject_cast<QVBoxLayout *>(ctxCard->layout())->addLayout(ctxForm);
  layout->addWidget(ctxCard);

  auto *transfer = makeCard("配置备份", "导出文件含 API 密钥，请妥善保管");
  auto *buttons = new QHBoxLayout;
  auto *save = new QPushButton("导出配置");
  auto *load = new QPushButton("导入配置");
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
        QMessageBox::question(
            this, "导入配置", "导入后将替换当前配置（含密钥和开关），确认继续？",
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No) != QMessageBox::Yes)
      return;
    emit importRequested(path);
  });
  layout->addWidget(transfer);

  auto *updateCard = makeCard(
      "版本与更新",
      QStringLiteral("当前版本 v%1").arg(vt::UpdateManager::currentVersion()));
  auto *autoCheck = new QCheckBox("启动时自动检查更新");
  autoCheck->setObjectName("autoCheckUpdates");
  autoCheck->setChecked(settings.value("updates/autoCheck", true).toBool());
  connect(autoCheck, &QCheckBox::toggled, this,
          [this](bool on) { settings.setValue("updates/autoCheck", on); });
  updateCard->layout()->addWidget(autoCheck);

  auto *updateStatus = new QLabel;
  updateStatus->setProperty("mutedText", true);
  updateStatus->setWordWrap(true);
  updateStatus->hide();
  updateCard->layout()->addWidget(updateStatus);

  auto *updateBtns = new QHBoxLayout;
  auto *checkUpdateBtn = new QPushButton("检查更新");
  checkUpdateBtn->setObjectName("checkUpdateBtn");
  checkUpdateBtn->setProperty("accentOutline", true);
  checkUpdateBtn->setCursor(Qt::PointingHandCursor);
  auto *openReleasesBtn = new QPushButton("发布页");
  openReleasesBtn->setObjectName("secondaryBtn");
  openReleasesBtn->setCursor(Qt::PointingHandCursor);
  updateBtns->addWidget(checkUpdateBtn);
  updateBtns->addWidget(openReleasesBtn);
  updateBtns->addStretch(1);
  qobject_cast<QVBoxLayout *>(updateCard->layout())->addLayout(updateBtns);

  connect(checkUpdateBtn, &QPushButton::clicked, this,
          [this, checkUpdateBtn, updateStatus] {
            checkUpdateBtn->setEnabled(false);
            updateStatus->setText("正在检查…");
            updateStatus->show();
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
        updateStatus->show();
        updater.showUpdateDialog(info, this);
      });
  connect(&updater, &vt::UpdateManager::upToDate, this,
          [checkUpdateBtn, updateStatus](const QString &ver, bool) {
            checkUpdateBtn->setEnabled(true);
            updateStatus->setText(QStringLiteral("已是最新版本 v%1").arg(ver));
            updateStatus->show();
          });
  connect(&updater, &vt::UpdateManager::checkFailed, this,
          [checkUpdateBtn, updateStatus](const QString &err, bool) {
            checkUpdateBtn->setEnabled(true);
            updateStatus->setText(err);
            updateStatus->show();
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
QStringList GeneralPage::hotwords() const {
  return splitHotwords(hotwordsEdit->toPlainText());
}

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
