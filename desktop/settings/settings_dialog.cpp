#include "settings/settings_dialog.h"
#include "ui/skin.h"
#ifdef _MSC_VER
// The legacy WordBook widget uses local 'data' variables like QWidget::data.
#pragma warning(push)
#pragma warning(disable : 4458)
#endif
#include "wordbook.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QMessageBox>
#include <QScopeGuard>
#ifndef Q_OS_WIN
#include <QDBusConnection>
#include <QDBusMessage>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include "windows/win_secfile.h"
#include <mmdeviceapi.h>
#include <wrl/client.h>

// Requires DEFINE_PROPERTYKEY from mmdeviceapi.h via propsys.h.
#include <functiondiscoverykeys_devpkey.h>
#endif
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace {

constexpr auto kDefaultArkUrl =
    "https://ark.cn-beijing.volces.com/api/v3/chat/completions";
constexpr auto kDefaultOpenAiUrl = "https://api.openai.com/v1/chat/completions";
constexpr auto kDefaultAnthropicUrl = "https://api.anthropic.com/v1/messages";
constexpr auto kDefaultVolcPlanUrl =
    "wss://openspeech.bytedance.com/api/v3/plan/sauc/bigmodel_async";
constexpr auto kDefaultVolcSpeechUrl =
    "wss://openspeech.bytedance.com/api/v3/sauc/bigmodel_async";
constexpr auto kDefaultVolcResV2 = "volc.seedasr.sauc.duration";
constexpr auto kDefaultVolcResV1 = "volc.bigasr.sauc.duration";

#ifndef Q_OS_WIN
QString sanitizeSingleLine(QString s) {
  s.replace('\r', ' ');
  s.replace('\n', ' ');
  return s.trimmed();
}

#endif

QIcon makeNavIcon(int index, const QColor &color) {
  QPixmap pm(36, 36);
  pm.setDevicePixelRatio(2.0);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  QPen pen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);
  switch (index) {
  case 0: // Sliders (General)
    p.drawLine(3, 5, 15, 5);
    p.drawLine(3, 9, 15, 9);
    p.drawLine(3, 13, 15, 13);
    p.setBrush(color);
    p.drawEllipse(QPointF(6.5, 5), 1.6, 1.6);
    p.drawEllipse(QPointF(12.0, 9), 1.6, 1.6);
    p.drawEllipse(QPointF(8.0, 13), 1.6, 1.6);
    break;
  case 1: // Microphone (ASR)
    p.drawRoundedRect(QRectF(6.5, 2.5, 5.0, 7.5), 2.5, 2.5);
    p.drawArc(QRectF(4.2, 5.5, 9.6, 7.2), 180 * 16, 180 * 16);
    p.drawLine(QPointF(9, 12.7), QPointF(9, 15.5));
    p.drawLine(QPointF(6.5, 15.5), QPointF(11.5, 15.5));
    break;
  case 2: // Sparkles (AI Polish)
    p.drawLine(QPointF(8, 2.5), QPointF(8, 13.5));
    p.drawLine(QPointF(2.5, 8), QPointF(13.5, 8));
    p.drawLine(QPointF(13.5, 2.5), QPointF(13.5, 6.5));
    p.drawLine(QPointF(11.5, 4.5), QPointF(15.5, 4.5));
    break;
  case 3: // Book (WordBook)
    p.drawRoundedRect(QRectF(3.5, 2.5, 11.0, 13.0), 1.8, 1.8);
    p.drawLine(QPointF(6.5, 2.5), QPointF(6.5, 15.5));
    p.drawLine(QPointF(8.5, 6.5), QPointF(12.2, 6.5));
    p.drawLine(QPointF(8.5, 9.5), QPointF(12.2, 9.5));
    break;
  case 4: // Compare (Diff)
    p.drawRoundedRect(QRectF(2.5, 3.0, 13.0, 12.0), 2.0, 2.0);
    p.drawLine(QPointF(9.0, 3.0), QPointF(9.0, 15.0));
    p.drawLine(QPointF(4.8, 7.0), QPointF(7.2, 7.0));
    p.drawLine(QPointF(10.8, 7.0), QPointF(13.2, 7.0));
    p.drawLine(QPointF(10.8, 10.5), QPointF(13.2, 10.5));
    break;
  default: // Palette / Appearance
    p.drawRoundedRect(QRectF(2.5, 4.5, 13.0, 9.0), 4.5, 4.5);
    p.setBrush(color);
    p.drawEllipse(QPointF(6.5, 9.0), 1.5, 1.5);
    p.drawEllipse(QPointF(11.5, 9.0), 1.5, 1.5);
    break;
  }
  p.end();
  return QIcon(pm);
}

QPixmap makeBrandBadge(qreal dpr) {
  QPixmap pm(QSize(32, 32) * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor("#2563eb"));
  p.drawRoundedRect(QRectF(0, 0, 32, 32), 9, 9);
  p.setBrush(Qt::white);
  p.drawRoundedRect(QRectF(13, 7, 6, 11), 3, 3);
  p.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap));
  p.setBrush(Qt::NoBrush);
  p.drawArc(QRectF(10, 8, 12, 13), 180 * 16, 180 * 16);
  p.drawLine(QPointF(16, 21), QPointF(16, 24.5));
  p.end();
  return pm;
}

QIcon renderSkinPreview(const Skin &skin, qreal ratio) {
  QPixmap pixmap(QSize(396, 54) * ratio);
  pixmap.setDevicePixelRatio(ratio);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  BarView view;
  view.mode = "idle";
  view.polish = true;
  view.profileLabel = QStringLiteral("火山方舟");
  painter.save();
  painter.translate(0, (54 - skin.height) / 2.0);
  const auto idleRow = skin.layout(view);
  const qreal idleScale =
      std::min(1.0, 178.0 / std::max(1, idleRow.size.width()));
  painter.scale(idleScale, idleScale);
  skin.paint(painter, idleRow, view);
  painter.restore();
  view.mode = "recording";
  view.seconds = 12;
  view.peaks = {0, 3, 8, 5, 2, 6, 10, 7, 4, 6, 3, 1, 4, 0};
  painter.translate(188, (54 - skin.height) / 2.0);
  const auto row = skin.layout(view);
  const qreal scale = std::min(1.0, 204.0 / std::max(1, row.size.width()));
  painter.scale(scale, scale);
  skin.paint(painter, row, view);
  painter.end();
  QIcon icon(pixmap);
  icon.addPixmap(pixmap, QIcon::Selected);
  return icon;
}

QPushButton *makeProviderCard(const QString &title, const QString &badge,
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

QWidget *wrapScrollPage(QWidget *content) {
  auto *scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setWidget(content);
  return scroll;
}

} // namespace

#ifdef Q_OS_WIN
static QStringList captureDevices();
#endif

SettingsDialog::SettingsDialog(QSettings &barSettings,
                               const QString &voiceConfigDir,
                               const QString &fcitxConfigPath,
                               bool pluginOnline,
                               const RecentComparison &recent, QWidget *parent)
    : QDialog(parent), settings(barSettings), configDir(voiceConfigDir),
      source(voiceConfigDir), fcitxPath(fcitxConfigPath), online(pluginOnline),
      recentCompare(recent), updater(barSettings, this) {
  if (!configDir.endsWith('/'))
    configDir += '/';
  setWindowTitle("VoiceType · 语音输入设置");
  resize(920, 650);
  setMinimumSize(780, 560);
  themeMode = source.theme(settings);
  if (themeMode != "light" && themeMode != "dark")
    themeMode = "auto";
  buildUi();
  applyTheme(themeMode);
  loadAll();
}

QString SettingsDialog::quickMenuStyle(const VoiceConfig &config,
                                       const QSettings &settings) {
  const auto mode = config.theme(settings);
  const bool dark =
      mode == "dark" ||
      (mode != "light" &&
       QApplication::palette().color(QPalette::Window).lightness() < 128);
  const QString bg = dark ? "#161920" : "#ffffff";
  const QString border = dark ? "#2a303d" : "#e2e6ec";
  const QString divider = dark ? "#232834" : "#eef0f4";
  const QString text = dark ? "#f4f4f5" : "#18181b";
  const QString muted = dark ? "#9ca3af" : "#64748b";
  const QString hover = dark ? "#212734" : "#f3f5f8";
  const QString accent = dark ? "#3b82f6" : "#2563eb";
  const QString accentSoft = dark ? "#172554" : "#eff6ff";
  const QString readyBg = dark ? "#052e16" : "#ecfdf5";
  const QString readyText = dark ? "#4ade80" : "#047857";
  const QString offBg = dark ? "#242936" : "#f1f5f9";

  return QStringLiteral(
             "QFrame#quickCard{background:%1;border:1px solid "
             "%2;border-radius:12px;}"
             "QLabel{color:%4;background:transparent;font-size:12.5px;}"
             "QLabel#menuTitle{font-size:13px;font-weight:600;}"
             "QLabel[muted=\"true\"]{color:%5;font-size:11.5px;}"
             "QLabel[section=\"true\"]{color:%5;font-size:11px;font-weight:600;"
             "padding:2px 6px;}"
             "QLabel[pill=\"on\"]{background:%9;color:%10;border-radius:8px;"
             "padding:1px 7px;font-size:11px;font-weight:600;}"
             "QLabel[pill=\"off\"]{background:%11;color:%5;border-radius:8px;"
             "padding:1px 7px;font-size:11px;}"
             "QFrame#divider{background:%3;max-height:1px;min-height:1px;"
             "border:0;}"
             "QPushButton[menuRow=\"true\"]{background:transparent;color:%4;"
             "border:0;border-radius:8px;padding:6px "
             "8px;text-align:left;font-size:12.5px;}"
             "QPushButton[menuRow=\"true\"]:hover{background:%6;}"
             "QPushButton[menuRow=\"true\"][active=\"true\"]{background:%8;"
             "color:%7;font-weight:600;}"
             "QPushButton#closeBtn{background:transparent;color:%5;border:0;"
             "border-radius:6px;padding:2px 6px;font-size:13px;}"
             "QPushButton#closeBtn:hover{background:%6;color:%4;}"
             "QPushButton#openSettingsBtn{background:%7;color:#ffffff;border:0;"
             "border-radius:8px;padding:7px "
             "12px;font-size:12.5px;font-weight:600;}"
             "QPushButton#openSettingsBtn:hover{background:%12;}")
      .arg(bg, border, divider, text, muted, hover, accent, accentSoft, readyBg)
      .arg(readyText, offBg, dark ? "#60a5fa" : "#1d4ed8");
}

