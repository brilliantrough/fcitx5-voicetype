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
#include <QVBoxLayout>
#include <algorithm>
namespace vt {
PolishPage::PolishPage(const VoiceConfig &config, const QString &dir)
    : source(config), configDir(dir) {

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 20, 28, 24);
  layout->setSpacing(14);

  auto *listCard = makeCard("润色开关与模型实例",
                            "可为不同协议/厂商分别保存独立的 API Key "
                            "与参数，互不覆盖；点击任一实例查看或编辑，并挑选一"
                            "个作为当前实际使用的润色实例");
  auto *listCardLayout = qobject_cast<QVBoxLayout *>(listCard->layout());

  auto *topBar = new QHBoxLayout;
  topBar->setSpacing(8);
  polishEnabledCheck =
      new QCheckBox("启用 AI 文本润色（与悬浮条星星按钮同步）");
  addProfileBtn = new QPushButton("+ 新建实例");
  addProfileBtn->setObjectName("secondaryBtn");
  addProfileBtn->setCursor(Qt::PointingHandCursor);
  delProfileBtn = new QPushButton("删除所选");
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
  setActiveProfileBtn = new QPushButton("设为当前润色实例");
  setActiveProfileBtn->setObjectName("setActiveProfileBtn");
  setActiveProfileBtn->setProperty("accentOutline", true);
  setActiveProfileBtn->setCursor(Qt::PointingHandCursor);
  activeBar->addWidget(polishActiveBadge);
  activeBar->addWidget(polishActiveHint, 1);
  activeBar->addWidget(setActiveProfileBtn);
  listCardLayout->addLayout(activeBar);
  layout->addWidget(listCard);

  auto *mainCard =
      makeCard("实例连接与模型",
               "正在编辑上方选中的实例；每个实例单独保存模型、凭据和请求参数");
  auto *mainForm = new QFormLayout;
  mainForm->setSpacing(10);
  mainForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  polishNameEdit = new QLineEdit;
  polishNameEdit->setPlaceholderText(
      "例如：火山方舟 · 豆包、OpenAI · o4-mini、Claude 思考");
  mainForm->addRow("实例名称", polishNameEdit);

  polishProtoCombo = new QComboBox;
  polishProtoCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  polishProtoCombo->addItem("火山方舟 · Chat Completions", "volc_ark");
  polishProtoCombo->addItem("OpenAI Chat Completions 兼容协议", "openai_chat");
  polishProtoCombo->addItem("Anthropic Messages 协议", "anthropic_messages");
  mainForm->addRow("API 协议", polishProtoCombo);

  auto *urlCol = new QVBoxLayout;
  urlCol->setSpacing(4);
  polishBaseUrlEdit = new QLineEdit;
  polishEndpointHint = new QLabel;
  polishEndpointHint->setProperty("mutedText", true);
  polishEndpointHint->setWordWrap(true);
  urlCol->addWidget(polishBaseUrlEdit);
  urlCol->addWidget(polishEndpointHint);
  mainForm->addRow("Base URL / Endpoint", urlCol);

  auto *keyWrap = new QWidget;
  auto *keyRow = new QHBoxLayout(keyWrap);
  keyRow->setContentsMargins(0, 0, 0, 0);
  keyRow->setSpacing(6);
  polishApiKeyEdit = new QLineEdit;
  polishApiKeyEdit->setEchoMode(QLineEdit::Password);
  polishApiKeyEdit->setPlaceholderText("输入本实例独立的 API Key");
  polishKeyToggleBtn = new QPushButton("显示");
  polishKeyToggleBtn->setObjectName("ghostBtn");
  polishKeyToggleBtn->setFixedWidth(56);
  polishKeyToggleBtn->setCursor(Qt::PointingHandCursor);
  connect(polishKeyToggleBtn, &QPushButton::clicked, this, [this] {
    const bool hidden = polishApiKeyEdit->echoMode() == QLineEdit::Password;
    polishApiKeyEdit->setEchoMode(hidden ? QLineEdit::Normal
                                         : QLineEdit::Password);
    polishKeyToggleBtn->setText(hidden ? "隐藏" : "显示");
  });
  keyRow->addWidget(polishApiKeyEdit, 1);
  keyRow->addWidget(polishKeyToggleBtn);
  mainForm->addRow("API Key", keyWrap);

  polishModelEdit = new QLineEdit;
  mainForm->addRow("模型名称 (Model)", polishModelEdit);

  auto *testRow = new QHBoxLayout;
  testRow->setSpacing(10);
  testPolishBtn = new QPushButton("测试当前实例连接");
  testPolishBtn->setObjectName("secondaryBtn");
  testPolishBtn->setCursor(Qt::PointingHandCursor);
  testPolishBtn->setToolTip(
      "点击后才会向当前编辑的实例发送一条简短测试文本，可能产生少量模型调用费"
      "用");
  testPolishStatus = new QLabel("仅在手动点击时发送一条短句验证连通性");
  testPolishStatus->setProperty("mutedText", true);
  testPolishStatus->setWordWrap(true);
  testRow->addWidget(testPolishBtn);
  testRow->addWidget(testPolishStatus, 1);
  mainForm->addRow("连通性验证", testRow);

