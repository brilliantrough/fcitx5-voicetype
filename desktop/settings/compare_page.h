#pragma once
#include "config/config_models.h"
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QString>
#include <QWidget>
namespace vt {
class Transcript;
}
namespace vt {
class ComparePage final : public QWidget {
  Q_OBJECT
public:
  explicit ComparePage(const RecentComparison &recent);
  void setRecentComparison(const RecentComparison &recent);
signals:
  void pickedWord(const QString &picked);
  void comparisonCleared();

private:
  RecentComparison recentCompare;
  QLabel *compareSummaryLabel = nullptr;
  Transcript *compareBefore = nullptr;
  QPlainTextEdit *compareAfter = nullptr;
  QPushButton *compareClearBtn = nullptr;
};
} // namespace vt
