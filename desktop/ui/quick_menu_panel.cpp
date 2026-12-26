#include "quick_menu_panel.h"
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
namespace vt {
QuickMenuPanel::QuickMenuPanel(QWidget &host, const QuickMenuState &state)
    : QFrame(&host) {
  setObjectName("quickCard");
  auto *quickMenuBody = new QVBoxLayout(this);
  quickMenuBody->setContentsMargins(10, 10, 10, 10);
  quickMenuBody->setSpacing(4);

  auto addMenuDivider = [&] {
    auto *line = new QFrame;
    line->setObjectName("divider");
    quickMenuBody->addWidget(line);
  };
  auto addToggleMenuRow = [&](const QString &title, bool on,
                              const QString &stateText) {
    auto *btn = new QPushButton;
    btn->setProperty("menuRow", true);
    btn->setFocusPolicy(Qt::NoFocus);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setMinimumHeight(32);
    auto *hl = new QHBoxLayout(btn);
    hl->setContentsMargins(8, 4, 8, 4);
    hl->setSpacing(8);
    auto *lbl = new QLabel(title);
    auto *pill = new QLabel(stateText);
    pill->setProperty("pill", on ? "on" : "off");
    hl->addWidget(lbl, 1);
    hl->addWidget(pill);
    quickMenuBody->addWidget(btn);
    return btn;
  };
  // Header
  auto *headRow = new QWidget;
  auto *hl = new QHBoxLayout(headRow);
  hl->setContentsMargins(6, 2, 2, 4);
  hl->setSpacing(6);
  auto *title = new QLabel("VoiceType 快捷设置");
  title->setObjectName("menuTitle");
  auto *statusDot = new QLabel(!state.online ? "离线" : "就绪");
  statusDot->setProperty("pill", !state.online ? "off" : "on");
  auto *closeBtn = new QPushButton("×");
  closeBtn->setObjectName("closeBtn");
  closeBtn->setFocusPolicy(Qt::NoFocus);
  closeBtn->setCursor(Qt::PointingHandCursor);

  connect(closeBtn, &QPushButton::clicked, this,
          &QuickMenuPanel::closeRequested);
  hl->addWidget(title);
  hl->addWidget(statusDot);
  hl->addStretch(1);
  hl->addWidget(closeBtn);
  quickMenuBody->addWidget(headRow);

  addMenuDivider();

  // Quick toggles
  const bool polishOn = state.polish;
  auto *polishRow =
      addToggleMenuRow("AI 文本润色", polishOn, polishOn ? "已开启" : "已关闭");
  connect(polishRow, &QPushButton::clicked, this,
          &QuickMenuPanel::polishRequested);
  const auto wbState = state.wordBook;
  const bool wbOn = wbState.value_or(false);
  auto *wbRow = addToggleMenuRow(
      "本地错词本", wbOn, !wbState ? "配置异常" : (wbOn ? "已开启" : "已关闭"));
  wbRow->setObjectName("wordBookToggle");
  connect(wbRow, &QPushButton::clicked, this,
          &QuickMenuPanel::wordBookRequested);
  // Quick polish instance switcher
  const QFontMetrics fm(font());
  const auto &profiles = state.profiles;
  if (!profiles.isEmpty()) {
    addMenuDivider();
    auto *sec = new QLabel("润色模型实例");
    sec->setProperty("section", true);
    quickMenuBody->addWidget(sec);
    for (const auto &p : profiles) {
      auto *btn = new QPushButton;
      btn->setProperty("menuRow", true);
      btn->setProperty("active", p.active);
      btn->setFocusPolicy(Qt::NoFocus);
      btn->setCursor(Qt::PointingHandCursor);
      btn->setMinimumHeight(30);
      const QString rawSub = p.configured ? p.model : QStringLiteral("未配置");
      btn->setToolTip(p.name + " · " + rawSub);
      auto *rowLayout = new QHBoxLayout(btn);
      rowLayout->setContentsMargins(8, 3, 8, 3);
      rowLayout->setSpacing(6);
      auto *mark = new QLabel(p.active ? "✓" : " ");
      mark->setFixedWidth(12);
      auto *name = new QLabel(fm.elidedText(p.name, Qt::ElideRight, 118));
      auto *sub = new QLabel(fm.elidedText(rawSub, Qt::ElideRight, 102));
      sub->setProperty("muted", true);
      rowLayout->addWidget(mark);
      rowLayout->addWidget(name);
      rowLayout->addStretch(1);
      rowLayout->addWidget(sub);
      connect(btn, &QPushButton::clicked, this,
              [this, p] { emit profileRequested(p); });
      quickMenuBody->addWidget(btn);
    }
  }

  addMenuDivider();

  auto *cmpBtn = new QPushButton;
  cmpBtn->setProperty("menuRow", true);
  cmpBtn->setFocusPolicy(Qt::NoFocus);
  cmpBtn->setCursor(Qt::PointingHandCursor);
  cmpBtn->setMinimumHeight(32);
  const QString rawSummary =
      state.summary.isEmpty() ? QStringLiteral("暂无记录") : state.summary;
  cmpBtn->setToolTip(rawSummary);
  auto *cmpLayout = new QHBoxLayout(cmpBtn);
  cmpLayout->setContentsMargins(8, 4, 8, 4);
  cmpLayout->setSpacing(8);
  auto *cmpLbl = new QLabel("最近听写对比");
  auto *cmpMeta = new QLabel(fm.elidedText(rawSummary, Qt::ElideRight, 138));
  cmpMeta->setProperty("muted", true);
  cmpLayout->addWidget(cmpLbl);
  cmpLayout->addStretch(1);
  cmpLayout->addWidget(cmpMeta);
  connect(cmpBtn, &QPushButton::clicked, this,
          &QuickMenuPanel::compareRequested);
  quickMenuBody->addWidget(cmpBtn);

  auto *updateBtn = new QPushButton("检查更新…");
  updateBtn->setProperty("menuRow", true);
  updateBtn->setFocusPolicy(Qt::NoFocus);
  updateBtn->setCursor(Qt::PointingHandCursor);
  connect(updateBtn, &QPushButton::clicked, this,
          &QuickMenuPanel::updateRequested);
  quickMenuBody->addWidget(updateBtn);

  auto *settingsBtn = new QPushButton("详细设置…");
  settingsBtn->setObjectName("openSettingsBtn");
  settingsBtn->setFocusPolicy(Qt::NoFocus);
  settingsBtn->setCursor(Qt::PointingHandCursor);
  connect(settingsBtn, &QPushButton::clicked, this,
          &QuickMenuPanel::settingsRequested);
  quickMenuBody->addWidget(settingsBtn);
  for (auto *label : findChildren<QLabel *>())
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
}
} // namespace vt
