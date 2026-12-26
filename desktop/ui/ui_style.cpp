#include "ui_style.h"
#include <QApplication>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QPalette>
#ifdef Q_OS_WIN
#include <QEvent>
#include <QWidget>
#include <dwmapi.h>
#include <windows.h>
#endif
namespace vt {
namespace {
QStringList platformFontCandidates() {
#ifdef Q_OS_WIN
  return {QStringLiteral("Microsoft YaHei UI"),
          QStringLiteral("Microsoft YaHei"), QStringLiteral("Segoe UI")};
#else
  return {QStringLiteral("Noto Sans CJK SC"),
          QStringLiteral("Source Han Sans SC"),
          QStringLiteral("Source Han Sans CN"),
          QStringLiteral("思源黑体"),
          QStringLiteral("Noto Sans SC"),
          QStringLiteral("WenQuanYi Micro Hei")};
#endif
}

constexpr const char *kPerClassFontOverrides[] = {
    "QAbstractItemView", "QMenu", "QMenuBar", "QMessageBox", "QStatusBar"};

#ifdef Q_OS_WIN
class PopupPolishFilter final : public QObject {
public:
  explicit PopupPolishFilter(QObject *parent = nullptr) : QObject(parent) {}

protected:
  bool eventFilter(QObject *obj, QEvent *event) override {
    if (event->type() == QEvent::Show) {
      if (auto *widget = qobject_cast<QWidget *>(obj);
          widget &&
          (widget->windowFlags() & Qt::WindowType_Mask) == Qt::Popup &&
          !widget->testAttribute(Qt::WA_TranslucentBackground)) {
        if (const auto hwnd = reinterpret_cast<HWND>(widget->winId())) {
          const DWORD pref = 2 /* DWMWCP_ROUND */;
          DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */,
                                &pref, sizeof(pref));
        }
      }
    }
    return false;
  }
};
#endif

QString uiFontFamily() {
  static QString cached;
  if (!cached.isEmpty())
    return cached;
  const QStringList candidates = platformFontCandidates();
  if (!QGuiApplication::instance())
    return candidates.first();
  const QStringList families = QFontDatabase::families();
  for (const QString &candidate : candidates) {
    for (const QString &family : families) {
      if (family.compare(candidate, Qt::CaseInsensitive) == 0) {
        cached = family;
        return cached;
      }
    }
  }
  cached = candidates.first();
  return cached;
}
} // namespace

void configureHighDpi() {
  QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
      Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
}

QFont uiFont(double pointSize, QFont::Weight weight) {
  QFont font(uiFontFamily());
  font.setPointSizeF(pointSize);
  font.setWeight(weight);
  // Disable GDI integer-pixel hinting so fractional DPI scaling (125%/150%)
  // renders CJK horizontal strokes cleanly via DirectWrite/FreeType AA.
  font.setHintingPreference(QFont::PreferNoHinting);
  font.setStyleStrategy(QFont::PreferAntialias);
  return font;
}

void applyAppFont(QApplication &app) {
  const QFont font = uiFont(10.0);
  app.setFont(font);
  for (const char *cls : kPerClassFontOverrides)
    app.setFont(font, cls);
#ifdef Q_OS_WIN
  if (!app.property("_vt_popup_filter_installed").toBool()) {
    app.installEventFilter(new PopupPolishFilter(&app));
    app.setProperty("_vt_popup_filter_installed", true);
  }
#endif
}

void applyWindowsTitlebar(QWidget *widget, bool dark) {
#ifdef Q_OS_WIN
  if (!widget)
    return;
  const auto hwnd = reinterpret_cast<HWND>(widget->winId());
  if (!hwnd)
    return;
  const BOOL useDark = dark ? TRUE : FALSE;
  DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &useDark,
                        sizeof(useDark));
  const COLORREF caption = dark ? RGB(0x11, 0x13, 0x18) : RGB(0xff, 0xff, 0xff);
  DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption,
                        sizeof(caption));
#else
  Q_UNUSED(widget);
  Q_UNUSED(dark);
#endif
}

bool resolveDarkTheme(const QString &mode) {
  if (mode == "dark")
    return true;
  if (mode == "light")
    return false;
  return QApplication::palette().color(QPalette::Window).lightness() < 128;
}

QString quickMenuStyleSheet(const QString &mode) {
  const bool dark = resolveDarkTheme(mode);
  const QString bg = dark ? "#161920" : "#ffffff";
  const QString border = dark ? "#2a303d" : "#e2e6ec";
  const QString divider = dark ? "#232834" : "#eef0f4";
  const QString text = dark ? "#f4f4f5" : "#18181b";
  const QString muted = dark ? "#9ca3af" : "#64748b";
  const QString hover = dark ? "#212734" : "#f3f5f8";
  const QString accent = dark ? "#3b82f6" : "#2563eb";
  const QString accentSoft = dark ? "#172554" : "#eff6ff";
  const QString readyBg = dark ? "#052e16" : "#ecfdf5";
  const QString readyText = dark ? "#4ade80" : "#047857";
  const QString offBg = dark ? "#242936" : "#f1f5f9";

  return QStringLiteral(
             "QFrame#quickCard{background:%1;border:1px solid "
             "%2;border-radius:12px;}"
             "QLabel{color:%4;background:transparent;font-size:12.5px;}"
             "QLabel#menuTitle{font-size:13px;font-weight:600;}"
             "QLabel[muted=\"true\"]{color:%5;font-size:11.5px;}"
             "QLabel[section=\"true\"]{color:%5;font-size:11px;font-weight:600;"
             "padding:2px 6px;}"
             "QLabel[pill=\"on\"]{background:%9;color:%10;border-radius:8px;"
             "padding:1px 7px;font-size:11px;font-weight:600;}"
             "QLabel[pill=\"off\"]{background:%11;color:%5;border-radius:8px;"
             "padding:1px 7px;font-size:11px;}"
             "QFrame#divider{background:%3;max-height:1px;min-height:1px;"
             "border:0;}"
             "QPushButton[menuRow=\"true\"]{background:transparent;color:%4;"
             "border:0;border-radius:8px;padding:6px "
             "8px;text-align:left;font-size:12.5px;}"
             "QPushButton[menuRow=\"true\"]:hover{background:%6;}"
             "QPushButton[menuRow=\"true\"][active=\"true\"]{background:%8;"
             "color:%7;font-weight:600;}"
             "QPushButton#closeBtn{background:transparent;color:%5;border:0;"
             "border-radius:6px;padding:2px 6px;font-size:13px;}"
             "QPushButton#closeBtn:hover{background:%6;color:%4;}"
             "QPushButton#openSettingsBtn{background:%7;color:#ffffff;border:0;"
             "border-radius:8px;padding:7px "
             "12px;font-size:12.5px;font-weight:600;}"
             "QPushButton#openSettingsBtn:hover{background:%12;}")
      .arg(bg, border, divider, text, muted, hover, accent, accentSoft, readyBg)
      .arg(readyText, offBg, dark ? "#60a5fa" : "#1d4ed8");
}

} // namespace vt
