#include "polish_page.h"
#include "polish_tester.h"
#include "settings_theme.h"

#include "config/secure_io.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QSize>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>
namespace vt {
PolishPage::PolishPage(const VoiceConfig &config, const QString &dir)
    : source(config), configDir(dir) {

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 20, 28, 24);
  layout->setSpacing(14);

  auto *listCard = makeCard("润色实例");
  auto *listCardLayout = qobject_cast<QVBoxLayout *>(listCard->layout());

  auto *topBar = new QHBoxLayout;
  topBar->setSpacing(8);
  polishEnabledCheck = new QCheckBox("启用 AI 润色");
  addProfileBtn = new QPushButton("+ 新建");
  addProfileBtn->setObjectName("secondaryBtn");
  addProfileBtn->setCursor(Qt::PointingHandCursor);
  delProfileBtn = new QPushButton("删除");
  delProfileBtn->setObjectName("ghostBtn");
  delProfileBtn->setCursor(Qt::PointingHandCursor);
  topBar->addWidget(polishEnabledCheck, 1);
  topBar->addWidget(addProfileBtn);
  topBar->addWidget(delProfileBtn);
  listCardLayout->addLayout(topBar);

  polishProfileList = new QListWidget;
  polishProfileList->setObjectName("profileList");
  polishProfileList->setSpacing(3);
  polishProfileList->setMinimumHeight(148);
  polishProfileList->setMaximumHeight(196);
  listCardLayout->addWidget(polishProfileList);

  auto *activeBar = new QHBoxLayout;
  activeBar->setSpacing(10);
  polishActiveBadge = new QLabel("当前使用");
  polishActiveBadge->setProperty("badgeKind", "ready");
  polishActiveHint = new QLabel;
  polishActiveHint->setProperty("mutedText", true);
  setActiveProfileBtn = new QPushButton("设为当前");
  setActiveProfileBtn->setObjectName("setActiveProfileBtn");
  setActiveProfileBtn->setProperty("accentOutline", true);
  setActiveProfileBtn->setCursor(Qt::PointingHandCursor);
  activeBar->addWidget(polishActiveBadge);
  activeBar->addWidget(polishActiveHint, 1);
  activeBar->addWidget(setActiveProfileBtn);
  listCardLayout->addLayout(activeBar);
  layout->addWidget(listCard);

  auto *mainCard = makeCard("连接与模型");
  auto *mainForm = new QFormLayout;
  mainForm->setSpacing(10);
  mainForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  polishNameEdit = new QLineEdit;
  polishNameEdit->setPlaceholderText("例如：豆包、OpenAI、Claude");
  mainForm->addRow("名称", polishNameEdit);

  polishProtoCombo = new QComboBox;
  polishProtoCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  polishProtoCombo->addItem("火山方舟", "volc_ark");
  polishProtoCombo->addItem("OpenAI 兼容", "openai_chat");
  polishProtoCombo->addItem("Anthropic", "anthropic_messages");
  mainForm->addRow("协议", polishProtoCombo);

  polishBaseUrlEdit = new QLineEdit;
  mainForm->addRow("接口地址", polishBaseUrlEdit);

  mainForm->addRow("API Key", makeSecretInput(polishApiKeyEdit, "输入 API Key",
                                              &polishKeyToggleBtn));
  polishApiKeyEdit->setObjectName("polishApiKey");

  polishModelEdit = new QLineEdit;
  polishModelEdit->setObjectName("polishModel");
  mainForm->addRow("模型", polishModelEdit);

  auto *testRow = new QHBoxLayout;
  testRow->setSpacing(10);
  testPolishBtn = new QPushButton("测试连接");
  testPolishBtn->setObjectName("secondaryBtn");
  testPolishBtn->setCursor(Qt::PointingHandCursor);
  testPolishBtn->setToolTip("发送一条短句测试当前配置");
  testPolishStatus = new QLabel;
  testPolishStatus->setProperty("mutedText", true);
  testPolishStatus->setWordWrap(true);
  testRow->addWidget(testPolishBtn);
  testRow->addWidget(testPolishStatus, 1);
  mainForm->addRow("连接测试", testRow);

