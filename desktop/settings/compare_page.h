#pragma once
#include "config/config_models.h"
#include <QComboBox>
#include <QLabel>
#include <QList>
#include <QMap>
#include <QNetworkAccessManager>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>

class QNetworkReply;

namespace vt {
class Transcript;

struct PolishContext {
  QList<PolishProfile> profiles;
  QString activeProfileId;
  QStringList hotwords;
  QMap<QString, QString> hints;
};

class ComparePage final : public QWidget {
  Q_OBJECT
public:
  explicit ComparePage(const RecentComparison &recent,
                       std::function<PolishContext()> contextProvider = {});
  ~ComparePage() override;
  void setRecentComparison(const RecentComparison &recent);
  void refreshProfiles();

signals:
  void pickedWord(const QString &picked);
  void comparisonCleared();
  void comparisonUpdated(const RecentComparison &recent);
  void feedback(const QString &text, const QString &kind);

private:
  void updateActionState();
  void cancelInFlight();
  void triggerRepolish();

  std::function<PolishContext()> contextProvider_;
  RecentComparison recent_;
  bool hasProfiles_ = false;
  QNetworkAccessManager network_;
  QPointer<QNetworkReply> activeReply_;
  quint64 requestGen_ = 0;

  QLabel *compareSummaryLabel = nullptr;
  Transcript *compareBefore = nullptr;
  QPlainTextEdit *compareAfter = nullptr;
  QComboBox *repolishProfileCombo = nullptr;
  QPushButton *repolishBtn = nullptr;
  QPushButton *copyResultBtn = nullptr;
  QPushButton *compareClearBtn = nullptr;
};
} // namespace vt
