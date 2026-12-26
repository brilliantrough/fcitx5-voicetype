#include "asr_page.h"
#include "settings_theme.h"

#include "config/secure_io.h"
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
namespace vt {
constexpr auto kDefaultVolcPlanUrl =
    "wss://openspeech.bytedance.com/api/v3/plan/sauc/bigmodel_async";
constexpr auto kDefaultVolcSpeechUrl =
    "wss://openspeech.bytedance.com/api/v3/sauc/bigmodel_async";
constexpr auto kDefaultVolcResV2 = "volc.seedasr.sauc.duration";
constexpr auto kDefaultVolcResV1 = "volc.bigasr.sauc.duration";
static QPushButton *makeProviderCard(const QString &title, const QString &badge,
                                     bool ready, const QString &desc) {
  auto *btn = new QPushButton;
  btn->setCheckable(true);
  btn->setCursor(Qt::PointingHandCursor);
  btn->setProperty("asrCard", true);
  btn->setMinimumHeight(86);
  btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  auto *box = new QVBoxLayout(btn);
  box->setContentsMargins(14, 12, 14, 12);
  box->setSpacing(6);

  auto *top = new QHBoxLayout;
  top->setSpacing(8);
  auto *nameLbl = new QLabel(title);
  nameLbl->setProperty("cardTitle", true);
  nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
  auto *pill = new QLabel(badge);
  pill->setProperty("badgeKind", ready ? "ready" : "planned");
  pill->setAttribute(Qt::WA_TransparentForMouseEvents);
  top->addWidget(nameLbl, 1);
  top->addWidget(pill, 0, Qt::AlignRight | Qt::AlignVCenter);
  box->addLayout(top);

  auto *descLbl = new QLabel(desc);
  descLbl->setProperty("mutedText", true);
  descLbl->setWordWrap(true);
  descLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
  box->addWidget(descLbl);
  return btn;
}

AsrPage::AsrPage(const VoiceConfig &config, const QString &dir)
    : source(config), configDir(dir) {

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 20, 28, 24);
  layout->setSpacing(14);

  auto *selectCard = makeCard(
      "语音识别服务商",
      "预置 4 类常用流式/本地识别引擎；当前运行时默认并推荐使用火山引擎");
  auto *grid = new QGridLayout;
  grid->setSpacing(10);
  asrGroup = new QButtonGroup(this);
  asrGroup->setExclusive(true);

  struct ProviderMeta {
    const char *id;
    const char *title;
    const char *badge;
    bool ready;
    const char *desc;
  };
  const ProviderMeta providers[] = {
      {"volcengine", "火山引擎 · 豆包流式 ASR", "已可用", true,
       "Seed-ASR 2.0 / 1.0 双向流式识别，支持热词、标点、ITN 与两遍纠错"},
      {"openai_realtime", "OpenAI Realtime", "即将接入", false,
       "OpenAI Realtime WebSocket 实时转写，预置接口与模型参数"},
      {"iflytek", "讯飞流式语音", "即将接入", false,
       "科大讯飞实时语音听写 IAT / RTASR，预置三元组凭据配置"},
      {"local_onnx", "本地 ONNX 引擎", "即将接入", false,
       "离线 Sherpa-ONNX / SenseVoice / Paraformer，预置本地模型目录"},
  };
  for (int i = 0; i < 4; ++i) {
    const auto &p = providers[i];
    auto *card =
        makeProviderCard(QString::fromUtf8(p.title), QString::fromUtf8(p.badge),
                         p.ready, QString::fromUtf8(p.desc));
    card->setProperty("providerId", QString::fromLatin1(p.id));
    asrGroup->addButton(card, i);
    grid->addWidget(card, i / 2, i % 2);
    connect(card, &QPushButton::clicked, this,
            [this, id = QString::fromLatin1(p.id)] { updateAsrUi(id); });
  }
  qobject_cast<QVBoxLayout *>(selectCard->layout())->addLayout(grid);

  asrPlannedBanner = new QFrame;
  asrPlannedBanner->setObjectName("plannedBanner");
  auto *bannerLayout = new QHBoxLayout(asrPlannedBanner);
  bannerLayout->setContentsMargins(12, 9, 12, 9);
  asrPlannedText = new QLabel;
  asrPlannedText->setWordWrap(true);
  bannerLayout->addWidget(asrPlannedText);
  asrPlannedBanner->hide();
  selectCard->layout()->addWidget(asrPlannedBanner);
  layout->addWidget(selectCard);