  qobject_cast<QVBoxLayout *>(mainCard->layout())->addLayout(mainForm);
  layout->addWidget(mainCard);

  auto *reasonCard = makeCard("推理与超时");
  reasonForm = new QFormLayout;
  reasonForm->setSpacing(10);
  reasonForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  polishThinkingCombo = new QComboBox;
  polishThinkingCombo->setSizePolicy(QSizePolicy::Expanding,
                                     QSizePolicy::Fixed);
  reasonForm->addRow("思考模式", polishThinkingCombo);

  effortRow = new QWidget;
  auto *effortLayout = new QHBoxLayout(effortRow);
  effortLayout->setContentsMargins(0, 0, 0, 0);
  polishEffortCombo = new QComboBox;
  polishEffortCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  polishEffortCombo->addItem("默认", "default");
  polishEffortCombo->addItem("极低", "minimal");
  polishEffortCombo->addItem("低", "low");
  polishEffortCombo->addItem("中", "medium");
  polishEffortCombo->addItem("高", "high");
  effortLayout->addWidget(polishEffortCombo);
  reasonForm->addRow("推理强度", effortRow);

  budgetRow = new QWidget;
  auto *budgetLayout = new QHBoxLayout(budgetRow);
  budgetLayout->setContentsMargins(0, 0, 0, 0);
  polishBudgetSpin = new QSpinBox;
  polishBudgetSpin->setRange(source.unified() ? 0 : 1024, 32768);
  polishBudgetSpin->setSingleStep(512);
  polishBudgetSpin->setSuffix(" tokens");
  polishBudgetSpin->setValue(1024);
  budgetLayout->addWidget(polishBudgetSpin);
  reasonForm->addRow("思考预算", budgetRow);

  polishMaxTokensSpin = new QSpinBox;
  polishMaxTokensSpin->setRange(0, 65536);
  polishMaxTokensSpin->setSingleStep(256);
  polishMaxTokensSpin->setSpecialValueText("默认");
  polishMaxTokensSpin->setValue(0);
  reasonForm->addRow("最大输出", polishMaxTokensSpin);

  auto *timeoutRow = new QHBoxLayout;
  timeoutRow->setSpacing(10);
  polishTimeoutBaseSpin = new QSpinBox;
  polishTimeoutBaseSpin->setRange(3, 120);
  polishTimeoutBaseSpin->setSuffix(" 秒");
  polishTimeoutBaseSpin->setValue(15);
  polishTimeoutMaxSpin = new QSpinBox;
  polishTimeoutMaxSpin->setRange(3, 300);
  polishTimeoutMaxSpin->setSuffix(" 秒");
  polishTimeoutMaxSpin->setValue(60);
  timeoutRow->addWidget(new QLabel("基础"));
  timeoutRow->addWidget(polishTimeoutBaseSpin);
  timeoutRow->addWidget(new QLabel("上限"));
  timeoutRow->addWidget(polishTimeoutMaxSpin);
  timeoutRow->addStretch(1);
  reasonForm->addRow("超时", timeoutRow);

  polishAutoRetryCheck = new QCheckBox("超时或接口异常时自动重试一次");
  polishAutoRetryCheck->setObjectName("polishAutoRetry");
  polishAutoRetryCheck->setToolTip(
      "开启后，润色超时或接口出错会自动再请求一次（可能产生额外接口费用）");
  reasonForm->addRow("失败重试", polishAutoRetryCheck);

  qobject_cast<QVBoxLayout *>(reasonCard->layout())->addLayout(reasonForm);
  layout->addWidget(reasonCard);