RecentComparison RecentComparison::fromDelivery(const QString &raw,
                                                const QString &text,
                                                const QString &reason,
                                                quint64 ms) {
  RecentComparison recent;
  static const QHash<QString, QString> labels{
      {"edited", "润色完成"},     {"unchanged", "原文无需修改"},
      {"skipped", "跳过润色"},    {"raw", "原文模式"},
      {"draft", "仅收到草稿"},    {"timeout", "润色超时"},
      {"rejected", "未通过检查"}, {"config", "配置异常"},
      {"api", "接口异常"}};
  recent.raw = raw;
  recent.committed = text;
  const bool corrected = reason.startsWith("corrected:");
  const auto result = reason.section(':', -1);
  recent.summary = labels.value(result, "已用原文");
  if (corrected) {
    recent.summary = result == "raw" || result == "unchanged"
                         ? "错词已纠正"
                         : "已纠错 · " + recent.summary;
  }
  if (result != "raw" && result != "draft") {
    if (!corrected && result != "edited" && result != "unchanged")
      recent.summary += " · 已用原文";
    recent.summary +=
        QString(" · %1 秒").arg(static_cast<double>(ms) / 1000.0, 0, 'f', 2);
  }
  return recent;
}

void SettingsDialog::setRecentComparison(const RecentComparison &recent) {
  recentCompare = recent;
  if (compareSummaryLabel)
    compareSummaryLabel->setText(recentCompare.summary.isEmpty()
                                     ? QStringLiteral("暂无听写记录")
                                     : recentCompare.summary);
  if (compareBefore) {
    compareBefore->setExtraSelections({});
    compareBefore->setPlainText(recentCompare.raw);
  }
  if (compareAfter)
    compareAfter->setPlainText(recentCompare.committed);
  if (compareClearBtn)
    compareClearBtn->setEnabled(!recentCompare.raw.isEmpty() ||
                                !recentCompare.committed.isEmpty());
}

QString SettingsDialog::normalizePolishEndpoint(const QString &protocol,
                                                const QString &baseUrl) {
  QString raw = baseUrl.trimmed();
  if (raw.isEmpty()) {
    if (protocol == "openai_chat")
      return QString::fromLatin1(kDefaultOpenAiUrl);
    if (protocol == "anthropic_messages")
      return QString::fromLatin1(kDefaultAnthropicUrl);
    return QString::fromLatin1(kDefaultArkUrl);
  }
  if (raw.contains('?'))
    return raw;
  while (raw.endsWith('/'))
    raw.chop(1);
  if (protocol == "anthropic_messages") {
    if (raw.endsWith("/messages"))
      return raw;
    if (raw.endsWith("/v1"))
      return raw + "/messages";
    return raw + "/v1/messages";
  }
  if (raw.endsWith("/chat/completions"))
    return raw;
  return raw + "/chat/completions";
}

void SettingsDialog::buildUi() {
  auto *root = new QHBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  root->addWidget(buildSidebar());

  auto *right = new QWidget;
  right->setObjectName("workspace");
  auto *rightLayout = new QVBoxLayout(right);
  rightLayout->setContentsMargins(0, 0, 0, 0);
  rightLayout->setSpacing(0);

  // Page header
  auto *header = new QFrame;
  header->setObjectName("pageHeader");
  auto *headerLayout = new QVBoxLayout(header);
  headerLayout->setContentsMargins(28, 18, 28, 14);
  headerLayout->setSpacing(3);
  pageTitle = new QLabel;
  pageTitle->setObjectName("pageTitle");
  pageSubtitle = new QLabel;
  pageSubtitle->setProperty("mutedText", true);
  headerLayout->addWidget(pageTitle);
  headerLayout->addWidget(pageSubtitle);
  rightLayout->addWidget(header);

  // Stacked pages
  pageStack = new QStackedWidget;
  pageStack->addWidget(wrapScrollPage(buildGeneralPage()));
  pageStack->addWidget(wrapScrollPage(buildAsrPage()));
  pageStack->addWidget(wrapScrollPage(buildPolishPage()));
  pageStack->addWidget(buildWordBookPage());
  pageStack->addWidget(buildComparePage());
  pageStack->addWidget(wrapScrollPage(buildAppearancePage()));
  rightLayout->addWidget(pageStack, 1);

  // Sticky footer bar
  auto *footer = new QFrame;
  footer->setObjectName("footerBar");
  auto *footerLayout = new QHBoxLayout(footer);
  footerLayout->setContentsMargins(28, 12, 28, 12);
  footerLayout->setSpacing(10);
  feedbackLabel = new QLabel;
  feedbackLabel->setObjectName("feedbackLabel");
  feedbackLabel->setWordWrap(true);
  footerLayout->addWidget(feedbackLabel, 1);

  auto *cancelBtn = new QPushButton("取消");
  cancelBtn->setObjectName("secondaryBtn");
  cancelBtn->setCursor(Qt::PointingHandCursor);
  saveButton = new QPushButton("保存并应用");
  saveButton->setObjectName("primaryBtn");
  saveButton->setCursor(Qt::PointingHandCursor);
  footerLayout->addWidget(cancelBtn);
  footerLayout->addWidget(saveButton);
  rightLayout->addWidget(footer);

  root->addWidget(right, 1);

  connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
  connect(saveButton, &QPushButton::clicked, this, [this] {
    if (saveAll())
      accept();
  });

  static const std::pair<const char *, const char *> headers[] = {
      {"常规与听写",
       "配置触发快捷键、麦克风设备、专业热词与识别上下文，保存后自动重载"},
      {"语音识别 (ASR)",
       "选择流式语音识别引擎并管理服务商密钥；当前默认使用火"
       "山引擎豆包流式识别"},
      {"AI 文本润色",
       "支持火山方舟、OpenAI Chat Completions 与 Anthropic Messages "
       "协议，可接入思考链推理模型"},
      {"个人错词本",
       "针对常被误识别的专有名词进行本地纠错，并在开启润色时附带为上下文参考"},
      {"听写对比",
       "对照最近一次语音识别原文与实际上屏文字（仅存内存），拖选错"
       "词可一键加入错词本"},
      {"外观与皮肤", "实时预览并切换桌面悬浮条皮肤，查看常用听写操作说明"},
  };
  connect(navList, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row < 0 || row >= pageStack->count())
      return;
    pageStack->setCurrentIndex(row);
    pageTitle->setText(QString::fromUtf8(headers[row].first));
    pageSubtitle->setText(QString::fromUtf8(headers[row].second));
  });
  navList->setCurrentRow(0);
}

QWidget *SettingsDialog::buildSidebar() {
  auto *rail = new QFrame;
  rail->setObjectName("sidebar");
  rail->setFixedWidth(218);
  auto *layout = new QVBoxLayout(rail);
  layout->setContentsMargins(14, 18, 14, 14);
  layout->setSpacing(14);

  // Brand block
  auto *brandRow = new QHBoxLayout;
  brandRow->setSpacing(10);
  auto *badge = new QLabel;
  badge->setPixmap(makeBrandBadge(devicePixelRatioF()));
  badge->setFixedSize(32, 32);
  auto *brandText = new QVBoxLayout;
  brandText->setSpacing(1);
  auto *name = new QLabel("VoiceType");
  name->setObjectName("brandName");
#ifdef Q_OS_WIN
  auto *status = new QLabel(online ? "● 语音输入就绪" : "○ 请检查语音配置");
#else
  auto *status =
      new QLabel(online ? "● 插件已连接" : "○ 插件未连接（仍可编辑配置）");
#endif
  status->setProperty("statusOnline", online);
  status->setObjectName("brandStatus");
  brandText->addWidget(name);
  brandText->addWidget(status);
  brandRow->addWidget(badge);
  brandRow->addLayout(brandText, 1);
  layout->addLayout(brandRow);

  // Nav list
  navList = new QListWidget;
  navList->setObjectName("navList");
  navList->setFrameShape(QFrame::NoFrame);
  navList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  navList->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  navList->setIconSize(QSize(18, 18));
  navList->setSpacing(3);
  for (const auto *label : {"常规与听写", "语音识别", "AI 润色", "个人错词本",
                            "听写对比", "外观与皮肤"}) {
    auto *item = new QListWidgetItem(QString::fromUtf8(label), navList);
    item->setSizeHint(QSize(186, 38));
  }
  layout->addWidget(navList, 1);

  // Bottom theme switcher
  auto *themeTitle = new QLabel("界面外观");
  themeTitle->setProperty("sectionMini", true);
  layout->addWidget(themeTitle);

  auto *seg = new QFrame;
  seg->setObjectName("themeSegment");
  auto *segLayout = new QHBoxLayout(seg);
  segLayout->setContentsMargins(3, 3, 3, 3);
  segLayout->setSpacing(2);
  themeGroup = new QButtonGroup(this);
  themeGroup->setExclusive(true);
  struct ThemeOpt {
    const char *id;
    const char *label;
  };
  for (const auto &opt : {ThemeOpt{"auto", "自动"}, ThemeOpt{"light", "浅色"},
                          ThemeOpt{"dark", "深色"}}) {
    auto *btn = new QPushButton(QString::fromUtf8(opt.label));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setProperty("segBtn", true);
    btn->setProperty("themeId", QString::fromLatin1(opt.id));
    if (themeMode == opt.id)
      btn->setChecked(true);
    themeGroup->addButton(btn);
    segLayout->addWidget(btn);
    connect(btn, &QPushButton::clicked, this,
            [this, id = QString::fromLatin1(opt.id)] {
              QString error;
              if (!source.setUi(settings, "settings_theme", id, error)) {
                setFeedback(error, "error");
                for (auto *button : themeGroup->buttons())
                  if (button->property("themeId").toString() == themeMode)
                    button->setChecked(true);
                return;
              }
              themeMode = id;
              applyTheme(themeMode);
            });
  }
  layout->addWidget(seg);

  const auto shortDir = configDir.startsWith(QDir::homePath() + '/')
                            ? "~" + configDir.mid(QDir::homePath().size())
                            : configDir;
  auto *dirHint = new QLabel("配置目录：" + shortDir);
  dirHint->setProperty("mutedText", true);
  dirHint->setWordWrap(true);
  layout->addWidget(dirHint);
  return rail;
}

QFrame *SettingsDialog::makeCard(const QString &title,
                                 const QString &subtitle) {
  auto *card = new QFrame;
  card->setObjectName("sectionCard");
  auto *layout = new QVBoxLayout(card);
  layout->setContentsMargins(20, 16, 20, 18);
  layout->setSpacing(12);
  if (!title.isEmpty()) {
    auto *head = new QVBoxLayout;
    head->setSpacing(2);
    auto *t = new QLabel(title);
    t->setProperty("cardTitle", true);
    head->addWidget(t);
    if (!subtitle.isEmpty()) {
      auto *s = new QLabel(subtitle);
      s->setProperty("mutedText", true);
      s->setWordWrap(true);
      head->addWidget(s);
    }
    layout->addLayout(head);
  }
  return card;
}

QWidget *SettingsDialog::makeSecretInput(QLineEdit *&edit,
                                         const QString &placeholder) {
  auto *wrap = new QWidget;
  auto *row = new QHBoxLayout(wrap);
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(6);
  edit = new QLineEdit;
  edit->setEchoMode(QLineEdit::Password);
  edit->setPlaceholderText(placeholder);
  auto *toggle = new QPushButton("显示");
  toggle->setObjectName("ghostBtn");
  toggle->setFixedWidth(56);
  toggle->setCursor(Qt::PointingHandCursor);
  connect(toggle, &QPushButton::clicked, this, [edit, toggle] {
    const bool hidden = edit->echoMode() == QLineEdit::Password;
    edit->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
    toggle->setText(hidden ? "隐藏" : "显示");
  });
  row->addWidget(edit, 1);
  row->addWidget(toggle);
  return wrap;
}