  qobject_cast<QVBoxLayout *>(mainCard->layout())->addLayout(mainForm);
  layout->addWidget(mainCard);

  auto *reasonCard = makeCard("推理 / 思考链与超时控制",
                              "每个实例拥有独立的思考链与超时配置；启用思考链时"
                              "建议将基础/上限超时适当调高");
  reasonForm = new QFormLayout;
  reasonForm->setSpacing(10);
  reasonForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  polishThinkingCombo = new QComboBox;
  polishThinkingCombo->setSizePolicy(QSizePolicy::Expanding,
                                     QSizePolicy::Fixed);
  reasonForm->addRow("思考链模式", polishThinkingCombo);

  effortRow = new QWidget;
  auto *effortLayout = new QHBoxLayout(effortRow);
  effortLayout->setContentsMargins(0, 0, 0, 0);
  polishEffortCombo = new QComboBox;
  polishEffortCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  polishEffortCombo->addItem("由服务端决定（不传 reasoning_effort）",
                             "default");
  polishEffortCombo->addItem("极轻 (minimal)", "minimal");
  polishEffortCombo->addItem("低 (low，推荐语音润色)", "low");
  polishEffortCombo->addItem("中 (medium)", "medium");
  polishEffortCombo->addItem("高 (high)", "high");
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
  reasonForm->addRow("思考预算 (budget_tokens)", budgetRow);

  polishMaxTokensSpin = new QSpinBox;
  polishMaxTokensSpin->setRange(0, 65536);
  polishMaxTokensSpin->setSingleStep(256);
  polishMaxTokensSpin->setSpecialValueText("默认（不限制 / Anthropic 2048）");
  polishMaxTokensSpin->setValue(0);
  reasonForm->addRow("最大输出 Token", polishMaxTokensSpin);

  auto *timeoutRow = new QHBoxLayout;
  timeoutRow->setSpacing(10);
  polishTimeoutBaseSpin = new QSpinBox;
  polishTimeoutBaseSpin->setRange(3, 60);
  polishTimeoutBaseSpin->setSuffix(" 秒");
  polishTimeoutBaseSpin->setValue(5);
  polishTimeoutMaxSpin = new QSpinBox;
  polishTimeoutMaxSpin->setRange(3, 120);
  polishTimeoutMaxSpin->setSuffix(" 秒");
  polishTimeoutMaxSpin->setValue(30);
  timeoutRow->addWidget(new QLabel("基础"));
  timeoutRow->addWidget(polishTimeoutBaseSpin);
  timeoutRow->addWidget(new QLabel("上限"));
  timeoutRow->addWidget(polishTimeoutMaxSpin);
  timeoutRow->addStretch(1);
  reasonForm->addRow("润色超时（每字 +20ms）", timeoutRow);

  qobject_cast<QVBoxLayout *>(reasonCard->layout())->addLayout(reasonForm);
  layout->addWidget(reasonCard);

  auto *promptCard = makeCard("自定义系统提示词（可选）",
                              "留空则使用内置的中文口述校对提示词；热词与已启用"
                              "的个人错词本仍会自动附加在末尾");
  auto *promptTop = new QHBoxLayout;
  promptTop->addStretch(1);
  auto *resetPromptBtn = new QPushButton("恢复默认提示词");
  resetPromptBtn->setObjectName("ghostBtn");
  resetPromptBtn->setCursor(Qt::PointingHandCursor);
  connect(resetPromptBtn, &QPushButton::clicked, this,
          [this] { polishPromptEdit->clear(); });
  promptTop->addWidget(resetPromptBtn);
  qobject_cast<QVBoxLayout *>(promptCard->layout())->addLayout(promptTop);

  polishPromptEdit = new QPlainTextEdit;
  polishPromptEdit->setFixedHeight(96);
  polishPromptEdit->setPlaceholderText(
      "留空使用默认校对规则（忠实原意、纠同音错字、去口头禅、保留数字/代码/"
      "命令，单行输出）");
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
  connect(polishBaseUrlEdit, &QLineEdit::textChanged, this,
          [this] { updatePolishUi(false); });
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
  auto obj = source.root.value("polish").toObject();
  polishEnabledCheck->setChecked(
      source.unified() ? obj.value("enabled").toBool()
                       : QFileInfo::exists(configDir + "polish.enabled"));