  auto *promptCard = makeCard("自定义提示词");
  auto *promptTop = new QHBoxLayout;
  promptTop->addStretch(1);
  auto *resetPromptBtn = new QPushButton("恢复默认");
  resetPromptBtn->setObjectName("ghostBtn");
  resetPromptBtn->setCursor(Qt::PointingHandCursor);
  connect(resetPromptBtn, &QPushButton::clicked, this,
          [this] { polishPromptEdit->clear(); });
  promptTop->addWidget(resetPromptBtn);
  qobject_cast<QVBoxLayout *>(promptCard->layout())->addLayout(promptTop);

  polishPromptEdit = new QPlainTextEdit;
  polishPromptEdit->setFixedHeight(96);
  polishPromptEdit->setPlaceholderText("留空使用默认提示词");
  promptCard->layout()->addWidget(polishPromptEdit);
  layout->addWidget(promptCard);
  layout->addStretch(1);

  connect(polishProfileList, &QListWidget::currentRowChanged, this,
          [this](int row) {
            if (loadingProfileUi || row < 0 || row >= polishProfiles.size())
              return;
            if (row == editingProfileIdx)
              return;
            syncEditorToProfile();
            loadProfileToEditor(row);
          });
  connect(addProfileBtn, &QPushButton::clicked, this,
          &PolishPage::addPolishProfile);
  connect(delProfileBtn, &QPushButton::clicked, this,
          &PolishPage::removeCurrentPolishProfile);
  connect(setActiveProfileBtn, &QPushButton::clicked, this, [this] {
    if (editingProfileIdx < 0 || editingProfileIdx >= polishProfiles.size())
      return;
    syncEditorToProfile();
    activeProfileId = polishProfiles[editingProfileIdx].id;
    refreshPolishProfileList();
    updatePolishActiveBanner();
  });

  auto syncRowPreview = [this] {
    if (loadingProfileUi)
      return;
    syncEditorToProfile();
    refreshPolishProfileList();
  };
  connect(polishNameEdit, &QLineEdit::textEdited, this, syncRowPreview);
  connect(polishApiKeyEdit, &QLineEdit::textEdited, this, syncRowPreview);
  connect(polishModelEdit, &QLineEdit::textEdited, this, syncRowPreview);
  connect(polishProtoCombo, &QComboBox::currentIndexChanged, this, [this] {
    updatePolishUi(true);
    if (!loadingProfileUi) {
      syncEditorToProfile();
      refreshPolishProfileList();
    }
  });
  connect(polishThinkingCombo, &QComboBox::currentIndexChanged, this,
          [this] { updatePolishUi(false); });
  connect(polishTimeoutBaseSpin, &QSpinBox::valueChanged, this, [this](int v) {
    if (polishTimeoutMaxSpin->value() < v)
      polishTimeoutMaxSpin->setValue(v);
  });
  connect(polishTimeoutMaxSpin, &QSpinBox::valueChanged, this, [this](int v) {
    if (polishTimeoutBaseSpin->value() > v)
      polishTimeoutBaseSpin->setValue(v);
  });
#ifdef VOICETYPE_FIXTURE
  testPolishBtn->setEnabled(false);
#else
  connect(testPolishBtn, &QPushButton::clicked, this,
          &PolishPage::testPolishConnection);
#endif
}

