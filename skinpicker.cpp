#include "skinpicker.h"
#include <QDir>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

static QIcon preview(const Skin &skin, qreal ratio) {
  QPixmap pixmap(QSize(362, 56) * ratio);
  pixmap.setDevicePixelRatio(ratio);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  BarView view;
  view.mode = "idle";
  view.polish = true;
  painter.translate(0, (56 - skin.height) / 2.0);
  skin.paint(painter, skin.layout(view), view);
  view.mode = "recording";
  view.seconds = 12;
  view.peaks = {0, 3, 8, 5, 2, 6, 10, 7, 4, 6, 3, 1, 4, 0};
  painter.translate(126, 0);
  const auto row = skin.layout(view);
  const qreal scale = std::min(1.0, 236.0 / row.size.width());
  painter.scale(scale, scale);
  skin.paint(painter, row, view);
  painter.end();
  QIcon icon(pixmap);
  icon.addPixmap(pixmap, QIcon::Selected);
  return icon;
}

SkinPicker::SkinPicker(QSettings &settings, const QString &directory)
    : settings(settings), directory(directory) {
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(18, 16, 18, 18);
  auto *header = new QHBoxLayout;
  auto *title = new QLabel("悬浮条皮肤");
  title->setObjectName("title");
  header->addWidget(title, 1);
  auto *refresh = new QPushButton("重新加载");
  auto *close = new QPushButton("返回对比");
  header->addWidget(refresh);
  header->addWidget(close);
  layout->addLayout(header);
  list.setAccessibleName("选择皮肤，预览待机和录音状态");
  list.setFocusPolicy(Qt::NoFocus);
  list.setIconSize({362, 56});
  list.setSpacing(2);
  layout->addWidget(&list);
  hint.setTextFormat(Qt::PlainText);
  hint.setWordWrap(true);
  layout->addWidget(&hint);
  connect(refresh, &QPushButton::clicked, this, &SkinPicker::reload);
  connect(close, &QPushButton::clicked, this, &SkinPicker::back);
  connect(&list, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *item) {
            selected = list.row(item);
            this->settings.setValue("skin", item->data(Qt::UserRole));
            emit changed();
          });
  reload();
}

void SkinPicker::reload() {
  const auto target = settings.value("skin").toString();
  list.clear();
  skins.clear();
  selected = -1;
  int fallback = 0;
  int invalid = 0;
  for (const auto &dir : {QString(":/themes"), directory}) {
    const auto files = QDir(dir).entryInfoList(
        {"*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name);
    for (const auto &file : files) {
      auto skin = Skin::load(file.filePath());
      if (!skin) {
        ++invalid;
        qWarning() << "Invalid VoiceType skin:" << file.fileName();
        continue;
      }
      const QString id =
          (dir == directory ? "user/" : "builtin/") + file.fileName();
      if (id == "builtin/classic.json")
        fallback = skins.size();
      if (id == target)
        selected = skins.size();
      skins.append(*skin);
      auto *item = new QListWidgetItem(preview(*skin, devicePixelRatioF()),
                                       skin->name, &list);
      item->setData(Qt::UserRole, id);
      item->setToolTip(id);
    }
  }
  if (selected < 0)
    selected = fallback;
  const auto folder = directory.startsWith(QDir::homePath() + '/')
                          ? "~" + directory.mid(QDir::homePath().size())
                          : directory;
  hint.setText(
      invalid
          ? QString("已跳过 %1 个无效皮肤。请检查 %2").arg(invalid).arg(folder)
          : "单击切换。自定义皮肤目录：" + folder);
  list.setCurrentRow(selected);
  emit changed();
}
