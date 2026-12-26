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

  picker = new SkinPicker(dir + "themes");
  skinCard->layout()->addWidget(picker);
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

  connect(reloadBtn, &QPushButton::clicked, picker, &SkinPicker::refresh);
  connect(openDirBtn, &QPushButton::clicked, this,
          &AppearancePage::openRequested);
  connect(picker, &SkinPicker::skinSelected, this,
          &AppearancePage::skinSelected);
}
void AppearancePage::reloadSkins(const QString &skin) { picker->reload(skin); }
} // namespace vt