void PolishPage::loadPolishJson() {
  polishReadable = true;
  polishProfiles.clear();
  editingProfileIdx = -1;
  activeProfileId = QStringLiteral("volc_ark");
  polishAutoRetryCheck->setChecked(false);
  auto obj = source.root.value("polish").toObject();
  polishEnabledCheck->setChecked(
      source.unified() ? obj.value("enabled").toBool()
                       : QFileInfo::exists(configDir + "polish.enabled"));

  auto makeStarters = [&] {
    PolishProfile volc;
    volc.id = QStringLiteral("volc_ark");
    volc.name = QStringLiteral("火山方舟（默认）");
    volc.protocol = QStringLiteral("volc_ark");

    PolishProfile oai;
    oai.id = QStringLiteral("openai_chat");
    oai.name = QStringLiteral("OpenAI 兼容");
    oai.protocol = QStringLiteral("openai_chat");
    oai.reasoningEffort = QStringLiteral("low");

    PolishProfile ant;
    ant.id = QStringLiteral("anthropic_messages");
    ant.name = QStringLiteral("Anthropic Claude");
    ant.protocol = QStringLiteral("anthropic_messages");
    ant.maxTokens = 2048;

    polishProfiles = {volc, oai, ant};
  };

  auto parseOne = [this](const QJsonObject &o, const QString &fallbackId,
                         const QString &fallbackName) {
    PolishProfile p;
    p.id = o["id"].toString().trimmed();
    if (p.id.isEmpty())
      p.id = fallbackId;
    p.protocol = canonicalProtocol(o["protocol"].toString());
    p.name = o["name"].toString().trimmed();
    if (p.name.isEmpty())
      p.name = fallbackName;
    const QString base = o["base_url"].toString().trimmed();
    p.baseUrl = !source.unified() && base.isEmpty()
                    ? o["endpoint"].toString().trimmed()
                    : base;
    p.apiKey = o["api_key"].toString().trimmed();
    p.model = o["model"].toString().trimmed();
    p.thinking = o["thinking"].toString("disabled").trimmed();
    if (p.thinking.isEmpty())
      p.thinking = QStringLiteral("disabled");
    p.thinkingBudget = std::clamp(o["thinking_budget"].toInt(1024),
                                  polishBudgetSpin->minimum(), 32768);
    p.reasoningEffort = o["reasoning_effort"].toString("default").trimmed();
    if (p.reasoningEffort.isEmpty())
      p.reasoningEffort = QStringLiteral("default");
    p.maxTokens = std::clamp(o["max_tokens"].toInt(0), 0, 65536);
    p.timeoutBaseSec = std::clamp(o["timeout_base_sec"].toInt(15), 3, 120);
    p.timeoutMaxSec =
        std::clamp(o["timeout_max_sec"].toInt(60), p.timeoutBaseSec, 300);
    p.systemPrompt = o["system_prompt"].toString();
    return p;
  };

  if (!source.unified()) {
    bool exists = false;
    const auto raw = readRegularFile(configDir + "ark.json", exists);
    if (!raw) {
      polishReadable = false;
      makeStarters();
      refreshPolishProfileList();
      loadProfileToEditor(0);
      emit feedback("无法读取 ark.json（符号链接或权限不足）", "error");
      return;
    }
    if (!exists || raw->trimmed().isEmpty()) {
      makeStarters();
      refreshPolishProfileList();
      loadProfileToEditor(0);
      return;
    }
    const auto doc = QJsonDocument::fromJson(*raw);
    if (!doc.isObject()) {
      polishReadable = false;
      makeStarters();
      refreshPolishProfileList();
      loadProfileToEditor(0);
      emit feedback("ark.json 格式损坏，为避免覆盖将不会自动改写它", "error");
      return;
    }
    obj = doc.object();
  }
  polishAutoRetryCheck->setChecked(obj.value("auto_retry").toBool(false));
  if (obj.contains("profiles") && obj["profiles"].isArray() &&
      !obj["profiles"].toArray().isEmpty()) {
    const auto arr = obj["profiles"].toArray();
    int seq = 1;
    QSet<QString> usedIds;
    for (const auto &v : arr) {
      if (!v.isObject())
        continue;
      auto p = parseOne(v.toObject(), QString("profile-%1").arg(seq),
                        QString("润色实例 %1").arg(seq));
      while (usedIds.contains(p.id))
        p.id = QString("profile-%1").arg(++seq);
      usedIds.insert(p.id);
      polishProfiles.append(p);
      ++seq;
    }
    if (polishProfiles.isEmpty())
      makeStarters();
    const QString active = obj["active_profile"].toString().trimmed();
    const bool found =
        std::any_of(polishProfiles.begin(), polishProfiles.end(),
                    [&](const PolishProfile &p) { return p.id == active; });
    activeProfileId = found ? active : polishProfiles.first().id;
  } else if (source.unified()) {
    makeStarters();
  } else {
    // Legacy flat ark.json: preserve existing credentials in the matching
    // starter profile.
    makeStarters();
    const QString proto = canonicalProtocol(obj["protocol"].toString());
    int targetIdx = 0;
    for (int i = 0; i < polishProfiles.size(); ++i) {
      if (polishProfiles[i].protocol == proto) {
        targetIdx = i;
        break;
      }
    }
    const QString keepId = polishProfiles[targetIdx].id;
    const QString keepName = polishProfiles[targetIdx].name;
    polishProfiles[targetIdx] = parseOne(obj, keepId, keepName);
    polishProfiles[targetIdx].id = keepId;
    activeProfileId = keepId;
  }

  int activeIdx = 0;
  for (int i = 0; i < polishProfiles.size(); ++i) {
    if (polishProfiles[i].id == activeProfileId) {
      activeIdx = i;
      break;
    }
  }
  refreshPolishProfileList();
  loadProfileToEditor(activeIdx);
}