QWidget *SettingsDialog::buildGeneralPage() {
  auto *page = new QWidget;
  auto *layout = new QVBoxLayout(page);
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
            keyError->setVisible(!VoiceConfig::hotkey(text));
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
  audioDevices->addItems(captureDevices());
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
  if (source.unified()) {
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
    QString error;
    if (exportConfig(path, error))
      setFeedback("配置已导出", "ok");
    else
      setFeedback(error, "error");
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
    QString error;
    if (importConfig(path, error))
      accept();
    else
      setFeedback(error, "error");
  });
#ifndef Q_OS_WIN
  auto *note = new QLabel(
      source.unified()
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

  auto *updateCard = makeCard(
      "版本与更新",
      QStringLiteral("当前版本 v%1 · 从 GitHub Release 检查新版本")
          .arg(vt::UpdateManager::currentVersion()));
  auto *autoCheck = new QCheckBox("启动时自动静默检查 GitHub 新版本");
  autoCheck->setObjectName("autoCheckUpdates");
  autoCheck->setChecked(settings.value("updates/autoCheck", true).toBool());
  connect(autoCheck, &QCheckBox::toggled, this, [this](bool on) {
    settings.setValue("updates/autoCheck", on);
  });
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
  connect(&updater, &vt::UpdateManager::updateAvailable, this,
          [this, checkUpdateBtn, updateStatus](const vt::ReleaseInfo &info,
                                               bool) {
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
  return page;
}

QWidget *SettingsDialog::buildAsrPage() {
  auto *page = new QWidget;
  auto *layout = new QVBoxLayout(page);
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
  return page;
}

QWidget *SettingsDialog::buildPolishPage() {
  auto *page = new QWidget;
  auto *layout = new QVBoxLayout(page);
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
          &SettingsDialog::addPolishProfile);
  connect(delProfileBtn, &QPushButton::clicked, this,
          &SettingsDialog::removeCurrentPolishProfile);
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
          &SettingsDialog::testPolishConnection);
#endif
  return page;
}

QWidget *SettingsDialog::buildWordBookPage() {
  auto *page = new QWidget;
  auto *layout = new QVBoxLayout(page);
  layout->setContentsMargins(28, 20, 28, 20);
  layout->setSpacing(12);

  auto *card = makeCard();
  auto *cardLayout = qobject_cast<QVBoxLayout *>(card->layout());

  auto *toolbar = new QHBoxLayout;
  toolbar->setSpacing(8);
  wordBookEnabledCheck = new QCheckBox("启用本地纠错");
  wordBookEnabledCheck->setChecked(true);
  wordSearchEdit = new QLineEdit;
  wordSearchEdit->setPlaceholderText("搜索错词或正确写法…");
  wordSearchEdit->setMaximumWidth(220);
  auto *addBtn = new QPushButton("添加词条");
  addBtn->setObjectName("secondaryBtn");
  addBtn->setCursor(Qt::PointingHandCursor);
  auto *delBtn = new QPushButton("删除所选");
  delBtn->setObjectName("ghostBtn");
  delBtn->setCursor(Qt::PointingHandCursor);
  toolbar->addWidget(wordBookEnabledCheck);
  toolbar->addStretch(1);
  toolbar->addWidget(wordSearchEdit);
  toolbar->addWidget(addBtn);
  toolbar->addWidget(delBtn);
  cardLayout->addLayout(toolbar);

  wordTable = new QTableWidget(0, 2);
  wordTable->setHorizontalHeaderLabels({"识别错词", "正确写法"});
  wordTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  wordTable->verticalHeader()->hide();
  wordTable->setSelectionBehavior(QAbstractItemView::SelectRows);
  wordTable->setSelectionMode(QAbstractItemView::SingleSelection);
  wordTable->setAlternatingRowColors(true);
  wordTable->setShowGrid(false);
  cardLayout->addWidget(wordTable, 1);

  auto *tip = new QLabel(
      "双击单元格即可编辑。错词本只保存在本地配置，绝不发送给语音识别服务；"
      "启用本地纠错且开启 AI "
      "润色时，会将完整词对附在润色系统提示词中供模型结合语境参考。");
  tip->setProperty("mutedText", true);
  tip->setWordWrap(true);
  cardLayout->addWidget(tip);
  layout->addWidget(card, 1);

  connect(wordBookEnabledCheck, &QCheckBox::toggled, this,
          [this] { wordBookDirty = true; });
  connect(wordSearchEdit, &QLineEdit::textChanged, this,
          &SettingsDialog::filterWordTable);
  connect(wordTable, &QTableWidget::itemChanged, this,
          [this] { wordBookDirty = true; });
  connect(addBtn, &QPushButton::clicked, this, [this] {
    wordSearchEdit->clear();
    addWordRow({}, {});
    const int row = wordTable->rowCount() - 1;
    wordTable->setCurrentCell(row, 0);
    wordTable->editItem(wordTable->item(row, 0));
    wordBookDirty = true;
  });
  connect(delBtn, &QPushButton::clicked, this, [this] {
    const int row = wordTable->currentRow();
    if (row >= 0) {
      wordTable->removeRow(row);
      wordBookDirty = true;
    }
  });
  return page;
}

QWidget *SettingsDialog::buildComparePage() {
  auto *page = new QWidget;
  auto *layout = new QVBoxLayout(page);
  layout->setContentsMargins(28, 20, 28, 20);
  layout->setSpacing(12);

  auto *card = makeCard();
  auto *cardLayout = qobject_cast<QVBoxLayout *>(card->layout());

  auto *topBar = new QHBoxLayout;
  topBar->setSpacing(8);
  compareSummaryLabel = new QLabel(recentCompare.summary.isEmpty()
                                       ? QStringLiteral("暂无听写记录")
                                       : recentCompare.summary);
  compareSummaryLabel->setProperty("cardTitle", true);
  auto *addPickedBtn = new QPushButton("将选中错词加入错词本");
  addPickedBtn->setObjectName("addPickedBtn");
  addPickedBtn->setProperty("accentOutline", true);
  addPickedBtn->setCursor(Qt::PointingHandCursor);
  compareClearBtn = new QPushButton("清除本次记录");
  compareClearBtn->setObjectName("ghostBtn");
  compareClearBtn->setCursor(Qt::PointingHandCursor);
  compareClearBtn->setEnabled(!recentCompare.raw.isEmpty() ||
                              !recentCompare.committed.isEmpty());
  topBar->addWidget(compareSummaryLabel, 1);
  topBar->addWidget(addPickedBtn);
  topBar->addWidget(compareClearBtn);
  cardLayout->addLayout(topBar);

  auto *rawLbl =
      new QLabel("语音识别原文 · 鼠标拖选错词后点击上方「加入错词本」");
  rawLbl->setProperty("mutedText", true);
  compareBefore = new Transcript;
  compareBefore->setReadOnly(true);
  compareBefore->setUndoRedoEnabled(false);
  compareBefore->setTextInteractionFlags(Qt::NoTextInteraction);
  compareBefore->setPlainText(recentCompare.raw);
  compareBefore->setPlaceholderText("完成一次语音听写后，这里会显示识别原文");

  auto *afterLbl = new QLabel("实际上屏文字");
  afterLbl->setProperty("mutedText", true);
  compareAfter = new QPlainTextEdit;
  compareAfter->setReadOnly(true);
  compareAfter->setUndoRedoEnabled(false);
  compareAfter->setPlainText(recentCompare.committed);
  compareAfter->setPlaceholderText("这里会显示最终提交到输入框的文字");

  cardLayout->addWidget(rawLbl);
  cardLayout->addWidget(compareBefore, 1);
  cardLayout->addWidget(afterLbl);
  cardLayout->addWidget(compareAfter, 1);

  auto *privacyTip = new QLabel(
      "隐私说明：两份文字仅在悬浮条内存中保留最近一条，不写入历史文件；取消听写"
      "不会覆盖记录，重启悬浮条即清空。");
  privacyTip->setProperty("mutedText", true);
  privacyTip->setWordWrap(true);
  cardLayout->addWidget(privacyTip);
  layout->addWidget(card, 1);

  connect(addPickedBtn, &QPushButton::clicked, this, [this] {
    const QString picked = compareBefore->picked();
    compareBefore->setExtraSelections({});
    selectPage(WordBookPage, picked);
  });
  connect(compareClearBtn, &QPushButton::clicked, this, [this] {
    recentCompare = {};
    compareSummaryLabel->setText("暂无听写记录");
    compareBefore->setExtraSelections({});
    compareBefore->clear();
    compareAfter->clear();
    compareClearBtn->setEnabled(false);
    emit comparisonCleared();
  });
  return page;
}

QWidget *SettingsDialog::buildAppearancePage() {
  auto *page = new QWidget;
  auto *layout = new QVBoxLayout(page);
  layout->setContentsMargins(28, 20, 28, 24);
  layout->setSpacing(14);

  auto *skinCard = makeCard(
      "悬浮条皮肤",
      "左为待机状态预览，右为录音状态预览；单击立即切换，无需点击保存");
  auto *topRow = new QHBoxLayout;
  topRow->addStretch(1);
  auto *openDirBtn = new QPushButton("打开皮肤目录");
  openDirBtn->setObjectName("ghostBtn");
  openDirBtn->setCursor(Qt::PointingHandCursor);
  auto *reloadBtn = new QPushButton("重新加载皮肤");
  reloadBtn->setObjectName("secondaryBtn");
  reloadBtn->setCursor(Qt::PointingHandCursor);
  topRow->addWidget(openDirBtn);
  topRow->addWidget(reloadBtn);
  qobject_cast<QVBoxLayout *>(skinCard->layout())->addLayout(topRow);

  skinList = new QListWidget;
  skinList->setObjectName("skinList");
  skinList->setIconSize(QSize(396, 54));
  skinList->setSpacing(4);
  skinList->setMinimumHeight(244);
  skinCard->layout()->addWidget(skinList);

  skinHint = new QLabel;
  skinHint->setProperty("mutedText", true);
  skinHint->setWordWrap(true);
  skinCard->layout()->addWidget(skinHint);
  layout->addWidget(skinCard);

  auto *guideCard = makeCard("快捷操作速查");
  auto *guide = new QLabel(
      "• 短按快捷键 / 点击麦克风：开启连续听写，再按一次或按任意普通键结束\n"
      "• 长按快捷键：按住说话，松开即结束并自动上屏\n"
      "• 点击悬浮条模型胶囊 / "
      "右键悬浮条：打开快捷菜单，一键切润色实例、开关润色与错词本\n"
      "• 点击悬浮条齿轮图标：直接打开本详细设置窗口\n"
      "• 正在润色时按快捷键 / 点击麦克风：跳过润色，保留本地纠错；按 Esc 或 × "
      "取消本次听写");
  guide->setProperty("mutedText", true);
  guide->setWordWrap(true);
  guideCard->layout()->addWidget(guide);
  layout->addWidget(guideCard);
  layout->addStretch(1);

  connect(reloadBtn, &QPushButton::clicked, this, &SettingsDialog::reloadSkins);
  connect(openDirBtn, &QPushButton::clicked, this, [this] {
#ifdef Q_OS_WIN
    if (source.root.isEmpty()) {
      QString error;
      if (!source.save(QJsonObject{{"schema_version", 1}}, error)) {
        setFeedback(error, "error");
        return;
      }
    }
#endif
    const QString themesDir = configDir + "themes";
    QDir().mkpath(themesDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(themesDir));
  });
  connect(skinList, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *item) {
            if (!item)
              return;
            QString error;
            if (!source.setUi(settings, "skin",
                              item->data(Qt::UserRole).toString(), error)) {
              setFeedback(error, "error");
              reloadSkins();
              return;
            }
            emit skinChanged();
          });
  return page;
}

