#include "compare_page.h"
#include "polish_tester.h"
#include "settings_theme.h"
#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QNetworkReply>
#include <QTextCursor>
#include <QTextEdit>
#include <QVBoxLayout>

namespace vt {
// Paint a range without making the transcript a primary clipboard selection.
class Transcript : public QPlainTextEdit {
  int anchor = 0;

  void mousePressEvent(QMouseEvent *e) override {
    if (e->button() != Qt::LeftButton)
      return;
    anchor = cursorForPosition(e->pos()).position();
    setExtraSelections({});
  }
  void mouseMoveEvent(QMouseEvent *e) override {
    if (!(e->buttons() & Qt::LeftButton))
      return;
    QTextEdit::ExtraSelection range;
    range.cursor = cursorForPosition(e->pos());
    range.cursor.setPosition(anchor, QTextCursor::KeepAnchor);
    range.format.setBackground(palette().highlight());
    range.format.setForeground(palette().highlightedText());
    setExtraSelections({range});
  }

public:
  QString picked() const {
    return extraSelections().value(0).cursor.selectedText().trimmed();
  }
};

ComparePage::~ComparePage() { cancelInFlight(); }

void ComparePage::cancelInFlight() {
  ++requestGen_;
  if (activeReply_) {
    activeReply_->abort();
    activeReply_.clear();
  }
  repolishBtn->setText("重新润色");
}

void ComparePage::updateActionState() {
  const bool busy = !activeReply_.isNull();
  const bool hasRaw = !recent_.raw.trimmed().isEmpty();
  const bool hasCommitted = !compareAfter->toPlainText().isEmpty();
  repolishProfileCombo->setEnabled(!busy && hasProfiles_);
  repolishBtn->setEnabled(!busy && hasRaw && hasProfiles_);
  repolishBtn->setToolTip(
      !hasProfiles_
          ? QStringLiteral("请先在「AI 润色」页配置至少一个润色实例")
          : !hasRaw ? QStringLiteral("暂无可重新润色的识别原文")
                    : QStringLiteral("使用所选润色实例重新润色识别原文"));
  copyResultBtn->setEnabled(hasCommitted);
  compareClearBtn->setEnabled(!recent_.raw.isEmpty() ||
                              !recent_.committed.isEmpty());
}

void ComparePage::refreshProfiles() {
  const QString prevId = repolishProfileCombo->currentData().toString();
  repolishProfileCombo->clear();
  hasProfiles_ = false;
  QString activeId;
  if (contextProvider_) {
    const auto ctx = contextProvider_();
    activeId = ctx.activeProfileId;
    for (const auto &p : ctx.profiles) {
      if (p.apiKey.trimmed().isEmpty() || p.model.trimmed().isEmpty())
        continue;
      hasProfiles_ = true;
      const QString name =
          p.name.isEmpty() ? protocolShortLabel(p.protocol) : p.name;
      repolishProfileCombo->addItem(
          QStringLiteral("%1 · %2").arg(name, p.model), p.id);
    }
  }
  if (!hasProfiles_) {
    repolishProfileCombo->addItem("未配置润色实例", QString());
  } else {
    int pick = !prevId.isEmpty() ? repolishProfileCombo->findData(prevId) : -1;
    if (pick < 0 && !activeId.isEmpty())
      pick = repolishProfileCombo->findData(activeId);
    repolishProfileCombo->setCurrentIndex(pick >= 0 ? pick : 0);
  }
  updateActionState();
}

void ComparePage::setRecentComparison(const RecentComparison &recent) {
  cancelInFlight();
  recent_ = recent;
  compareSummaryLabel->setText(
      recent_.summary.isEmpty() ? QStringLiteral("暂无记录") : recent_.summary);
  compareBefore->setExtraSelections({});
  compareBefore->setPlainText(recent_.raw);
  compareAfter->setPlainText(recent_.committed);
  updateActionState();
}

void ComparePage::triggerRepolish() {
  if (activeReply_ || recent_.raw.trimmed().isEmpty())
    return;
  const QString selectedId = repolishProfileCombo->currentData().toString();
  if (selectedId.isEmpty() || !contextProvider_) {
    emit feedback("请先配置可用的润色实例", "error");
    return;
  }
  const auto ctx = contextProvider_();
  PolishProfile picked;
  bool found = false;
  for (const auto &p : ctx.profiles) {
    if (p.id == selectedId) {
      picked = p;
      found = true;
      break;
    }
  }
  if (!found) {
    refreshProfiles();
    emit feedback("所选润色实例已不存在，请重新选择", "error");
    return;
  }

  const QString prompt =
      buildDefaultPolishPrompt(picked.systemPrompt, ctx.hotwords, ctx.hints);
  const quint64 gen = ++requestGen_;
  repolishBtn->setText("正在润色…");
  repolishBtn->setEnabled(false);
  repolishProfileCombo->setEnabled(false);

  activeReply_ = runPolishOnce(
      network_, picked, prompt, recent_.raw, this,
      [this, gen](const PolishOutcome &out) {
        if (gen != requestGen_)
          return;
        activeReply_.clear();
        repolishBtn->setText("重新润色");
        if (!out.ok) {
          updateActionState();
          emit feedback(QStringLiteral("重新润色失败：%1").arg(out.error),
                        "error");
          return;
        }
        recent_.committed = out.text;
        recent_.polishFailed = false;
        recent_.summary = QStringLiteral("重新润色完成 · %1 秒")
                              .arg(out.elapsedMs / 1000.0, 0, 'f', 2);
        compareSummaryLabel->setText(recent_.summary);
        compareAfter->setPlainText(recent_.committed);
        updateActionState();
        emit comparisonUpdated(recent_);
        emit feedback("重新润色完成，可点击复制结果", "ok");
      });
}

ComparePage::ComparePage(const RecentComparison &recent,
                         std::function<PolishContext()> contextProvider)
    : contextProvider_(std::move(contextProvider)) {
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 20, 28, 20);
  layout->setSpacing(12);

