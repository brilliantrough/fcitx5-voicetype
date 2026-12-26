#pragma once
#include "config/config_models.h"
#include <QFrame>
#include <optional>
namespace vt {
struct QuickMenuState {
  bool online, polish;
  std::optional<bool> wordBook;
  QList<QuickProfileItem> profiles;
  QString summary;
};
class QuickMenuPanel final : public QFrame {
  Q_OBJECT
public:
  QuickMenuPanel(QWidget &host, const QuickMenuState &state);
signals:
  void closeRequested();
  void polishRequested();
  void wordBookRequested();
  void profileRequested(const QuickProfileItem &profile);
  void compareRequested();
  void updateRequested();
  void settingsRequested();
};
} // namespace vt
