#include "skin_picker.h"
#include "skin_store.h"
#include <QVBoxLayout>
SkinPicker::SkinPicker(const QString &folder) : directory(folder) {
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  list.setObjectName("skinList");
  list.setAccessibleName("选择皮肤，预览待机和录音状态");
  list.setIconSize(QSize(396, 54));
  list.setSpacing(4);
  list.setMinimumHeight(244);
  layout->addWidget(&list);
  hint.setProperty("mutedText", true);
  hint.setTextFormat(Qt::PlainText);
  hint.setWordWrap(true);
  hint.hide();
  layout->addWidget(&hint);
  connect(&list, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *item) {
            selected = item->data(Qt::UserRole).toString();
            emit skinSelected(selected);
          });
}
void SkinPicker::reload(const QString &id) {
  selected = id;
  list.clear();
  const SkinCatalog catalog(directory, id);
  for (const auto &entry : catalog.entries) {
    auto *item =
        new QListWidgetItem(renderSkinPreview(entry.skin, devicePixelRatioF()),
                            entry.skin.name, &list);
    item->setData(Qt::UserRole, entry.id);
    item->setToolTip(entry.id);
  }
  list.setCurrentRow(catalog.selected);
  if (catalog.invalid > 0) {
    hint.setText(QString("已跳过 %1 个无效皮肤文件").arg(catalog.invalid));
    hint.show();
  } else {
    hint.clear();
    hint.hide();
  }
}