void PolishPage::syncEditorToProfile() {
  if (editingProfileIdx < 0 || editingProfileIdx >= polishProfiles.size())
    return;
  auto &p = polishProfiles[editingProfileIdx];
  p.name = polishNameEdit->text().trimmed();
  p.protocol = polishProtoCombo->currentData().toString();
  p.baseUrl = polishBaseUrlEdit->text().trimmed();
  p.apiKey = polishApiKeyEdit->text().trimmed();
  p.model = polishModelEdit->text().trimmed();
  p.thinking = polishThinkingCombo->currentData().toString();
  p.reasoningEffort = polishEffortCombo->currentData().toString();
  p.thinkingBudget = polishBudgetSpin->value();
  p.maxTokens = polishMaxTokensSpin->value();
  p.timeoutBaseSec = polishTimeoutBaseSpin->value();
  p.timeoutMaxSec = polishTimeoutMaxSpin->value();
  p.systemPrompt = polishPromptEdit->toPlainText().trimmed();
}

void PolishPage::loadProfileToEditor(int index) {
  if (index < 0 || index >= polishProfiles.size())
    return;
  loadingProfileUi = true;
  editingProfileIdx = index;
  const auto &p = polishProfiles[index];

  polishNameEdit->setText(p.name);
  const int pIdx = polishProtoCombo->findData(p.protocol);
  polishProtoCombo->setCurrentIndex(pIdx >= 0 ? pIdx : 0);
  polishBaseUrlEdit->setText(p.baseUrl);
  polishApiKeyEdit->setEchoMode(QLineEdit::Password);
  polishKeyToggleBtn->setText("显示");
  polishApiKeyEdit->setText(p.apiKey);
  polishModelEdit->setText(p.model);

  updatePolishUi(true);
  const int tIdx = polishThinkingCombo->findData(p.thinking);
  polishThinkingCombo->setCurrentIndex(tIdx >= 0 ? tIdx : 0);
  const int eIdx = polishEffortCombo->findData(p.reasoningEffort);
  polishEffortCombo->setCurrentIndex(eIdx >= 0 ? eIdx : 0);
  polishBudgetSpin->setValue(p.thinkingBudget);
  polishMaxTokensSpin->setValue(std::clamp(p.maxTokens, 0, 65536));
  polishTimeoutBaseSpin->setValue(std::clamp(p.timeoutBaseSec, 3, 120));
  polishTimeoutMaxSpin->setValue(
      std::clamp(p.timeoutMaxSec, polishTimeoutBaseSpin->value(), 300));
  polishPromptEdit->setPlainText(p.systemPrompt);
  testPolishStatus->clear();
  updatePolishUi(false);

  polishProfileList->setCurrentRow(index);
  delProfileBtn->setEnabled(polishProfiles.size() > 1);
  updatePolishActiveBanner();
  loadingProfileUi = false;
}

