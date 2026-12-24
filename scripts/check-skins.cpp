#include "../barposition.h"
#include "../skinpicker.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

int main(int argc, char **argv) {
  QTemporaryDir dir;
  if (!dir.isValid())
    qFatal("Cannot create isolated skin directory");
  QFile outputs(dir.filePath("screens.conf"));
  if (!outputs.open(QIODevice::WriteOnly))
    qFatal("Cannot configure Qt offscreen outputs");
  outputs.write(R"({"screens":[{"name":"left","width":1920,"height":1080},
    {"name":"right","x":1920,"width":1920,"height":1080}]})");
  outputs.close();
  qunsetenv("QT_SCALE_FACTOR");
  qunsetenv("QT_SCREEN_SCALE_FACTORS");
  qputenv("QT_QPA_PLATFORM",
          "offscreen:configfile=" + outputs.fileName().toUtf8());
  QApplication app(argc, argv);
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
  if (classic.size != QSize(76, 30) || !classic.polish.contains(48, 15))
    qFatal("Incorrect compact layout or polish target");
  const auto mist = Skin::load(":/themes/mist.json").value();
  if (mist.layout(view).size != QSize(79, 30))
    qFatal("Unexpected idle footprint");
  view.mode = "recording";
  const auto live = mist.layout(view);
  if (live.size != QSize(156, 30) || !live.cancel.contains(142, 15))
    qFatal("Incorrect recording layout or cancel target");
  view.mode = "idle";

  const BarPosition start{app.primaryScreen(), {1690, 310}};
  const QPoint press(15, 22);
  const auto right = start.dragged({860, 22}, press);
  if (right.screen->name() != "right" ||
      right.bounded(classic.size) != QPoint(615, 310))
    qFatal("Pointer crossing the seam was clamped to the first output");
  const auto back = right.dragged({-933, 90}, press);
  if (back.screen != start.screen ||
      back.bounded(classic.size) != QPoint(1587, 378))
    qFatal("Dragging back lost the screen origin or grab offset");
  if (start.dragged({229, 22}, press).bounded(classic.size).x() !=
          start.screen->size().width() - classic.size.width() ||
      start.dragged({230, 22}, press).bounded(classic.size).x() != 0)
    qFatal("Switch outputs at the pointer, not the edge of the bar");

  QFile source(":/themes/classic.json");
  if (!source.open(QIODevice::ReadOnly))
    qFatal("Missing classic template");
  auto skin = QJsonDocument::fromJson(source.readAll()).object();
  skin["height"] = 44;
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
  if (idle.mic.width() != 40 || idle.polish.width() != 37 ||
      restored.value("position").toPoint() != QPoint(7, 9) ||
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
  if (picker.current().height != classic.size.height() ||
      list->count() != builtins.size())
    qFatal("A missing cancel control must trigger fallback");
  qInfo(
      "PASS: dual-screen drag geometry, skin previews, layout, selection, "
      "reload and safe fallback");
}