  auto *card = makeCard();
  auto *cardLayout = qobject_cast<QVBoxLayout *>(card->layout());

  auto *topBar = new QHBoxLayout;
  topBar->setSpacing(8);
  compareSummaryLabel = new QLabel;
  compareSummaryLabel->setProperty("cardTitle", true);
  auto *addPickedBtn = new QPushButton("加入错词本");
  addPickedBtn->setObjectName("addPickedBtn");
  addPickedBtn->setProperty("accentOutline", true);
  addPickedBtn->setCursor(Qt::PointingHandCursor);
  addPickedBtn->setToolTip("在原文中拖选错词后点击");
  compareClearBtn = new QPushButton("清除");
  compareClearBtn->setObjectName("ghostBtn");
  compareClearBtn->setCursor(Qt::PointingHandCursor);
  topBar->addWidget(compareSummaryLabel, 1);
  topBar->addWidget(addPickedBtn);
  topBar->addWidget(compareClearBtn);
  cardLayout->addLayout(topBar);

  auto *rawLbl = new QLabel("识别原文");
  rawLbl->setProperty("mutedText", true);
  compareBefore = new Transcript;
  compareBefore->setReadOnly(true);
  compareBefore->setUndoRedoEnabled(false);
  compareBefore->setTextInteractionFlags(Qt::NoTextInteraction);
  compareBefore->setPlaceholderText("暂无内容");

  auto *afterBar = new QHBoxLayout;
  afterBar->setSpacing(8);
  auto *afterLbl = new QLabel("上屏文字");
  afterLbl->setProperty("mutedText", true);
  repolishProfileCombo = new QComboBox;
  repolishProfileCombo->setObjectName("repolishProfileCombo");
  repolishProfileCombo->setMinimumWidth(180);
  repolishProfileCombo->setMaximumWidth(280);
  repolishBtn = new QPushButton("重新润色");
  repolishBtn->setObjectName("repolishBtn");
  repolishBtn->setProperty("accentOutline", true);
  repolishBtn->setCursor(Qt::PointingHandCursor);
  copyResultBtn = new QPushButton("复制结果");
  copyResultBtn->setObjectName("copyResultBtn");
  copyResultBtn->setProperty("secondaryBtn", true);
  copyResultBtn->setCursor(Qt::PointingHandCursor);
  afterBar->addWidget(afterLbl);
  afterBar->addStretch(1);
  afterBar->addWidget(repolishProfileCombo);
  afterBar->addWidget(repolishBtn);
  afterBar->addWidget(copyResultBtn);

  compareAfter = new QPlainTextEdit;
  compareAfter->setObjectName("compareAfter");
  compareAfter->setReadOnly(true);
  compareAfter->setUndoRedoEnabled(false);
  compareAfter->setPlaceholderText("暂无内容");

  cardLayout->addWidget(rawLbl);
  cardLayout->addWidget(compareBefore, 1);
  cardLayout->addLayout(afterBar);
  cardLayout->addWidget(compareAfter, 1);
  layout->addWidget(card, 1);

  refreshProfiles();
  setRecentComparison(recent);
  connect(addPickedBtn, &QPushButton::clicked, this, [this] {
    const QString picked = compareBefore->picked();
    compareBefore->setExtraSelections({});
    emit pickedWord(picked);
  });
  connect(repolishBtn, &QPushButton::clicked, this,
          &ComparePage::triggerRepolish);
  connect(copyResultBtn, &QPushButton::clicked, this, [this] {
    const QString text = compareAfter->toPlainText();
    if (text.isEmpty())
      return;
    if (auto *cb = QApplication::clipboard())
      cb->setText(text);
    emit feedback("已复制润色结果", "ok");
  });
  connect(compareClearBtn, &QPushButton::clicked, this, [this] {
    setRecentComparison({});
    emit comparisonCleared();
  });
}

} // namespace vt