void PolishPage::refreshPolishProfileList() {
  const bool prevLoading = loadingProfileUi;
  loadingProfileUi = true;
  polishProfileList->clear();
  for (int i = 0; i < polishProfiles.size(); ++i) {
    const auto &p = polishProfiles[i];
    auto *item = new QListWidgetItem(polishProfileList);
    item->setSizeHint(QSize(0, 42));

    auto *row = new QWidget;
    row->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *hl = new QHBoxLayout(row);
    hl->setContentsMargins(10, 6, 10, 6);
    hl->setSpacing(10);

    const QString displayName =
        p.name.isEmpty() ? protocolShortLabel(p.protocol) : p.name;
    auto *nameLbl = new QLabel(displayName);
    nameLbl->setProperty("cardTitle", true);
    nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents);

    const QString metaText =
        protocolShortLabel(p.protocol) + " · " +
        (p.model.isEmpty() ? QStringLiteral("未填模型") : p.model);
    auto *metaLbl = new QLabel(metaText);
    metaLbl->setProperty("mutedText", true);
    metaLbl->setAttribute(Qt::WA_TransparentForMouseEvents);

    const bool isActive = p.id == activeProfileId;
    const bool configured = !p.apiKey.isEmpty() && !p.model.isEmpty();
    auto *badge = new QLabel(isActive     ? "当前使用"
                             : configured ? "已配置"
                                          : "未配置");
    badge->setProperty("badgeKind", isActive     ? "ready"
                                    : configured ? "configured"
                                                 : "empty");
    badge->setAttribute(Qt::WA_TransparentForMouseEvents);

    hl->addWidget(nameLbl);
    hl->addWidget(metaLbl, 1);
    hl->addWidget(badge);
    polishProfileList->setItemWidget(item, row);
  }
  if (editingProfileIdx >= 0 && editingProfileIdx < polishProfiles.size())
    polishProfileList->setCurrentRow(editingProfileIdx);
  delProfileBtn->setEnabled(polishProfiles.size() > 1);
  loadingProfileUi = prevLoading;
}

void PolishPage::updatePolishActiveBanner() {
  if (editingProfileIdx < 0 || editingProfileIdx >= polishProfiles.size())
    return;
  const bool isActive = polishProfiles[editingProfileIdx].id == activeProfileId;
  polishActiveBadge->setVisible(isActive);
  setActiveProfileBtn->setVisible(!isActive);
  if (isActive) {
    polishActiveHint->clear();
  } else {
    QString activeName = activeProfileId;
    for (const auto &p : polishProfiles) {
      if (p.id == activeProfileId) {
        activeName = p.name.isEmpty() ? protocolShortLabel(p.protocol) : p.name;
        break;
      }
    }
    polishActiveHint->setText(QString("当前使用：%1").arg(activeName));
  }
}

void PolishPage::addPolishProfile() {
  syncEditorToProfile();
  int num = 1;
  QSet<QString> names, ids;
  for (const auto &p : polishProfiles) {
    names.insert(p.name);
    ids.insert(p.id);
  }
  while (names.contains(QString("自定义实例 %1").arg(num)))
    ++num;
  PolishProfile next;
  do {
    next.id = "custom-" + QUuid::createUuid().toString(QUuid::Id128).left(8);
  } while (ids.contains(next.id));
  next.name = QString("自定义实例 %1").arg(num);
  next.protocol = QStringLiteral("openai_chat");
  next.reasoningEffort = QStringLiteral("low");
  polishProfiles.append(next);
  const int newIdx = static_cast<int>(polishProfiles.size()) - 1;
  editingProfileIdx = newIdx;
  refreshPolishProfileList();
  loadProfileToEditor(newIdx);
  polishNameEdit->setFocus();
  polishNameEdit->selectAll();
}