  auto makeStarters = [&] {
    PolishProfile volc;
    volc.id = QStringLiteral("volc_ark");
    volc.name = QStringLiteral("火山方舟（默认）");
    volc.protocol = QStringLiteral("volc_ark");
    volc.timeoutBaseSec = 5;
    volc.timeoutMaxSec = 30;

    PolishProfile oai;
    oai.id = QStringLiteral("openai_chat");
    oai.name = QStringLiteral("OpenAI 兼容");
    oai.protocol = QStringLiteral("openai_chat");
    oai.reasoningEffort = QStringLiteral("low");
    oai.timeoutBaseSec = 10;
    oai.timeoutMaxSec = 45;

    PolishProfile ant;
    ant.id = QStringLiteral("anthropic_messages");
    ant.name = QStringLiteral("Anthropic Claude");
    ant.protocol = QStringLiteral("anthropic_messages");
    ant.maxTokens = 2048;
    ant.timeoutBaseSec = 10;
    ant.timeoutMaxSec = 45;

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
    p.timeoutBaseSec = std::clamp(o["timeout_base_sec"].toInt(5), 3, 60);
    p.timeoutMaxSec =
        std::clamp(o["timeout_max_sec"].toInt(30), p.timeoutBaseSec, 120);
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
  if (polishKeyToggleBtn)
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
  polishTimeoutBaseSpin->setValue(std::clamp(p.timeoutBaseSec, 3, 60));
  polishTimeoutMaxSpin->setValue(
      std::clamp(p.timeoutMaxSec, polishTimeoutBaseSpin->value(), 120));
  polishPromptEdit->setPlainText(p.systemPrompt);
  testPolishStatus->setText(
      "仅在手动点击时发送一条短句验证当前编辑实例的连通性");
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
    polishActiveHint->setText("实际语音听写开启 AI 润色时，将使用此实例");
  } else {
    QString activeName = activeProfileId;
    for (const auto &p : polishProfiles) {
      if (p.id == activeProfileId) {
        activeName = p.name.isEmpty() ? protocolShortLabel(p.protocol) : p.name;
        break;
      }
    }
    polishActiveHint->setText(
        QString("当前正在编辑备用实例；实际听写仍使用「%1」").arg(activeName));
  }
}

void PolishPage::addPolishProfile() {
  syncEditorToProfile();
  int num = 1;
  QSet<QString> ids;
  for (const auto &p : polishProfiles)
    ids.insert(p.id);
  while (ids.contains(QString("custom-%1").arg(num)))
    ++num;
  PolishProfile next;
  next.id = QString("custom-%1").arg(num);
  next.name = QString("自定义实例 %1").arg(num);
  next.protocol = QStringLiteral("openai_chat");
  next.reasoningEffort = QStringLiteral("low");
  next.timeoutBaseSec = 10;
  next.timeoutMaxSec = 45;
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
        "留空默认 https://api.openai.com/v1/chat/completions（也可填代理到 "
        "/v1）");
    polishModelEdit->setPlaceholderText(
        "例如：gpt-4.1-mini、o4-mini、deepseek-reasoner");
  } else if (proto == "anthropic_messages") {
    polishBaseUrlEdit->setPlaceholderText(
        "留空默认 https://api.anthropic.com/v1/messages（也可填代理根地址）");
    polishModelEdit->setPlaceholderText(
        "例如：claude-sonnet-4-5、claude-3-7-sonnet-latest");
  } else {
    polishBaseUrlEdit->setPlaceholderText(
        "留空默认 https://ark.cn-beijing.volces.com/api/v3/chat/completions");
    polishModelEdit->setPlaceholderText(
        "例如：doubao-seed-1-6-flash-250615 或方舟推理接入点 ID");
  }
  polishEndpointHint->setText(
      "实际请求地址：" +
      normalizePolishEndpoint(proto, polishBaseUrlEdit->text()));

  if (rebuildThinking) {
    const QString prev = polishThinkingCombo->currentData().toString();
    polishThinkingCombo->blockSignals(true);
    polishThinkingCombo->clear();
    if (proto == "volc_ark") {
      polishThinkingCombo->addItem("关闭思考（推荐，低延迟）", "disabled");
      polishThinkingCombo->addItem("开启深度思考 (enabled)", "enabled");
      polishThinkingCombo->addItem("模型自动决定 (auto)", "auto");
      polishThinkingCombo->addItem("不发送 thinking 字段 (omit)", "omit");
    } else if (proto == "openai_chat") {
      polishThinkingCombo->addItem("默认 / 不传推理参数", "disabled");
      polishThinkingCombo->addItem("启用推理参数 (reasoning_effort)",
                                   "enabled");
    } else {
      polishThinkingCombo->addItem("关闭 Extended Thinking", "disabled");
      polishThinkingCombo->addItem("开启 Extended Thinking", "enabled");
    }
    const int idx = polishThinkingCombo->findData(prev);
    polishThinkingCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    polishThinkingCombo->blockSignals(false);
  }

  const QString thinking = polishThinkingCombo->currentData().toString();
  const bool showEffort = proto == "openai_chat" && thinking == "enabled";
  const bool showBudget =
      proto == "anthropic_messages" && thinking == "enabled";
  if (reasonForm) {
    reasonForm->setRowVisible(effortRow, showEffort);
    reasonForm->setRowVisible(budgetRow, showBudget);
  }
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
          QString("实例「%1」的 Base URL 必须以 https:// 或 http:// 开头")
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

  if (config || anyConfigured || arkExists || wantEnable) {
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