  // Per-provider detail stack
  asrStack = new QStackedWidget;

  // 0: VolcEngine
  auto *volcCard =
      makeCard("火山引擎配置",
               "填写任意一个密钥即可使用；同时填写时优先尝试火山方舟 Agent "
               "Plan（2.0），再回退豆包控制台（2.0 → 1.0）");
  auto *volcForm = new QFormLayout;
  volcForm->setSpacing(10);
  volcForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  volcForm->addRow(
      "方舟 Agent Plan Key",
      makeSecretInput(volcArkKeyEdit, "ark-...（推荐，2.0 套餐网关）"));
  volcForm->addRow(
      "豆包语音 Console Key",
      makeSecretInput(volcSpeechKeyEdit, "火山豆包语音控制台 API Key"));
  auto *advLbl = new QLabel("高级网关覆写（可选，留空自动使用官方默认地址）");
  advLbl->setProperty("sectionMini", true);
  volcForm->addRow(advLbl);
  volcPlanUrlEdit = new QLineEdit;
  volcPlanUrlEdit->setPlaceholderText(QString::fromLatin1(kDefaultVolcPlanUrl));
  volcSpeechUrlEdit = new QLineEdit;
  volcSpeechUrlEdit->setPlaceholderText(
      QString::fromLatin1(kDefaultVolcSpeechUrl));
  volcResV2Edit = new QLineEdit;
  volcResV2Edit->setPlaceholderText(QString::fromLatin1(kDefaultVolcResV2));
  volcResV1Edit = new QLineEdit;
  volcResV1Edit->setPlaceholderText(QString::fromLatin1(kDefaultVolcResV1));
  volcForm->addRow("Plan WebSocket URL", volcPlanUrlEdit);
  volcForm->addRow("Speech WebSocket URL", volcSpeechUrlEdit);
  volcForm->addRow("Resource ID (2.0)", volcResV2Edit);
  volcForm->addRow("Resource ID (1.0)", volcResV1Edit);
  qobject_cast<QVBoxLayout *>(volcCard->layout())->addLayout(volcForm);
  asrStack->addWidget(volcCard);

  // 1: OpenAI Realtime (preset)
  auto *oaiCard = makeCard("OpenAI Realtime 预置配置",
                           "凭据仅保存在本机配置中，适配器上线后直接生效");
  auto *oaiForm = new QFormLayout;
  oaiForm->setSpacing(10);
  oaiForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  openaiAsrUrlEdit = new QLineEdit;
  openaiAsrUrlEdit->setPlaceholderText("wss://api.openai.com/v1/realtime");
  openaiAsrModelEdit = new QLineEdit;
  openaiAsrModelEdit->setPlaceholderText("gpt-4o-transcribe");
  openaiAsrLangEdit = new QLineEdit;
  openaiAsrLangEdit->setPlaceholderText("zh");
  oaiForm->addRow("Realtime Endpoint", openaiAsrUrlEdit);
  oaiForm->addRow("API Key", makeSecretInput(openaiAsrKeyEdit, "sk-..."));
  oaiForm->addRow("转写模型", openaiAsrModelEdit);
  oaiForm->addRow("默认语言", openaiAsrLangEdit);
  qobject_cast<QVBoxLayout *>(oaiCard->layout())->addLayout(oaiForm);
  asrStack->addWidget(oaiCard);

  // 2: iFlytek (preset)
  auto *xfCard = makeCard(
      "讯飞流式语音预置配置",
      "支持讯飞开放平台语音听写（流式版）鉴权参数，保存在 0600 权限配置文件中");
  auto *xfForm = new QFormLayout;
  xfForm->setSpacing(10);
  xfForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  iflytekUrlEdit = new QLineEdit;
  iflytekUrlEdit->setPlaceholderText("wss://iat-api.xfyun.cn/v2/iat");
  iflytekAppIdEdit = new QLineEdit;
  iflytekAppIdEdit->setPlaceholderText("控制台分配的 AppID");
  iflytekLangEdit = new QLineEdit;
  iflytekLangEdit->setPlaceholderText("zh_cn");
  xfForm->addRow("WebSocket 地址", iflytekUrlEdit);
  xfForm->addRow("App ID", iflytekAppIdEdit);
  xfForm->addRow("API Key", makeSecretInput(iflytekKeyEdit, "讯飞 APIKey"));
  xfForm->addRow("API Secret",
                 makeSecretInput(iflytekSecretEdit, "讯飞 APISecret"));
  xfForm->addRow("语种", iflytekLangEdit);
  qobject_cast<QVBoxLayout *>(xfCard->layout())->addLayout(xfForm);
  asrStack->addWidget(xfCard);

