#include "appearance_page.h"
#include "settings_theme.h"
#include "ui/skin_picker.h"
#include <QPushButton>
#include <QVBoxLayout>
namespace vt {
AppearancePage::AppearancePage(const QString &dir) {
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 20, 28, 24);
  layout->setSpacing(14);

  auto *skinCard = makeCard("悬浮条皮肤");
  auto *topRow = new QHBoxLayout;
  topRow->addStretch(1);
  auto *openDirBtn = new QPushButton("打开目录");
  openDirBtn->setObjectName("ghostBtn");
  openDirBtn->setCursor(Qt::PointingHandCursor);
  auto *reloadBtn = new QPushButton("刷新");
  reloadBtn->setObjectName("secondaryBtn");
  reloadBtn->setCursor(Qt::PointingHandCursor);
  topRow->addWidget(openDirBtn);
  topRow->addWidget(reloadBtn);
  qobject_cast<QVBoxLayout *>(skinCard->layout())->addLayout(topRow);

  picker = new SkinPicker(dir + "themes");
  skinCard->layout()->addWidget(picker);
  layout->addWidget(skinCard);
  layout->addStretch(1);

  connect(reloadBtn, &QPushButton::clicked, picker, &SkinPicker::refresh);
  connect(openDirBtn, &QPushButton::clicked, this,
          &AppearancePage::openRequested);
  connect(picker, &SkinPicker::skinSelected, this,
          &AppearancePage::skinSelected);
}
void AppearancePage::reloadSkins(const QString &skin) { picker->reload(skin); }
} // namespace vt
