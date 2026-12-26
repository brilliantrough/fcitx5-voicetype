#include "appearance_page.h"
#include "settings_theme.h"
#include "ui/skin.h"
#include <QDir>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSize>
#include <QVBoxLayout>
namespace vt {
static QIcon renderSkinPreview(const Skin &skin, qreal ratio) {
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

AppearancePage::AppearancePage(const QString &dir) : configDir(dir) {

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

  connect(reloadBtn, &QPushButton::clicked, this,
          [this] { reloadSkins(target); });
  connect(openDirBtn, &QPushButton::clicked, this,
          &AppearancePage::openRequested);
  connect(skinList, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *item) {
            target = item->data(Qt::UserRole).toString();
            emit skinSelected(target);
          });
}
void AppearancePage::reloadSkins(const QString &skinId) {
  target = skinId;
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

} // namespace vt