  // 3: Local ONNX (preset)
  auto *onnxCard = makeCard(
      "本地 ONNX 引擎预置配置",
      "完全本地推理，不上传任何音频；预置模型目录与线程配置供后续本地引擎读取");
  auto *onnxForm = new QFormLayout;
  onnxForm->setSpacing(10);
  onnxForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  onnxDirEdit = new QLineEdit;
  onnxDirEdit->setPlaceholderText(
      "~/.local/share/VoiceType/models/sherpa-onnx-sense-voice");
  onnxArchCombo = new QComboBox;
  onnxArchCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  onnxArchCombo->addItem("SenseVoice（中英粤日韩）", "sense_voice");
  onnxArchCombo->addItem("Paraformer 流式中文", "paraformer");
  onnxArchCombo->addItem("Whisper ONNX", "whisper");
  onnxThreadsSpin = new QSpinBox;
  onnxThreadsSpin->setRange(1, 16);
  onnxThreadsSpin->setValue(4);
  onnxDeviceCombo = new QComboBox;
  onnxDeviceCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  onnxDeviceCombo->addItem("CPU（通用兼容）", "cpu");
  onnxDeviceCombo->addItem("CUDA GPU", "cuda");
  onnxForm->addRow("模型目录", onnxDirEdit);
  onnxForm->addRow("模型架构", onnxArchCombo);
  onnxForm->addRow("推理线程数", onnxThreadsSpin);
  onnxForm->addRow("计算设备", onnxDeviceCombo);
  qobject_cast<QVBoxLayout *>(onnxCard->layout())->addLayout(onnxForm);
  asrStack->addWidget(onnxCard);

  layout->addWidget(asrStack);
  layout->addStretch(1);
}

void AsrPage::loadAsrJson() {
  asrReadable = true;
  currentAsrProvider = QStringLiteral("volcengine");
  auto obj = source.root.value("asr").toObject();
  if (!source.unified()) {
    bool exists = false;
    const auto raw = readRegularFile(configDir + "asr.json", exists);
    if (!raw) {
      asrReadable = false;
      emit feedback("无法读取 asr.json（符号链接或权限不足）", "error");
      return;
    }
    if (!exists || raw->trimmed().isEmpty())
      return;
    const auto doc = QJsonDocument::fromJson(*raw);
    if (!doc.isObject()) {
      asrReadable = false;
      emit feedback("asr.json 格式损坏，为避免覆盖将不会自动改写它", "error");
      return;
    }
    obj = doc.object();
  }
  const auto prov = obj["provider"].toString().trimmed();
  if (prov == "volcengine" || prov == "openai_realtime" || prov == "iflytek" ||
      prov == "local_onnx")
    currentAsrProvider = prov;

  const auto volc = obj["volcengine"].toObject();
  if (source.unified()) {
    volcArkKeyEdit->setText(volc["ark_api_key"].toString());
    volcSpeechKeyEdit->setText(volc["speech_api_key"].toString());
  }
  volcPlanUrlEdit->setText(volc["plan_url"].toString());
  volcSpeechUrlEdit->setText(volc["speech_url"].toString());
  volcResV2Edit->setText(volc["resource_v2"].toString());
  volcResV1Edit->setText(volc["resource_v1"].toString());

  const auto oai = obj["openai_realtime"].toObject();
  openaiAsrUrlEdit->setText(oai["endpoint"].toString());
  openaiAsrKeyEdit->setText(oai["api_key"].toString());
  openaiAsrModelEdit->setText(oai["model"].toString());
  openaiAsrLangEdit->setText(oai["language"].toString());

  const auto xf = obj["iflytek"].toObject();
  iflytekUrlEdit->setText(xf["endpoint"].toString());
  iflytekAppIdEdit->setText(xf["app_id"].toString());
  iflytekKeyEdit->setText(xf["api_key"].toString());
  iflytekSecretEdit->setText(xf["api_secret"].toString());
  iflytekLangEdit->setText(xf["language"].toString());

  const auto onnx = obj["local_onnx"].toObject();
  onnxDirEdit->setText(onnx["model_dir"].toString());
  const int archIdx = onnxArchCombo->findData(onnx["architecture"].toString());
  if (archIdx >= 0)
    onnxArchCombo->setCurrentIndex(archIdx);
  onnxThreadsSpin->setValue(std::clamp(onnx["threads"].toInt(4), 1, 16));
  const int devIdx = onnxDeviceCombo->findData(onnx["device"].toString());
  if (devIdx >= 0)
    onnxDeviceCombo->setCurrentIndex(devIdx);
}