bool SettingsDialog::resolvedDark(const QString &mode) const {
  if (mode == "dark")
    return true;
  if (mode == "light")
    return false;
  return QApplication::palette().color(QPalette::Window).lightness() < 128;
}

void SettingsDialog::applyTheme(const QString &mode) {
  const bool dark = resolvedDark(mode);
  const QString bg = dark ? "#111318" : "#ffffff";
  const QString sidebar = dark ? "#161920" : "#f8f9fb";
  const QString card = dark ? "#181c24" : "#ffffff";
  const QString input = dark ? "#1e232e" : "#f4f5f7";
  const QString border = dark ? "#272c38" : "#e4e4e7";
  const QString hairline = dark ? "#202530" : "#eceef2";
  const QString text = dark ? "#f4f4f5" : "#18181b";
  const QString muted = dark ? "#9ca3af" : "#64748b";
  const QString accent = dark ? "#3b82f6" : "#2563eb";
  const QString accentHover = dark ? "#60a5fa" : "#1d4ed8";
  const QString accentSoft = dark ? "#172554" : "#eff6ff";
  const QString accentBorder = dark ? "#1d4ed8" : "#bfdbfe";
  const QString hoverBg = dark ? "#202634" : "#eef1f6";
  const QString readyBg = dark ? "#052e16" : "#ecfdf5";
  const QString readyBorder = dark ? "#166534" : "#a7f3d0";
  const QString readyText = dark ? "#4ade80" : "#047857";
  const QString planBg = dark ? "#451a03" : "#fffbeb";
  const QString planBorder = dark ? "#92400e" : "#fde68a";
  const QString planText = dark ? "#fbbf24" : "#b45309";
  const QString errText = dark ? "#fca5a5" : "#b91c1c";

  setStyleSheet(
      QStringLiteral(
          "QDialog{background:%1;color:%7;font-size:13px;}"
          "QWidget#workspace,QScrollArea,QScrollArea > QWidget > "
          "QWidget{background:%1;}"
          "QFrame#sidebar{background:%2;border-right:1px solid %6;}"
          "QFrame#pageHeader{background:%1;border-bottom:1px solid %6;}"
          "QFrame#footerBar{background:%2;border-top:1px solid %6;}"
          "QFrame#sectionCard{background:%3;border:1px solid "
          "%5;border-radius:10px;}"
          "QLabel{color:%7;background:transparent;}"
          "QLabel#brandName{font-size:15px;font-weight:600;}"
          "QLabel#brandStatus{font-size:11.5px;color:%8;}"
          "QLabel#brandStatus[statusOnline=\"true\"]{color:%16;}"
          "QLabel#pageTitle{font-size:18px;font-weight:600;}"
          "QLabel[cardTitle=\"true\"]{font-size:14px;font-weight:600;}"
          "QLabel[sectionMini=\"true\"]{font-size:12px;font-weight:600;color:%"
          "8;margin-top:4px;}"
          "QLabel[mutedText=\"true\"]{color:%8;font-size:12px;}"
          "QLabel[badgeKind=\"ready\"]{background:%14;border:1px solid "
          "%15;color:%16;border-radius:9px;padding:2px "
          "8px;font-size:11px;font-weight:600;}"
          "QLabel[badgeKind=\"planned\"]{background:%17;border:1px solid "
          "%18;color:%19;border-radius:9px;padding:2px "
          "8px;font-size:11px;font-weight:600;}"
          "QLabel[badgeKind=\"configured\"]{background:%11;border:1px solid "
          "%12;color:%9;border-radius:9px;padding:2px "
          "8px;font-size:11px;font-weight:600;}"
          "QLabel[badgeKind=\"empty\"]{background:%4;border:1px solid "
          "%5;color:%8;border-radius:9px;padding:2px "
          "8px;font-size:11px;font-weight:500;}"
          "QFrame#plannedBanner{background:%17;border:1px solid "
          "%18;border-radius:8px;}"
          "QFrame#plannedBanner QLabel{color:%19;font-size:12.5px;}"
          "QLabel#feedbackLabel{font-size:12.5px;color:%8;}"
          "QLabel#feedbackLabel[kind=\"error\"]{color:%20;font-weight:500;}"
          "QLabel#feedbackLabel[kind=\"ok\"]{color:%16;font-weight:500;}"
          "QListWidget#navList{background:transparent;outline:none;}"
          "QListWidget#navList::item{padding:6px "
          "10px;border-radius:8px;color:%7;}"
          "QListWidget#navList::item:hover{background:%13;}"
          "QListWidget#navList::item:selected{background:%11;color:%9;font-"
          "weight:600;}"
          "QListWidget#profileList{background:%4;border:1px solid "
          "%5;border-radius:8px;padding:4px;outline:none;}"
          "QListWidget#profileList::item{border:1px solid "
          "transparent;border-radius:7px;}"
          "QListWidget#profileList::item:hover{background:%13;}"
          "QListWidget#profileList::item:selected{background:%11;border:1px "
          "solid %12;}"
          "QListWidget#skinList{background:%4;border:1px solid "
          "%5;border-radius:8px;padding:6px;outline:none;}"
          "QListWidget#skinList::item{padding:6px 8px;border:1px solid "
          "transparent;border-radius:8px;color:%7;}"
          "QListWidget#skinList::item:hover{background:%13;}"
          "QListWidget#skinList::item:selected{background:%11;border:1px solid "
          "%12;color:%9;font-weight:600;}"
          "QLineEdit,QPlainTextEdit,QComboBox,QSpinBox{background:%4;color:%7;"
          "border:1px solid %5;border-radius:7px;padding:6px "
          "10px;min-height:20px;selection-background-color:%9;selection-color:#"
          "ffffff;}"
          "QLineEdit:focus,QPlainTextEdit:focus,QComboBox:focus,QSpinBox:focus{"
          "background:%3;border:1px solid %9;}"
          "QComboBox::drop-down{border:0;width:24px;}"
          "QComboBox QAbstractItemView{background:%3;color:%7;border:1px solid "
          "%5;selection-background-color:%11;selection-color:%9;outline:none;}"
          "QCheckBox{spacing:8px;color:%7;}"
          "QCheckBox::indicator{width:15px;height:15px;border-radius:4px;"
          "border:1.5px solid %5;background:%4;}"
          "QCheckBox::indicator:hover{border-color:%9;}"
          "QCheckBox::indicator:checked{width:9px;height:9px;border-radius:4px;"
          "border:4.5px solid %9;background:#ffffff;}"
          "QPushButton{border-radius:7px;padding:6px 14px;font-weight:500;}"
          "QPushButton#primaryBtn{background:%9;color:#ffffff;border:1px solid "
          "%9;min-width:96px;padding:7px 16px;}"
          "QPushButton#primaryBtn:hover{background:%10;border-color:%10;}"
          "QPushButton[accentOutline=\"true\"]{background:%11;color:%9;border:"
          "1px solid %12;padding:5px 12px;font-weight:600;}"
          "QPushButton[accentOutline=\"true\"]:hover{background:%9;color:#"
          "ffffff;border-color:%9;}"
          "QPushButton#secondaryBtn{background:%3;color:%7;border:1px solid "
          "%5;padding:7px 14px;}"
          "QPushButton#secondaryBtn:hover{background:%13;}"
          "QPushButton#ghostBtn{background:transparent;color:%8;border:1px "
          "solid %5;padding:5px 10px;}"
          "QPushButton#ghostBtn:hover{background:%13;color:%7;}"
          "QPushButton[chipBtn=\"true\"]{background:%4;color:%7;border:1px "
          "solid %5;border-radius:6px;padding:3px 9px;font-size:12px;}"
          "QPushButton[chipBtn=\"true\"]:hover{background:%11;border-color:%12;"
          "color:%9;}"
          "QPushButton[asrCard=\"true\"]{background:%3;border:1px solid "
          "%5;border-radius:10px;text-align:left;padding:0;}"
          "QPushButton[asrCard=\"true\"]:hover{background:%13;border-color:%12;"
          "}"
          "QPushButton[asrCard=\"true\"]:checked{background:%11;border:1.5px "
          "solid %9;}"
          "QFrame#themeSegment{background:%4;border:1px solid "
          "%5;border-radius:8px;}"
          "QPushButton[segBtn=\"true\"]{background:transparent;color:%8;border:"
          "0;border-radius:6px;padding:4px 8px;font-size:12px;}"
          "QPushButton[segBtn=\"true\"]:checked{background:%3;color:%7;font-"
          "weight:600;border:1px solid %5;}"
          "QTableWidget{background:%3;alternate-background-color:%4;color:%7;"
          "border:1px solid "
          "%5;border-radius:8px;outline:none;selection-background-color:%11;"
          "selection-color:%9;}"
          "QHeaderView::section{background:%2;color:%8;border:0;border-bottom:"
          "1px solid %5;padding:7px 10px;font-weight:600;font-size:12px;}"
          "QScrollBar:vertical{background:transparent;width:8px;margin:2px;}"
          "QScrollBar::handle:vertical{background:%5;border-radius:4px;min-"
          "height:28px;}"
          "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:"
          "0;}")
          .arg(bg, sidebar, card, input, border, hairline, text, muted, accent)
          .arg(accentHover, accentSoft, accentBorder, hoverBg, readyBg,
               readyBorder, readyText, planBg, planBorder)
          .arg(planText, errText));

  // Re-apply PreferNoHinting after setStyleSheet (Windows Qt6 resets class
  // font tables on stylesheet changes).
  setFont(vt::uiFont(10.0));
  vt::applyAppFont(*qApp);
  vt::applyWindowsTitlebar(this, dark);

  const QColor iconColor(dark ? "#cbd5e1" : "#475569");
  for (int i = 0; i < navList->count(); ++i)
    navList->item(i)->setIcon(makeNavIcon(i, iconColor));
}

