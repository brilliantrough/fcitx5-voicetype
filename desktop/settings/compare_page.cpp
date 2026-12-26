#include "compare_page.h"
#include "settings_theme.h"
#include <QFrame>
#include <QHBoxLayout>
#include <QMouseEvent>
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

void ComparePage::setRecentComparison(const RecentComparison &recent) {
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

ComparePage::ComparePage(const RecentComparison &recent)
    : recentCompare(recent) {

  auto *layout = new QVBoxLayout(this);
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
    emit pickedWord(picked);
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
}

} // namespace vt
