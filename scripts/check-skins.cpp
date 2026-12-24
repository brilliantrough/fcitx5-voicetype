#include "../skinpicker.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QTemporaryDir dir;
  if (!dir.isValid())
    qFatal("Cannot create isolated skin directory");
  const auto ini = dir.filePath("settings.ini");
  QSettings settings(ini, QSettings::IniFormat);
  settings.setValue("position", QPoint(7, 9));
  SkinPicker picker(settings, dir.path());
  auto *list = picker.findChild<QListWidget *>();
  const auto builtins = QDir(":/themes").entryList({"*.json"});
  if (!list || builtins.size() < 3 || list->count() != builtins.size() ||
      list->currentItem()->data(Qt::UserRole) != "builtin/classic.json")
    qFatal("Missing or invalid built-in skin");

  BarView view;
  view.mode = "idle";
  const auto classic = picker.current().layout(view);
  if (classic.size != QSize(99, 44) || !classic.polish.contains(62, 22))
    qFatal("Changed default hit targets");

  QFile source(":/themes/classic.json");
  if (!source.open(QIODevice::ReadOnly))
    qFatal("Missing classic template");
  auto skin = QJsonDocument::fromJson(source.readAll()).object();
  skin["name"] = "本地测试";
  skin["idle"] = "polish mic";
  skin["recording"] = "cancel wave timer mic";
  const auto path = dir.filePath("classic.json");
  auto save = [&] {
    QFile file(path);
    const auto data = QJsonDocument(skin).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
      qFatal("Cannot write synthetic skin");
    file.close();
    picker.reload();
  };
  save();
  if (list->count() != builtins.size() + 1)
    qFatal("New skin not discovered");
  list->itemClicked(list->item(builtins.size()));
  settings.sync();
  QSettings restored(ini, QSettings::IniFormat);
  SkinPicker restarted(restored, dir.path());
  view.notice = "已纠错";
  auto idle = restarted.current().layout(view);
  if (restored.value("position").toPoint() != QPoint(7, 9) ||
      !idle.polish.contains(15, 22) ||
      idle.notice.left() != idle.mic.right() + 1)
    qFatal("Selection, position or notice geometry not preserved");
  view.mode = "recording";
  if (!picker.current().layout(view).cancel.contains(18, 22))
    qFatal("Cancel target did not move with the skin");
  skin["height"] = 50;
  save();
  if (picker.current().height != 50)
    qFatal("Reload ignored the selected skin");
  skin["busy"] = "mic label";
  save();
  if (picker.current().height != 44 || list->count() != builtins.size())
    qFatal("A missing cancel control must trigger fallback");
  qInfo("PASS: skin previews, layout, selection, reload and safe fallback");
}