void SettingsDialog::selectPage(Page page, const QString &pickedWrongWord) {
  navList->setCurrentRow(static_cast<int>(page));
  if (page == WordBookPage && !pickedWrongWord.isEmpty()) {
    wordSearchEdit->clear();
    int row = 0;
    while (row < wordTable->rowCount() &&
           wordTable->item(row, 0)->text().compare(pickedWrongWord,
                                                   Qt::CaseInsensitive) != 0)
      ++row;
    if (row == wordTable->rowCount()) {
      addWordRow(pickedWrongWord, {});
      wordBookDirty = true;
    }
    wordTable->setCurrentCell(row, 1);
    wordTable->editItem(wordTable->item(row, 1));
  }
}

std::optional<QByteArray> SettingsDialog::readRegularFile(const QString &path,
                                                          bool &exists) const {
  QFile file(path);
  const QFileInfo info(file);
  if (info.isSymLink()) {
    exists = true;
    return std::nullopt;
  }
  if (!info.exists()) {
    exists = false;
    return QByteArray{};
  }
  exists = true;
  if (!info.isFile() || !file.open(QIODevice::ReadOnly))
    return std::nullopt;
  const auto bytes = file.readAll();
  if (file.error() != QFile::NoError)
    return std::nullopt;
  return bytes;
}

static bool writeOwnerOnlyFile(const QString &path, const QByteArray &data,
                               QString &error) {
  const QFileInfo info(path);
  if (info.isSymLink()) {
    error = QString("拒绝写入符号链接：%1").arg(info.fileName());
    return false;
  }
  if (!QDir().mkpath(info.absolutePath())) {
    error = QString("无法创建目录：%1").arg(info.absolutePath());
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) ||
      !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
      file.write(data) != data.size() || !file.commit()) {
    error = QString("无法写入 %1，请检查目录和权限").arg(info.fileName());
    return false;
  }
  return true;
}

bool SettingsDialog::writeSecureFile(const QString &path,
                                     const QByteArray &bytes,
                                     QString &error) const {
  return writeOwnerOnlyFile(path, bytes, error);
}

#ifdef Q_OS_WIN
std::optional<vt::Hotkey> VoiceConfig::hotkey(QString text) {
  static const QHash<QString, unsigned> mods{{"CTRL", MOD_CONTROL},
                                             {"ALT", MOD_ALT},
                                             {"SHIFT", MOD_SHIFT},
                                             {"WIN", MOD_WIN}};
  static const QHash<QString, unsigned> keys{
      {"SPACE", VK_SPACE},     {"TAB", VK_TAB},          {"ENTER", VK_RETURN},
      {"INSERT", VK_INSERT},   {"HOME", VK_HOME},        {"END", VK_END},
      {"PAUSE", VK_PAUSE},     {"CAPSLOCK", VK_CAPITAL}, {"CTRL", VK_CONTROL},
      {"CTRL_L", VK_LCONTROL}, {"CTRL_R", VK_RCONTROL},  {"ALT", VK_MENU},
      {"ALT_L", VK_LMENU},     {"ALT_R", VK_RMENU},      {"SHIFT", VK_SHIFT},
      {"SHIFT_L", VK_LSHIFT},  {"SHIFT_R", VK_RSHIFT},   {"SUPER_L", VK_LWIN},
      {"SUPER_R", VK_RWIN}};
  auto parts = text.toUpper().split('+');
  const QString key = parts.takeLast().trimmed();
  unsigned mask = 0;
  for (const auto &part : parts) {
    const auto flag = mods.value(part.trimmed());
    if (!flag || (mask & flag))
      return {};
    mask |= flag;
  }
  unsigned vk = keys.value(key);
  if (key.size() == 1 &&
      ((key >= "A" && key <= "Z") || (key >= "0" && key <= "9")))
    vk = key.front().unicode();
  else if (key.startsWith('F')) {
    const auto number = key.mid(1).toUInt();
    if (number && number <= 24 && key == "F" + QString::number(number))
      vk = VK_F1 + number - 1;
  }
  if (!vk || (mask & mods.value(key.section('_', 0, 0))) ||
      ((mask & MOD_WIN) && key.startsWith("SUPER_")))
    return {};
  return vt::Hotkey{vk, mask};
}

static QStringList captureDevices() {
  using Microsoft::WRL::ComPtr;
  QStringList names;
  const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(init) && init != RPC_E_CHANGED_MODE)
    return names;
  const auto cleanup = qScopeGuard([init] {
    if (SUCCEEDED(init))
      CoUninitialize();
  });
  ComPtr<IMMDeviceEnumerator> enumerator;
  ComPtr<IMMDeviceCollection> devices;
  UINT count = 0;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              IID_PPV_ARGS(enumerator.GetAddressOf()))) ||
      FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE,
                                            devices.GetAddressOf())) ||
      FAILED(devices->GetCount(&count)))
    return names;
  for (UINT i = 0; i < count; ++i) {
    ComPtr<IMMDevice> device;
    ComPtr<IPropertyStore> props;
    PROPVARIANT value{};
    if (SUCCEEDED(devices->Item(i, device.GetAddressOf())) &&
        SUCCEEDED(device->OpenPropertyStore(STGM_READ, props.GetAddressOf())) &&
        SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &value)) &&
        value.vt == VT_LPWSTR && value.pwszVal)
      names.append(QString::fromWCharArray(value.pwszVal));
    PropVariantClear(&value);
  }
  return names;
}
#endif

// Mirror Source::parse in src/config.rs. Missing flags never enable uploads.
static bool validConfig(const QJsonObject &doc) {
  auto fields = [](const QJsonObject &obj, QJsonValue::Type type,
                   std::initializer_list<const char *> keys) {
    for (auto key : keys) {
      const auto v = obj.value(key);
      if (!v.isUndefined() &&
          (v.type() != type ||
           (type == QJsonValue::Double && v.toInteger(-1) < 0)))
        return false;
    }
    return true;
  };
  using V = QJsonValue;
  const auto g = doc["general"].toObject(), a = doc["asr"].toObject();
  const auto p = doc["polish"].toObject(), b = doc["corrections"].toObject();
  if (doc["schema_version"].toInt() != 1 ||
      !fields(doc, V::Object,
              {"general", "asr", "polish", "corrections", "ui"}) ||
      !fields(doc["ui"].toObject(), V::String,
              {"skin", "settings_theme", "preview_position"}) ||
      !fields(g, V::String,
              {"hotkey", "audio_device", "injection_mode", "context"}) ||
      !fields(g, V::Bool, {"audio_pre_roll"}) ||
      !fields(g, V::Array, {"hotwords"}) ||
      !fields(a, V::String, {"provider"}) ||
      !fields(a, V::Object,
              {"volcengine", "openai_realtime", "iflytek", "local_onnx"}) ||
      !fields(a["volcengine"].toObject(), V::String,
              {"ark_api_key", "speech_api_key", "plan_url", "speech_url",
               "resource_v2", "resource_v1"}) ||
      !fields(a["openai_realtime"].toObject(), V::String,
              {"endpoint", "api_key", "model", "language"}) ||
      !fields(a["iflytek"].toObject(), V::String,
              {"endpoint", "app_id", "api_key", "api_secret", "language"}) ||
      !fields(a["local_onnx"].toObject(), V::String,
              {"model_dir", "architecture", "device"}) ||
      !fields(a["local_onnx"].toObject(), V::Double, {"threads"}) ||
      !fields(p, V::Bool, {"enabled"}) ||
      !fields(p, V::String, {"active_profile"}) ||
      !fields(p, V::Array, {"profiles"}) || !fields(b, V::Bool, {"enabled"}) ||
      !fields(b, V::Object, {"words"}))
    return false;
  for (const auto &word : g["hotwords"].toArray())
    if (!word.isString())
      return false;
  for (const auto &word : b["words"].toObject())
    if (!word.isString())
      return false;
  for (const auto &profile : p["profiles"].toArray()) {
    const auto obj = profile.toObject();
    if (!profile.isObject() ||
        !fields(obj, V::String,
                {"id", "name", "protocol", "base_url", "api_key", "model",
                 "thinking", "reasoning_effort", "system_prompt"}) ||
        !fields(obj, V::Double,
                {"thinking_budget", "max_tokens", "timeout_base_sec",
                 "timeout_max_sec"}))
      return false;
  }
  return true;
}

static QJsonObject readConfigFile(const QString &path, QString &error) {
  error.clear();
#ifdef Q_OS_WIN
  const auto file = QDir::toNativeSeparators(path).toStdWString();
  std::string bytes, reason;
  if (!vt::readPrivateFile(file, bytes, reason)) {
    if (!vt::hasReparsePoint(file) &&
        GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES &&
        (GetLastError() == ERROR_FILE_NOT_FOUND ||
         GetLastError() == ERROR_PATH_NOT_FOUND))
      return {};
    error = QString::fromStdString(reason);
    return {};
  }
  const auto data = QByteArray::fromStdString(bytes);
#else
  const auto name = QFile::encodeName(path);
  const auto parent = QFile::encodeName(QFileInfo(path).absolutePath());
  struct stat st{};
  error = "无法安全读取配置，请检查目录、符号链接及文件权限 (0600)";
  if (::lstat(parent.constData(), &st) != 0) {
    if (errno == ENOENT)
      error.clear();
    return {};
  }
  if (!S_ISDIR(st.st_mode))
    return {};
  const int fd =
      ::open(name.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0) {
    if (errno == ENOENT)
      error.clear();
    return {};
  }
  const auto cleanup = qScopeGuard([fd] { ::close(fd); });
  QFile file;
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
      (st.st_mode & 0777) != 0600 || st.st_uid != ::geteuid() ||
      !file.open(fd, QIODevice::ReadOnly))
    return {};
  const auto data = file.readAll();
  if (file.error() != QFile::NoError)
    return {};
  error.clear();
#endif
  const auto doc = QJsonDocument::fromJson(data).object();
  if (!validConfig(doc)) {
    error = "config.json 已损坏或版本不受支持，拒绝覆盖";
    return {};
  }
  return doc;
}

VoiceConfig::VoiceConfig(const QString &dir)
    : path(QDir(dir).filePath("config.json")),
      root(readConfigFile(path, error)) {}

bool VoiceConfig::unified() const {
#ifdef Q_OS_WIN
  return true;
#else
  return !root.isEmpty() || !error.isEmpty();
#endif
}

static bool writeConfigFile(const QString &path, const QJsonObject &doc,
                            QString &error) {
  const auto data = QJsonDocument(doc).toJson();
#ifdef Q_OS_WIN
  std::string reason;
  if (!vt::writePrivateFileAtomic(QDir::toNativeSeparators(path).toStdWString(),
                                  data.toStdString(), reason)) {
    error = QString::fromStdString(reason);
    return false;
  }
  return true;
#else
  return writeOwnerOnlyFile(path, data, error);
#endif
}

bool VoiceConfig::save(const QJsonObject &next, QString &failure) {
  failure = error;
  if (!failure.isEmpty())
    return false;
  const auto current = readConfigFile(path, failure);
  if (!failure.isEmpty())
    return false;
  if (root != current || !validConfig(next)) {
    failure = "配置已更改或格式无效，请重新打开设置";
    return false;
  }
  if (!writeConfigFile(path, next, failure))
    return false;
  root = next;
  return true;
}