void AsrPage::updateAsrUi(const QString &provider) {
  currentAsrProvider = provider;
  int stackIdx = 0;
  for (auto *btn : asrGroup->buttons()) {
    const bool match = btn->property("providerId").toString() == provider;
    btn->setChecked(match);
    if (match)
      stackIdx = asrGroup->id(btn);
  }
  asrStack->setCurrentIndex(stackIdx);
  if (provider == "volcengine") {
    asrPlannedBanner->hide();
  } else {
    const QString name = provider == "openai_realtime" ? "OpenAI Realtime"
                         : provider == "iflytek"       ? "讯飞流式语音"
                                                       : "本地 ONNX 引擎";
    asrPlannedText->setText(
        QString("「%1」已预置配置项，适配器尚未接入。您可以先保存配置；"
                "日常听写请切回「火山引擎」，您的火山引擎密钥会被完整保留。")
            .arg(name));
    asrPlannedBanner->show();
  }
}

bool AsrPage::saveAsrJson(QString &error, QJsonObject *config) {
  if (!asrReadable) {
    emit invalidInput();
    error = "现有 asr.json 无法读取或格式损坏，请先修复后再保存";
    return false;
  }
  auto checkWs = [&](const QString &url, const QString &label) -> bool {
    const QString u = url.trimmed();
    if (!u.isEmpty() && !u.startsWith("wss://") && !u.startsWith("ws://")) {
      emit invalidInput();
      error = label + " 必须以 wss:// 或 ws:// 开头";
      return false;
    }
    return true;
  };
  if (!checkWs(volcPlanUrlEdit->text(), "Plan WebSocket URL") ||
      !checkWs(volcSpeechUrlEdit->text(), "Speech WebSocket URL") ||
      !checkWs(openaiAsrUrlEdit->text(), "OpenAI Realtime Endpoint") ||
      !checkWs(iflytekUrlEdit->text(), "讯飞 WebSocket 地址"))
    return false;

  QJsonObject doc{
      {"provider", currentAsrProvider},
      {"volcengine",
       QJsonObject{
           {"plan_url", volcPlanUrlEdit->text().trimmed()},
           {"speech_url", volcSpeechUrlEdit->text().trimmed()},
           {"resource_v2", volcResV2Edit->text().trimmed()},
           {"resource_v1", volcResV1Edit->text().trimmed()},
       }},
      {"openai_realtime",
       QJsonObject{
           {"endpoint", openaiAsrUrlEdit->text().trimmed()},
           {"api_key", openaiAsrKeyEdit->text().trimmed()},
           {"model", openaiAsrModelEdit->text().trimmed()},
           {"language", openaiAsrLangEdit->text().trimmed()},
       }},
      {"iflytek",
       QJsonObject{
           {"endpoint", iflytekUrlEdit->text().trimmed()},
           {"app_id", iflytekAppIdEdit->text().trimmed()},
           {"api_key", iflytekKeyEdit->text().trimmed()},
           {"api_secret", iflytekSecretEdit->text().trimmed()},
           {"language", iflytekLangEdit->text().trimmed()},
       }},
      {"local_onnx",
       QJsonObject{
           {"model_dir", onnxDirEdit->text().trimmed()},
           {"architecture", onnxArchCombo->currentData().toString()},
           {"threads", onnxThreadsSpin->value()},
           {"device", onnxDeviceCombo->currentData().toString()},
       }},
  };
  if (config) {
    auto volc = doc["volcengine"].toObject();
    volc["ark_api_key"] = volcArkKeyEdit->text().trimmed();
    volc["speech_api_key"] = volcSpeechKeyEdit->text().trimmed();
    doc["volcengine"] = volc;
    (*config)["asr"] = doc;
    return true;
  }
  return writeOwnerOnlyFile(configDir + "asr.json",
                            QJsonDocument(doc).toJson(QJsonDocument::Indented),
                            error);
}

#ifndef Q_OS_WIN
void AsrPage::loadIni(const FcitxValues &values) {
  volcArkKeyEdit->setText(values.arkKey);
  volcSpeechKeyEdit->setText(values.speechKey);
}
void AsrPage::collectIni(FcitxValues &values) const {
  values.arkKey = volcArkKeyEdit->text();
  values.speechKey = volcSpeechKeyEdit->text();
}
#endif
} // namespace vt
