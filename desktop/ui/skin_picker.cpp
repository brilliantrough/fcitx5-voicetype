#include "ui/skin_picker.h"
#include "settings/settings_dialog.h"
#include <QDir>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

static QIcon preview(const Skin &skin, qreal ratio) {
  QPixmap pixmap(QSize(396, 56) * ratio);
  pixmap.setDevicePixelRatio(ratio);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  BarView view;
  view.mode = "idle";
  view.polish = true;
  view.profileLabel = QStringLiteral("火山方舟");
  painter.save();
  painter.translate(0, (56 - skin.height) / 2.0);
  const auto idleRow = skin.layout(view);
  const qreal idleScale =
      std::min(1.0, 178.0 / std::max(1, idleRow.size.width()));
  painter.scale(idleScale, idleScale);
  skin.paint(painter, idleRow, view);
  painter.restore();
  view.mode = "recording";
  view.seconds = 12;
  view.peaks = {0, 3, 8, 5, 2, 6, 10, 7, 4, 6, 3, 1, 4, 0};
  painter.translate(188, (56 - skin.height) / 2.0);
  const auto row = skin.layout(view);
  const qreal scale = std::min(1.0, 204.0 / std::max(1, row.size.width()));
  painter.scale(scale, scale);
  skin.paint(painter, row, view);
  painter.end();
  QIcon icon(pixmap);
  icon.addPixmap(pixmap, QIcon::Selected);
  return icon;
}

SkinPicker::SkinPicker(QSettings &prefs, const QString &folder)
    : settings(prefs), directory(folder) {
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
  list.setIconSize({396, 56});
  list.setSpacing(2);
  layout->addWidget(&list);
  hint.setTextFormat(Qt::PlainText);
  hint.setWordWrap(true);
  layout->addWidget(&hint);
  connect(refresh, &QPushButton::clicked, this, &SkinPicker::reload);
  connect(close, &QPushButton::clicked, this, &SkinPicker::back);
  connect(&list, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *item) {
            VoiceConfig config(QFileInfo(directory).absolutePath());
            QString error;
            if (!config.setUi(settings, "skin",
                              item->data(Qt::UserRole).toString(), error)) {
              hint.setText(error);
              list.setCurrentRow(selected);
              return;
            }
            selected = list.row(item);
            emit changed();
          });
  reload();
}

void SkinPicker::reload() {
  const auto target =
      VoiceConfig(QFileInfo(directory).absolutePath()).skin(settings);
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
        fallback = static_cast<int>(skins.size());
      if (id == target)
        selected = static_cast<int>(skins.size());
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
