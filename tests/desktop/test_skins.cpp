#include "config/voice_config.h"
#include "linux/bar/bar_position.h"
#include "test_env.h"
#include "ui/quick_menu_panel.h"
#include "ui/skin_picker.h"
#include "ui/skin_store.h"
#include <QJsonDocument>
#include <QPushButton>
int main(int argc, char **argv) {
  TestEnv env(argc, argv);
  auto &settings = env.settings;
  auto &app = env.app;
  auto &dir = env.dir;
  const auto ini = dir.filePath("settings.ini");
  settings.setValue("position", QPoint(7, 9));
  const auto themes = dir.filePath("themes");
  if (!QDir().mkpath(themes))
    qFatal("Cannot create isolated theme directory");
  SkinStore store(settings, dir.path());
  SkinPicker picker(themes);
  VoiceConfig config(dir.path());
  picker.reload(config.skin(settings));
  QObject::connect(&picker, &SkinPicker::skinSelected, &store,
                   [&](const QString &id) {
                     QString error;
                     if (!config.setUi(settings, "skin", id, error))
                       qFatal("Skin selection could not be persisted");
                     store.reload();
                   });
  auto *list = picker.findChild<QListWidget *>();
  const auto builtins = QDir(":/themes").entryList({"*.json"});
  if (!list || builtins.size() < 3 || list->count() != builtins.size() ||
      list->currentItem()->data(Qt::UserRole) != "builtin/classic.json")
    qFatal("Missing or invalid built-in skin");

  BarView view;
  view.mode = "idle";
  view.profileLabel = QStringLiteral("火山方舟");
  const auto classic = store.current().layout(view);
  if (classic.size.height() != 30 || !classic.polish.contains(48, 15) ||
      classic.profile.isEmpty() || classic.settings.isEmpty() ||
      classic.profile.left() != classic.polish.right() + 1 ||
      classic.settings.left() != classic.profile.right() + 1 ||
      classic.size.width() != classic.settings.right() + 1)
    qFatal("Incorrect compact layout or foreground controls");
  const auto mist = Skin::load(":/themes/mist.json").value();
  const auto mistIdle = mist.layout(view);
  if (mistIdle.size.height() != 30 || mistIdle.profile.isEmpty() ||
      mistIdle.settings.isEmpty() || mistIdle.grip.isEmpty())
    qFatal("Unexpected mist idle footprint");
  const auto jade = Skin::load(":/themes/jade.json").value();
  const auto jadeIdle = jade.layout(view);
  if (jadeIdle.size.height() != 28 || jadeIdle.settings.left() != 0 ||
      jadeIdle.profile.left() != jadeIdle.settings.right() + 1)
    qFatal("Unexpected jade idle footprint");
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
  const auto path = themes + "/classic.json";
  auto save = [&] {
    QFile file(path);
    const auto data = QJsonDocument(skin).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
      qFatal("Cannot write synthetic skin");
    file.close();
    picker.refresh();
    store.reload();
  };
  save();
  if (list->count() != builtins.size() + 1)
    qFatal("New skin not discovered");
  list->itemClicked(list->item(builtins.size()));
  settings.sync();
  QSettings restored(ini, QSettings::IniFormat);
  SkinStore restarted(restored, dir.path());
  view.notice = "已纠错";
  auto idle = restarted.current().layout(view);
  if (idle.mic.width() != 40 || idle.polish.width() != 37 ||
      restored.value("position").toPoint() != QPoint(7, 9) ||
      !idle.polish.contains(15, 22) ||
      idle.notice.left() != idle.mic.right() + 1)
    qFatal("Selection, position or notice geometry not preserved");
  view.mode = "recording";
  if (!store.current().layout(view).cancel.contains(18, 22))
    qFatal("Cancel target did not move with the skin");
  skin["height"] = 50;
  save();
  if (store.current().height != 50)
    qFatal("Reload ignored the selected skin");
  skin["busy"] = "mic label";
  save();
  if (store.current().height != classic.size.height() ||
      list->count() != builtins.size())
    qFatal("A missing cancel control must trigger fallback");

  QWidget host;
  vt::QuickMenuPanel card(
      host, {true, true, false, {{"a", "name", "m", true, true}}, "test"});
  if (card.isWindow())
    qFatal("Menu must be a child");
  for (auto *button : card.findChildren<QPushButton *>())
    if (button->focusPolicy() != Qt::NoFocus)
      qFatal("Focusable quick menu button");
  for (auto *label : card.findChildren<QLabel *>())
    if (!label->testAttribute(Qt::WA_TransparentForMouseEvents))
      qFatal("Menu label consumes clicks");
  qInfo("PASS: skins, placement and menu");
}