QString VoiceConfig::skin(const QSettings &settings) const {
  if (!unified())
    return settings.value("skin").toString();
  const auto id = root["ui"].toObject()["skin"].toString("classic");
  return id.contains('/') ? id : "builtin/" + id + ".json";
}

QString VoiceConfig::theme(const QSettings &settings) const {
  return unified() ? root["ui"].toObject()["settings_theme"].toString("auto")
                   : settings.value("settingsTheme", "auto").toString();
}

#ifdef Q_OS_WIN
bool VoiceConfig::validPreviewPosition(const QString &mode) {
  return mode == "bar" || mode == "bottom" || mode == "caret" || mode == "off";
}
#endif

static QString skinName(const QString &id) {
  return id.startsWith("builtin/") ? QFileInfo(id).completeBaseName() : id;
}

bool VoiceConfig::setUi(QSettings &settings, const QString &key,
                        const QString &value, QString &failure) {
  if (!unified()) {
    settings.setValue(key == "skin" ? "skin" : "settingsTheme", value);
    return true;
  }
  auto next = root;
  next["schema_version"] = 1;
  auto ui = next["ui"].toObject();
  ui[key] = key == "skin" ? skinName(value) : value;
  next["ui"] = ui;
  return save(next, failure);
}

void SettingsDialog::loadAll() {
  if (!source.error.isEmpty()) {
    setFeedback(source.error, "error");
    saveButton->setEnabled(false);
    pageStack->setEnabled(false);
    return;
  }
#ifndef Q_OS_WIN
  loadFcitxIni();
#endif
  if (source.unified()) {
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
    const int previewIdx = previewPosition->findData(
        source.root.value("ui").toObject().value("preview_position").toString(
            "bar"));
    previewPosition->setCurrentIndex(previewIdx >= 0 ? previewIdx : 0);
#endif
  }
  loadAsrJson();
  loadPolishJson();
  loadWordBookJson();
  reloadSkins();
  updateAsrUi(currentAsrProvider);
}

#ifndef Q_OS_WIN
void SettingsDialog::loadFcitxIni() {
  loadedIni.clear();
  iniReadable = true;
  bool exists = false;
  const auto raw = readRegularFile(fcitxPath, exists);
  if (!raw) {
    iniReadable = false;
    setFeedback("无法读取 Fcitx5 配置文件（符号链接或权限不足）", "error");
    return;
  }
  IniSection current;
  const auto lines = QString::fromUtf8(*raw).split('\n');
  for (const auto &rawLine : lines) {
    const QString line = rawLine.trimmed();
    if (line.isEmpty() || line.startsWith('#'))
      continue;
    if (line.startsWith('[') && line.endsWith(']')) {
      if (!current.name.isEmpty() || !current.entries.isEmpty())
        loadedIni.append(current);
      current = IniSection{line.mid(1, line.size() - 2), {}};
      continue;
    }
    const int eq = line.indexOf('=');
    if (eq > 0)
      current.entries.append(
          {line.left(eq).trimmed(), line.mid(eq + 1).trimmed()});
  }
  if (!current.name.isEmpty() || !current.entries.isEmpty())
    loadedIni.append(current);

  QStringList hotkeys;
  for (const auto &sec : loadedIni) {
    if (sec.name.isEmpty()) {
      for (const auto &e : sec.entries) {
        if (source.unified() && e.key != "AudioDevice" &&
            !e.key.startsWith("Hotkey/"))
          continue;
        if (e.key == "ArkApiKey")
          volcArkKeyEdit->setText(e.value);
        else if (e.key == "SpeechApiKey")
          volcSpeechKeyEdit->setText(e.value);
        else if (e.key == "Hotwords")
          hotwordsEdit->setPlainText(e.value);
        else if (e.key == "Context")
          contextEdit->setText(e.value);
        else if (e.key == "AudioDevice")
          audioDeviceEdit->setText(e.value);
        else if (e.key.startsWith("Hotkey/") && !e.value.isEmpty())
          hotkeys.append(e.value);
      }
    } else if (sec.name == "Hotkey") {
      for (const auto &e : sec.entries) {
        if (!e.value.isEmpty())
          hotkeys.append(e.value);
      }
    }
  }
  hotkeyEdit->setText(hotkeys.isEmpty() ? QStringLiteral("Alt_R")
                                        : hotkeys.join(", "));
}

#endif