void PolishPage::removeCurrentPolishProfile() {
  if (polishProfiles.size() <= 1 || editingProfileIdx < 0 ||
      editingProfileIdx >= polishProfiles.size())
    return;
  const QString removedId = polishProfiles[editingProfileIdx].id;
  polishProfiles.removeAt(editingProfileIdx);
  const int nextIdx =
      std::min(editingProfileIdx, static_cast<int>(polishProfiles.size()) - 1);
  if (removedId == activeProfileId) {
    int preferred = nextIdx;
    for (int i = 0; i < polishProfiles.size(); ++i) {
      if (!polishProfiles[i].apiKey.isEmpty() &&
          !polishProfiles[i].model.isEmpty()) {
        preferred = i;
        break;
      }
    }
    activeProfileId = polishProfiles[preferred].id;
  }
  editingProfileIdx = -1;
  refreshPolishProfileList();
  loadProfileToEditor(nextIdx);
}

void PolishPage::updatePolishUi(bool rebuildThinking) {
  const QString proto = polishProtoCombo->currentData().toString();
  if (proto == "openai_chat") {
    polishBaseUrlEdit->setPlaceholderText(
        "默认 https://api.openai.com/v1/chat/completions");
    polishModelEdit->setPlaceholderText("例如：gpt-4.1-mini");
  } else if (proto == "anthropic_messages") {
    polishBaseUrlEdit->setPlaceholderText(
        "默认 https://api.anthropic.com/v1/messages");
    polishModelEdit->setPlaceholderText("例如：claude-sonnet-4-5");
  } else {
    polishBaseUrlEdit->setPlaceholderText(
        "默认 https://ark.cn-beijing.volces.com/api/v3/chat/completions");
    polishModelEdit->setPlaceholderText("例如：doubao-seed-1-6-flash-250615");
  }

  if (rebuildThinking) {
    const QString prev = polishThinkingCombo->currentData().toString();
    polishThinkingCombo->blockSignals(true);
    polishThinkingCombo->clear();
    if (proto == "volc_ark") {
      polishThinkingCombo->addItem("关闭", "disabled");
      polishThinkingCombo->addItem("开启", "enabled");
      polishThinkingCombo->addItem("自动", "auto");
      polishThinkingCombo->addItem("不传参数", "omit");
    } else if (proto == "openai_chat") {
      polishThinkingCombo->addItem("默认", "disabled");
      polishThinkingCombo->addItem("启用", "enabled");
    } else {
      polishThinkingCombo->addItem("关闭", "disabled");
      polishThinkingCombo->addItem("开启", "enabled");
    }
    const int idx = polishThinkingCombo->findData(prev);
    polishThinkingCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    polishThinkingCombo->blockSignals(false);
  }

  const QString thinking = polishThinkingCombo->currentData().toString();
  const bool showEffort = proto == "openai_chat" && thinking == "enabled";
  const bool showBudget =
      proto == "anthropic_messages" && thinking == "enabled";

  reasonForm->setRowVisible(effortRow, showEffort);
  reasonForm->setRowVisible(budgetRow, showBudget);
}