void SettingsDialog::loadAsrJson() {
  asrReadable = true;
  currentAsrProvider = QStringLiteral("volcengine");
  auto obj = source.root.value("asr").toObject();
  if (!source.unified()) {
    bool exists = false;
    const auto raw = readRegularFile(configDir + "asr.json", exists);
    if (!raw) {
      asrReadable = false;
      setFeedback("无法读取 asr.json（符号链接或权限不足）", "error");
      return;
    }
    if (!exists || raw->trimmed().isEmpty())
      return;
    const auto doc = QJsonDocument::fromJson(*raw);
    if (!doc.isObject()) {
      asrReadable = false;
      setFeedback("asr.json 格式损坏，为避免覆盖将不会自动改写它", "error");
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

static QString canonicalProtocol(const QString &raw) {
  const QString p = raw.trimmed();
  if (p == "openai_chat" || p == "openai")
    return QStringLiteral("openai_chat");
  if (p == "anthropic_messages" || p == "anthropic")
    return QStringLiteral("anthropic_messages");
  return QStringLiteral("volc_ark");
}

static QString protocolShortLabel(const QString &proto) {
  if (proto == "openai_chat")
    return QStringLiteral("OpenAI Chat");
  if (proto == "anthropic_messages")
    return QStringLiteral("Anthropic Messages");
  return QStringLiteral("火山方舟");
}

void SettingsDialog::loadPolishJson() {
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
      setFeedback("无法读取 ark.json（符号链接或权限不足）", "error");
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
      setFeedback("ark.json 格式损坏，为避免覆盖将不会自动改写它", "error");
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

void SettingsDialog::syncEditorToProfile() {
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

void SettingsDialog::loadProfileToEditor(int index) {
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

void SettingsDialog::refreshPolishProfileList() {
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

void SettingsDialog::updatePolishActiveBanner() {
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

void SettingsDialog::addPolishProfile() {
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

void SettingsDialog::removeCurrentPolishProfile() {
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

void SettingsDialog::loadWordBookJson() {
  wordBookReadable = true;
  wordBookDirty = false;
  wordTable->blockSignals(true);
  wordTable->setRowCount(0);
  auto book = source.root.value("corrections").toObject();
  if (!source.unified()) {
    bool exists = false;
    loadedWordBook = readRegularFile(configDir + "corrections.json", exists);
    if (!loadedWordBook) {
      wordBookReadable = false;
      setFeedback("无法读取 corrections.json，为避免覆盖将不会自动改写它",
                  "error");
      wordTable->blockSignals(false);
      return;
    }
    if (!exists) {
      wordTable->blockSignals(false);
      return;
    }
    book = QJsonDocument::fromJson(*loadedWordBook).object();
    const auto words = book.value("words").toObject();
    if (!book.value("enabled").isBool() || !book.value("words").isObject() ||
        !std::all_of(words.begin(), words.end(),
                     [](auto v) { return v.isString(); })) {
      wordBookReadable = false;
      setFeedback("corrections.json 格式损坏，为避免覆盖将不会自动改写它",
                  "error");
      wordTable->blockSignals(false);
      return;
    }
  }
  wordBookEnabledCheck->setChecked(book.value("enabled").toBool());
  const auto words = book.value("words").toObject();
  for (auto it = words.begin(); it != words.end(); ++it)
    addWordRow(it.key(), it.value().toString());
  wordBookDirty = false;
  wordTable->blockSignals(false);
}

void SettingsDialog::reloadSkins() {
  const auto target = source.skin(settings);
  const QString userDir = configDir + "themes";
  skinList->clear();
  int selected = -1;
  int fallback = 0;
  int invalid = 0;
  int index = 0;
  for (const auto &dir : {QString(":/themes"), userDir}) {
    const auto files = QDir(dir).entryInfoList(
        {"*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name);
    for (const auto &file : files) {
      auto skin = Skin::load(file.filePath());
      if (!skin) {
        ++invalid;
        continue;
      }
      const QString id =
          (dir == userDir ? "user/" : "builtin/") + file.fileName();
      if (id == "builtin/classic.json")
        fallback = index;
      if (id == target)
        selected = index;
      auto *item = new QListWidgetItem(
          renderSkinPreview(*skin, devicePixelRatioF()), skin->name, skinList);
      item->setData(Qt::UserRole, id);
      item->setToolTip(id);
      ++index;
    }
  }
  if (selected < 0)
    selected = fallback;
  if (skinList->count() > 0)
    skinList->setCurrentRow(selected);
  const auto folder = userDir.startsWith(QDir::homePath() + '/')
                          ? "~" + userDir.mid(QDir::homePath().size())
                          : userDir;
  skinHint->setText(invalid
                        ? QString("已跳过 %1 个无效皮肤文件。自定义目录：%2")
                              .arg(invalid)
                              .arg(folder)
                        : "自定义皮肤目录：" + folder +
                              "（放入符合 DESIGN.md 的 JSON 后点重新加载）");
}

void SettingsDialog::updateAsrUi(const QString &provider) {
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

void SettingsDialog::updatePolishUi(bool rebuildThinking) {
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

void SettingsDialog::addWordRow(const QString &wrong, const QString &right) {
  const int row = wordTable->rowCount();
  wordTable->insertRow(row);
  wordTable->setItem(row, 0, new QTableWidgetItem(wrong));
  wordTable->setItem(row, 1, new QTableWidgetItem(right));
}

void SettingsDialog::filterWordTable(const QString &query) {
  const QString q = query.trimmed();
  for (int r = 0; r < wordTable->rowCount(); ++r) {
    const auto w =
        wordTable->item(r, 0) ? wordTable->item(r, 0)->text() : QString();
    const auto right =
        wordTable->item(r, 1) ? wordTable->item(r, 1)->text() : QString();
    const bool hide = !q.isEmpty() && !w.contains(q, Qt::CaseInsensitive) &&
                      !right.contains(q, Qt::CaseInsensitive);
    wordTable->setRowHidden(r, hide);
  }
}

void SettingsDialog::setFeedback(const QString &text, const QString &kind) {
  feedbackLabel->setText(text);
  feedbackLabel->setProperty("kind", kind);
  feedbackLabel->style()->unpolish(feedbackLabel);
  feedbackLabel->style()->polish(feedbackLabel);
}

static QStringList splitWords(const QString &text) {
  const QStringList hotwordsList =
      text.split(QRegularExpression("[,，\\r\\n]+"), Qt::SkipEmptyParts);
  QStringList cleanWords;
  for (const auto &w : hotwordsList) {
    const QString t = w.trimmed();
    if (!t.isEmpty())
      cleanWords.append(t);
  }
  return cleanWords;
}

#ifndef Q_OS_WIN
bool SettingsDialog::saveFcitxIni(QString &error) {
  if (!iniReadable) {
    selectPage(GeneralPage);
    error = "无法读取现有 voicetype.conf，拒绝覆盖保存";
    return false;
  }
  QStringList keys;
  for (const auto &part : hotkeyEdit->text().split(QRegularExpression("[,，]+"),
                                                   Qt::SkipEmptyParts)) {
    const QString trimmed = part.trimmed();
    if (!trimmed.isEmpty())
      keys.append(trimmed);
  }
  if (keys.isEmpty()) {
    selectPage(GeneralPage);
    error = "请至少填写一个听写快捷键（例如 Alt_R 或 F8）";
    return false;
  }
  const auto cleanWords = splitWords(hotwordsEdit->toPlainText());

  QList<IniSection> out;
  IniSection root;
  for (const auto &sec : loadedIni) {
    if (sec.name.isEmpty()) {
      for (const auto &e : sec.entries) {
        if (e.key == "ArkApiKey" || e.key == "SpeechApiKey" ||
            e.key == "Hotwords" || e.key == "Context" ||
            e.key == "AudioDevice" || e.key.startsWith("Hotkey/"))
          continue;
        root.entries.append(e);
      }
    } else if (sec.name != "Hotkey") {
      out.append(sec);
    }
  }

  root.entries.append(
      {"ArkApiKey", sanitizeSingleLine(volcArkKeyEdit->text())});
  root.entries.append(
      {"SpeechApiKey", sanitizeSingleLine(volcSpeechKeyEdit->text())});
  root.entries.append({"Hotwords", cleanWords.join(", ")});
  root.entries.append({"Context", sanitizeSingleLine(contextEdit->text())});
  root.entries.append(
      {"AudioDevice", sanitizeSingleLine(audioDeviceEdit->text())});

  IniSection hotkeySec;
  hotkeySec.name = QStringLiteral("Hotkey");
  for (int i = 0; i < keys.size(); ++i)
    hotkeySec.entries.append({QString::number(i), sanitizeSingleLine(keys[i])});

  QString text;
  for (const auto &e : root.entries)
    text += e.key + '=' + e.value + '\n';
  text += "\n[Hotkey]\n";
  for (const auto &e : hotkeySec.entries)
    text += e.key + '=' + e.value + '\n';
  for (const auto &sec : out) {
    text += "\n[" + sec.name + "]\n";
    for (const auto &e : sec.entries)
      text += e.key + '=' + e.value + '\n';
  }
  return writeSecureFile(fcitxPath, text.toUtf8(), error);
}

#endif

bool SettingsDialog::saveAsrJson(QString &error, QJsonObject *config) {
  if (!asrReadable) {
    selectPage(AsrPage);
    error = "现有 asr.json 无法读取或格式损坏，请先修复后再保存";
    return false;
  }
  auto checkWs = [&](const QString &url, const QString &label) -> bool {
    const QString u = url.trimmed();
    if (!u.isEmpty() && !u.startsWith("wss://") && !u.startsWith("ws://")) {
      selectPage(AsrPage);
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
  return writeSecureFile(configDir + "asr.json",
                         QJsonDocument(doc).toJson(QJsonDocument::Indented),
                         error);
}

bool SettingsDialog::savePolishJson(QString &error, QJsonObject *config) {
  if (!polishReadable) {
    selectPage(PolishPage);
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
      selectPage(PolishPage);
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
      selectPage(PolishPage);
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
    if (!writeSecureFile(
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

bool SettingsDialog::saveWordBookJson(QString &error, QJsonObject *config) {
  if (!wordBookDirty && !config)
    return true;
  if (!wordBookReadable) {
    selectPage(WordBookPage);
    error = "现有 corrections.json 无法读取或格式损坏，请先修复后再保存";
    return false;
  }
  QJsonObject words;
  QSet<QString> seen;
  static const QRegularExpression term(
      R"(\A(?=.*\p{L})[\p{L}\p{N} _+.#-]{1,64}\z)");
  for (int row = 0; row < wordTable->rowCount(); ++row) {
    const auto wrong = wordTable->item(row, 0)
                           ? wordTable->item(row, 0)->text().trimmed()
                           : QString();
    const auto right = wordTable->item(row, 1)
                           ? wordTable->item(row, 1)->text().trimmed()
                           : QString();
    if (!term.match(wrong).hasMatch() || !term.match(right).hasMatch()) {
      selectPage(WordBookPage);
      wordTable->selectRow(row);
      error = "错词本第 " + QString::number(row + 1) +
              " 行格式不合法（需含文字，最多 64 字，可用空格与 _ + . # -）";
      return false;
    }
    if (wrong == right || seen.contains(wrong.toLower())) {
      selectPage(WordBookPage);
      wordTable->selectRow(row);
      error = "错词本存在重复错词，或错词与正确写法完全相同";
      return false;
    }
    words.insert(wrong, right);
    seen.insert(wrong.toLower());
  }
  const QJsonObject book{{"enabled", wordBookEnabledCheck->isChecked()},
                         {"words", words}};
  if (config) {
    (*config)["corrections"] = book;
    return true;
  }
  bool exists = false;
  if (!loadedWordBook || readRegularFile(configDir + "corrections.json",
                                         exists) != loadedWordBook) {
    selectPage(WordBookPage);
    error = "错词本已在外部修改，请重新打开设置后再保存";
    return false;
  }
  const auto bytes = QJsonDocument(book).toJson();
  if (!writeSecureFile(configDir + "corrections.json", bytes, error))
    return false;
  loadedWordBook = bytes;
  wordBookDirty = false;
  return true;
}

#ifndef Q_OS_WIN
void SettingsDialog::notifyFcitxReload() {
  if (QApplication::platformName() == "offscreen")
    return;
  auto msg = QDBusMessage::createMethodCall("org.fcitx.Fcitx5", "/controller",
                                            "org.fcitx.Fcitx.Controller1",
                                            "ReloadAddonConfig");
  msg << QStringLiteral("voicetype");
  QDBusConnection::sessionBus().call(msg, QDBus::Block, 500);
}
#endif

void SettingsDialog::applied() {
#ifndef Q_OS_WIN
  notifyFcitxReload();
#endif
  setFeedback("配置已保存", "ok");
  emit settingsApplied();
}

bool SettingsDialog::collectConfig(QJsonObject &doc, QString &error) {
  error = source.error;
  if (!error.isEmpty())
    return false;
  doc = source.root;
  doc["schema_version"] = 1;
  auto general = doc.value("general").toObject();
  general["hotwords"] =
      QJsonArray::fromStringList(splitWords(hotwordsEdit->toPlainText()));
  general["context"] = contextEdit->text().trimmed();
#ifdef Q_OS_WIN
  if (!VoiceConfig::hotkey(hotkeyEdit->text()) ||
      injectionMode->currentIndex() < 0 ||
      previewPosition->currentIndex() < 0) {
    selectPage(GeneralPage);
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
  if (!source.unified() && !iniReadable) {
    error = "无法读取 Fcitx5 配置，拒绝导出";
    return false;
  }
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
  auto ui = doc.value("ui").toObject();
  ui["skin"] = skinName(source.skin(settings));
  if (ui.value("skin").toString().isEmpty())
    ui["skin"] = "classic";
  ui["settings_theme"] = themeMode;
#ifdef Q_OS_WIN
  ui["preview_position"] = previewPosition->currentData().toString();
#endif
  doc["ui"] = ui;
  return saveAsrJson(error, &doc) && savePolishJson(error, &doc) &&
         saveWordBookJson(error, &doc);
}

bool SettingsDialog::exportConfig(const QString &path, QString &error) {
  QJsonObject doc;
  if (!collectConfig(doc, error))
    return false;
  if (QFileInfo(path).absoluteFilePath().compare(
          QFileInfo(source.path).absoluteFilePath(), Qt::CaseInsensitive) ==
      0) {
    error = "请选择其他导出位置，不要覆盖当前配置";
    return false;
  }
  readConfigFile(path, error);
  return error.isEmpty() && writeConfigFile(path, doc, error);
}

bool SettingsDialog::importConfig(const QString &path, QString &error) {
  const auto doc = readConfigFile(path, error);
  if (doc.isEmpty()) {
    if (error.isEmpty())
      error = "找不到要导入的配置";
    return false;
  }
#ifdef Q_OS_WIN
  const auto general = doc["general"].toObject();
  const auto mode = general["injection_mode"].toString("unicode");
  const auto preview =
      doc["ui"].toObject()["preview_position"].toString("bar");
  if (!VoiceConfig::hotkey(general["hotkey"].toString("F8")) ||
      (mode != "unicode" && mode != "clipboard") ||
      !VoiceConfig::validPreviewPosition(preview)) {
    error = "无法识别配置中的快捷键、文本输入方式或实时预览设置";
    return false;
  }
#endif
  if (!source.save(doc, error))
    return false;
  emit skinChanged();
  applied();
  return true;
}

bool SettingsDialog::saveAll() {
  QString error;
  if (source.unified()) {
    QJsonObject doc;
    if (!collectConfig(doc, error) || !source.save(doc, error)) {
      setFeedback(error, "error");
      return false;
    }
#ifndef Q_OS_WIN
  } else if (VoiceConfig(configDir).unified()) {
    setFeedback("配置来源已更改，请重新打开设置", "error");
    return false;
  } else if (!saveFcitxIni(error) || !saveAsrJson(error) ||
             !savePolishJson(error) || !saveWordBookJson(error)) {
    setFeedback(error, "error");
    return false;
#endif
  }
  applied();
  return true;
}

void SettingsDialog::testPolishConnection() {
  const QString proto = polishProtoCombo->currentData().toString();
  const QString baseUrl = polishBaseUrlEdit->text().trimmed();
  const QString apiKey = polishApiKeyEdit->text().trimmed();
  const QString model = polishModelEdit->text().trimmed();
  if (apiKey.isEmpty() || model.isEmpty()) {
    testPolishStatus->setText("请先填写 API Key 和模型名称");
    return;
  }
  if (!baseUrl.isEmpty() && !baseUrl.startsWith("https://") &&
      !baseUrl.startsWith("http://")) {
    testPolishStatus->setText("Base URL 必须以 https:// 或 http:// 开头");
    return;
  }
  const QString endpoint = normalizePolishEndpoint(proto, baseUrl);
  QNetworkRequest req{QUrl(endpoint)};
  req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::ManualRedirectPolicy);
  req.setTransferTimeout(std::clamp(polishTimeoutMaxSpin->value(), 5, 60) *
                         1000);

  QJsonObject body;
  const QString sys =
      QStringLiteral("原样返回用户的中文短句，去掉语气词，只输出单行正文。");
  const QString sample = QStringLiteral("呃，测试连接 128。");
  const QString thinking = polishThinkingCombo->currentData().toString();

  if (proto == "anthropic_messages") {
    req.setRawHeader("x-api-key", apiKey.toUtf8());
    req.setRawHeader("anthropic-version", "2023-06-01");
    int maxTokens =
        polishMaxTokensSpin->value() > 0 ? polishMaxTokensSpin->value() : 2048;
    body["model"] = model;
    body["system"] = sys;
    body["messages"] =
        QJsonArray{QJsonObject{{"role", "user"}, {"content", sample}}};
    if (thinking == "enabled") {
      const int budget = std::max(1024, polishBudgetSpin->value());
      maxTokens = std::max(maxTokens, budget + 1024);
      body["thinking"] =
          QJsonObject{{"type", "enabled"}, {"budget_tokens", budget}};
    }
    body["max_tokens"] = maxTokens;
  } else {
    req.setRawHeader("Authorization", "Bearer " + apiKey.toUtf8());
    body["model"] = model;
    body["messages"] = QJsonArray{
        QJsonObject{{"role", "system"}, {"content", sys}},
        QJsonObject{{"role", "user"}, {"content", sample}},
    };
    if (proto == "volc_ark" &&
        (thinking == "disabled" || thinking == "enabled" || thinking == "auto"))
      body["thinking"] = QJsonObject{{"type", thinking}};
    if (proto == "openai_chat" && thinking == "enabled") {
      const QString effort = polishEffortCombo->currentData().toString();
      if (!effort.isEmpty() && effort != "default")
        body["reasoning_effort"] = effort;
    }
    if (polishMaxTokensSpin->value() > 0)
      body["max_tokens"] = polishMaxTokensSpin->value();
  }

  const QString testedId =
      (editingProfileIdx >= 0 && editingProfileIdx < polishProfiles.size())
          ? polishProfiles[editingProfileIdx].id
          : QString();
  testPolishBtn->setEnabled(false);
  testPolishStatus->setText("正在请求 " + endpoint + " …");
  auto timer = std::make_shared<QElapsedTimer>();
  timer->start();
  auto *reply =
      network.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
  connect(
      reply, &QNetworkReply::finished, this,
      [this, reply, proto, timer, testedId] {
        reply->deleteLater();
        testPolishBtn->setEnabled(true);
        const bool sameProfile =
            editingProfileIdx >= 0 &&
            editingProfileIdx < polishProfiles.size() &&
            polishProfiles[editingProfileIdx].id == testedId;
        if (!sameProfile)
          return;
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto payload = reply->readAll();
        if (reply->error() != QNetworkReply::NoError) {
          const QString snippet =
              QString::fromUtf8(payload.left(180)).simplified();
          testPolishStatus->setText(
              QString("连接失败（HTTP %1）：%2")
                  .arg(status)
                  .arg(snippet.isEmpty() ? reply->errorString() : snippet));
          return;
        }
        const auto obj = QJsonDocument::fromJson(payload).object();
        QString text;
        if (proto == "anthropic_messages") {
          for (const auto &blk : obj["content"].toArray()) {
            if (blk.toObject()["type"].toString() == "text")
              text += blk.toObject()["text"].toString();
          }
        } else {
          text = obj["choices"]
                     .toArray()
                     .at(0)
                     .toObject()["message"]
                     .toObject()["content"]
                     .toString();
        }
        text = text.trimmed();
        static const QRegularExpression thinkBlock(
            R"(\A<(?:think|thinking)>[\s\S]*?</(?:think|thinking)>\s*)");
        text.remove(thinkBlock);
        text = text.trimmed();
        if (text.isEmpty()) {
          testPolishStatus->setText(
              "已收到 200 响应，但未解析出正文，请核对协议与模型名");
        } else {
          testPolishStatus->setText(
              QString("连接成功（%1 秒）→ %2")
                  .arg(timer->elapsed() / 1000.0, 0, 'f', 2)
                  .arg(text.left(60)));
        }
      });
}

static QString ensureSlash(QString dir) {
  if (!dir.endsWith('/'))
    dir += '/';
  return dir;
}

static std::optional<QJsonObject> readRegularJsonObject(const QString &path,
                                                        bool &exists) {
  const QFileInfo info(path);
  if (info.isSymLink()) {
    exists = true;
    return std::nullopt;
  }
  if (!info.exists()) {
    exists = false;
    return QJsonObject{};
  }
  exists = true;
  QFile file(path);
  if (!info.isFile() || !file.open(QIODevice::ReadOnly))
    return std::nullopt;
  const auto raw = file.readAll();
  if (file.error() != QFile::NoError || raw.trimmed().isEmpty())
    return std::nullopt;
  const auto doc = QJsonDocument::fromJson(raw);
  if (!doc.isObject())
    return std::nullopt;
  return doc.object();
}

static bool validWordBookObject(const QJsonObject &obj) {
  if (!obj["enabled"].isBool() || !obj["words"].isObject())
    return false;
  const auto words = obj["words"].toObject();
  return std::all_of(words.begin(), words.end(),
                     [](const QJsonValue &v) { return v.isString(); });
}

static bool updateField(VoiceConfig &source, const QString &section,
                        const QString &key, const QJsonValue &value,
                        QString &error) {
  auto doc = source.root;
  doc["schema_version"] = 1;
  auto obj = doc.value(section).toObject();
  obj[key] = value;
  doc[section] = obj;
  return source.save(doc, error);
}

std::optional<bool> SettingsDialog::readPolishEnabled(const QString &dir) {
  const VoiceConfig source(dir);
  if (!source.error.isEmpty())
    return {};
  if (source.unified())
    return source.root["polish"].toObject()["enabled"].toBool();
  return QFileInfo::exists(ensureSlash(dir) + "polish.enabled");
}

bool SettingsDialog::togglePolishEnabled(const QString &dir, bool enabled,
                                         QString &error) {
  VoiceConfig source(dir);
  if (source.unified())
    return updateField(source, "polish", "enabled", enabled, error);
  QFile flag(ensureSlash(dir) + "polish.enabled");
  if (enabled == flag.exists())
    return true;
  if (enabled ? (QFileInfo::exists(ensureSlash(dir) + "ark.json") &&
                 flag.open(QIODevice::WriteOnly | QIODevice::NewOnly))
              : flag.remove())
    return true;
  error = "无法切换 AI 润色";
  return false;
}

static std::optional<QJsonObject> quickProfiles(const VoiceConfig &source) {
  if (!source.error.isEmpty())
    return {};
  if (source.unified()) {
    const auto polish = source.root["polish"].toObject();
    if (!polish.contains("profiles"))
      return {};
    return polish;
  }
  bool exists = false;
  const auto obj = readRegularJsonObject(
      QFileInfo(source.path).dir().filePath("ark.json"), exists);
  return exists ? obj : std::nullopt;
}

QList<QuickProfileItem>
    SettingsDialog::readQuickProfiles(const QString &voiceConfigDir) {
  QList<QuickProfileItem> out;
  const auto obj = quickProfiles(VoiceConfig(voiceConfigDir));
  if (!obj)
    return out;
  if (obj->contains("profiles") && (*obj)["profiles"].isArray()) {
    const QString activeId = (*obj)["active_profile"].toString().trimmed();
    const auto arr = (*obj)["profiles"].toArray();
    for (int i = 0; i < arr.size(); ++i) {
      if (!arr[i].isObject())
        continue;
      const auto p = arr[i].toObject();
      QuickProfileItem item;
      item.id = p["id"].toString().trimmed();
      if (item.id.isEmpty())
        continue;
      item.protocol = canonicalProtocol(p["protocol"].toString());
      item.name = p["name"].toString().trimmed();
      if (item.name.isEmpty())
        item.name = protocolShortLabel(item.protocol);
      item.model = p["model"].toString().trimmed();
      item.configured =
          !p["api_key"].toString().trimmed().isEmpty() && !item.model.isEmpty();
      item.active = activeId.isEmpty() ? out.isEmpty() : (item.id == activeId);
      out.append(item);
    }
    return out;
  }
  // Legacy flat ark.json
  QuickProfileItem legacy;
  legacy.protocol = canonicalProtocol((*obj)["protocol"].toString());
  legacy.id = legacy.protocol;
  legacy.name = protocolShortLabel(legacy.protocol);
  legacy.model = (*obj)["model"].toString().trimmed();
  legacy.configured = !(*obj)["api_key"].toString().trimmed().isEmpty() &&
                      !legacy.model.isEmpty();
  legacy.active = true;
  out.append(legacy);
  return out;
}

bool SettingsDialog::switchActivePolishProfile(const QString &voiceConfigDir,
                                               const QString &profileId,
                                               QString &error) {
  const QString targetId = profileId.trimmed();
  if (targetId.isEmpty()) {
    error = "无效的润色实例 ID";
    return false;
  }
  VoiceConfig source(voiceConfigDir);
  auto obj = quickProfiles(source);
  if (!obj) {
    error = "请先在详细设置中配置 AI 润色";
    return false;
  }
  if (!obj->contains("profiles") || !(*obj)["profiles"].isArray()) {
    return true;
  }
  const auto arr = (*obj)["profiles"].toArray();
  const bool found =
      std::any_of(arr.begin(), arr.end(), [&](const QJsonValue &v) {
        return v.isObject() &&
               v.toObject()["id"].toString().trimmed() == targetId;
      });
  if (!found) {
    error = "未找到指定的润色实例";
    return false;
  }
  if (source.unified())
    return updateField(source, "polish", "active_profile", targetId, error);
  const QString path = ensureSlash(voiceConfigDir) + "ark.json";
  (*obj)["active_profile"] = targetId;
  return writeOwnerOnlyFile(
      path, QJsonDocument(*obj).toJson(QJsonDocument::Indented), error);
}

std::optional<bool>
    SettingsDialog::readWordBookEnabled(const QString &voiceConfigDir) {
  const VoiceConfig source(voiceConfigDir);
  if (!source.error.isEmpty())
    return {};
  if (source.unified())
    return source.root["corrections"].toObject()["enabled"].toBool();
  bool exists = false;
  const auto obj = readRegularJsonObject(
      ensureSlash(voiceConfigDir) + "corrections.json", exists);
  if (!obj)
    return std::nullopt;
  if (!exists)
    return true;
  if (!validWordBookObject(*obj))
    return std::nullopt;
  return (*obj)["enabled"].toBool();
}

bool SettingsDialog::toggleWordBookEnabled(const QString &voiceConfigDir,
                                           bool enabled, QString &error) {
  VoiceConfig source(voiceConfigDir);
  if (source.unified())
    return updateField(source, "corrections", "enabled", enabled, error);
  const QString path = ensureSlash(voiceConfigDir) + "corrections.json";
  bool exists = false;
  auto obj = readRegularJsonObject(path, exists);
  if (!obj) {
    error = "无法读取 corrections.json，为避免覆盖未修改";
    return false;
  }
  if (!exists) {
    obj = QJsonObject{{"enabled", enabled}, {"words", QJsonObject{}}};
  } else {
    if (!validWordBookObject(*obj)) {
      error = "corrections.json 格式损坏，为避免覆盖未修改";
      return false;
    }
    (*obj)["enabled"] = enabled;
  }
  return writeOwnerOnlyFile(
      path, QJsonDocument(*obj).toJson(QJsonDocument::Indented), error);
}