bool PolishPage::savePolishJson(QString &error, QJsonObject *config) {
  if (!polishReadable) {
    emit invalidInput();
    error = "现有 ark.json 无法读取或格式损坏，请先修复后再保存";
    return false;
  }
  syncEditorToProfile();
  const bool wantEnable = polishEnabledCheck->isChecked();
  const QString arkPath = configDir + "ark.json";
  const bool arkExists = !config && QFileInfo::exists(arkPath);

  int activeIdx = -1;
  bool anyConfigured = false;
  for (int i = 0; i < polishProfiles.size(); ++i) {
    const auto &p = polishProfiles[i];
    if (p.id == activeProfileId)
      activeIdx = i;
    if (!p.baseUrl.isEmpty() && !p.baseUrl.startsWith("https://") &&
        !p.baseUrl.startsWith("http://")) {
      emit invalidInput();
      loadProfileToEditor(i);
      error =
          QString("实例「%1」的接口地址必须以 https:// 或 http:// 开头")
              .arg(p.name.isEmpty() ? protocolShortLabel(p.protocol) : p.name);
      return false;
    }
    if (!p.apiKey.isEmpty() || !p.model.isEmpty() || !p.baseUrl.isEmpty() ||
        !p.systemPrompt.isEmpty())
      anyConfigured = true;
  }
  if (activeIdx < 0 && !polishProfiles.isEmpty()) {
    activeIdx = 0;
    activeProfileId = polishProfiles[0].id;
  }

  if (wantEnable) {
    if (activeIdx < 0 || polishProfiles[activeIdx].apiKey.isEmpty() ||
        polishProfiles[activeIdx].model.isEmpty()) {
      emit invalidInput();
      if (activeIdx >= 0)
        loadProfileToEditor(activeIdx);
      const QString label =
          activeIdx >= 0
              ? (polishProfiles[activeIdx].name.isEmpty()
                     ? protocolShortLabel(polishProfiles[activeIdx].protocol)
                     : polishProfiles[activeIdx].name)
              : QStringLiteral("默认");
      error =
          QString(
              "启用 AI 润色前，请为当前激活实例「%1」填写 API Key 和模型名称")
              .arg(label);
      return false;
    }
  }

  if (config || anyConfigured || arkExists || wantEnable ||
      polishAutoRetryCheck->isChecked()) {
    QJsonArray arr;
    for (const auto &p : polishProfiles) {
      arr.append(QJsonObject{
          {"id", p.id},
          {"name", p.name.isEmpty() ? protocolShortLabel(p.protocol) : p.name},
          {"protocol", p.protocol},
          {"base_url", p.baseUrl},
          {"api_key", p.apiKey},
          {"model", p.model},
          {"thinking", p.thinking},
          {"thinking_budget", p.thinkingBudget},
          {"reasoning_effort", p.reasoningEffort},
          {"max_tokens", p.maxTokens},
          {"timeout_base_sec", p.timeoutBaseSec},
          {"timeout_max_sec", p.timeoutMaxSec},
          {"system_prompt", p.systemPrompt},
      });
    }
    QJsonObject doc{
        {"active_profile", activeProfileId},
        {"auto_retry", polishAutoRetryCheck->isChecked()},
        {"profiles", arr},
    };
    if (config) {
      doc["enabled"] = wantEnable;
      (*config)["polish"] = doc;
      return true;
    }
    if (!writeOwnerOnlyFile(
            arkPath, QJsonDocument(doc).toJson(QJsonDocument::Indented), error))
      return false;
  }

  QFile flag(configDir + "polish.enabled");
  if (wantEnable) {
    if (!QDir().mkpath(configDir)) {
      error = "无法创建 VoiceType 配置目录";
      return false;
    }
    if (!flag.exists() &&
        !flag.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
      error = "无法开启润色开关文件 polish.enabled";
      return false;
    }
    flag.close();
  } else if (flag.exists() && !flag.remove()) {
    error = "无法关闭润色开关文件 polish.enabled";
    return false;
  }
  return true;
}

QList<PolishProfile> PolishPage::currentProfiles() {
  syncEditorToProfile();
  return polishProfiles;
}

#ifndef VOICETYPE_FIXTURE
void PolishPage::testPolishConnection() {
  syncEditorToProfile();
  if (editingProfileIdx < 0 || editingProfileIdx >= polishProfiles.size())
    return;
  const auto &profile = polishProfiles[editingProfileIdx];
  testPolish(network, profile, testPolishBtn, testPolishStatus,
             [this, testedId = profile.id] {
               return editingProfileIdx >= 0 &&
                      editingProfileIdx < polishProfiles.size() &&
                      polishProfiles[editingProfileIdx].id == testedId;
             });
}
#endif
} // namespace vt
