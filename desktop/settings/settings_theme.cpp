#include "settings_theme.h"
#include "ui/ui_style.h"
#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
QIcon makeNavIcon(int index, const QColor &color) {
  QPixmap pm(36, 36);
  pm.setDevicePixelRatio(2.0);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  QPen pen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);
  switch (index) {
  case 0: // Sliders (General)
    p.drawLine(3, 5, 15, 5);
    p.drawLine(3, 9, 15, 9);
    p.drawLine(3, 13, 15, 13);
    p.setBrush(color);
    p.drawEllipse(QPointF(6.5, 5), 1.6, 1.6);
    p.drawEllipse(QPointF(12.0, 9), 1.6, 1.6);
    p.drawEllipse(QPointF(8.0, 13), 1.6, 1.6);
    break;
  case 1: // Microphone (ASR)
    p.drawRoundedRect(QRectF(6.5, 2.5, 5.0, 7.5), 2.5, 2.5);
    p.drawArc(QRectF(4.2, 5.5, 9.6, 7.2), 180 * 16, 180 * 16);
    p.drawLine(QPointF(9, 12.7), QPointF(9, 15.5));
    p.drawLine(QPointF(6.5, 15.5), QPointF(11.5, 15.5));
    break;
  case 2: // Sparkles (AI Polish)
    p.drawLine(QPointF(8, 2.5), QPointF(8, 13.5));
    p.drawLine(QPointF(2.5, 8), QPointF(13.5, 8));
    p.drawLine(QPointF(13.5, 2.5), QPointF(13.5, 6.5));
    p.drawLine(QPointF(11.5, 4.5), QPointF(15.5, 4.5));
    break;
  case 3: // Book (WordBook)
    p.drawRoundedRect(QRectF(3.5, 2.5, 11.0, 13.0), 1.8, 1.8);
    p.drawLine(QPointF(6.5, 2.5), QPointF(6.5, 15.5));
    p.drawLine(QPointF(8.5, 6.5), QPointF(12.2, 6.5));
    p.drawLine(QPointF(8.5, 9.5), QPointF(12.2, 9.5));
    break;
  case 4: // Compare (Diff)
    p.drawRoundedRect(QRectF(2.5, 3.0, 13.0, 12.0), 2.0, 2.0);
    p.drawLine(QPointF(9.0, 3.0), QPointF(9.0, 15.0));
    p.drawLine(QPointF(4.8, 7.0), QPointF(7.2, 7.0));
    p.drawLine(QPointF(10.8, 7.0), QPointF(13.2, 7.0));
    p.drawLine(QPointF(10.8, 10.5), QPointF(13.2, 10.5));
    break;
  case 5: // Palette / Appearance
    p.drawRoundedRect(QRectF(2.5, 4.5, 13.0, 9.0), 4.5, 4.5);
    p.setBrush(color);
    p.drawEllipse(QPointF(6.5, 9.0), 1.5, 1.5);
    p.drawEllipse(QPointF(11.5, 9.0), 1.5, 1.5);
    break;
  case 6: {
    QPainterPath cloud;
    cloud.moveTo(5, 14);
    cloud.cubicTo(0, 14, 0, 7, 4.5, 7);
    cloud.cubicTo(6, 1, 13, 2, 13.5, 8);
    cloud.cubicTo(18, 8, 17, 14, 13.5, 14);
    cloud.closeSubpath();
    p.drawPath(cloud);
    break;
  }
  }
  p.end();
  return QIcon(pm);
}

QPixmap makeBrandBadge(qreal dpr) {
  QPixmap pm(QSize(32, 32) * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor("#2563eb"));
  p.drawRoundedRect(QRectF(0, 0, 32, 32), 9, 9);
  p.setBrush(Qt::white);
  p.drawRoundedRect(QRectF(13, 7, 6, 11), 3, 3);
  p.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap));
  p.setBrush(Qt::NoBrush);
  p.drawArc(QRectF(10, 8, 12, 13), 180 * 16, 180 * 16);
  p.drawLine(QPointF(16, 21), QPointF(16, 24.5));
  p.end();
  return pm;
}

QWidget *wrapScrollPage(QWidget *content) {
  auto *scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setWidget(content);
  return scroll;
}
QFrame *makeCard(const QString &title, const QString &subtitle) {
  auto *card = new QFrame;
  card->setObjectName("sectionCard");
  auto *layout = new QVBoxLayout(card);
  layout->setContentsMargins(20, 16, 20, 18);
  layout->setSpacing(12);
  if (!title.isEmpty()) {
    auto *head = new QVBoxLayout;
    head->setSpacing(2);
    auto *t = new QLabel(title);
    t->setProperty("cardTitle", true);
    head->addWidget(t);
    if (!subtitle.isEmpty()) {
      auto *s = new QLabel(subtitle);
      s->setProperty("mutedText", true);
      s->setWordWrap(true);
      head->addWidget(s);
    }
    layout->addLayout(head);
  }
  return card;
}

QWidget *makeSecretInput(QLineEdit *&edit, const QString &placeholder,
                         QPushButton **toggleButton) {
  auto *wrap = new QWidget;
  auto *row = new QHBoxLayout(wrap);
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(6);
  edit = new QLineEdit;
  edit->setEchoMode(QLineEdit::Password);
  edit->setPlaceholderText(placeholder);
  auto *toggle = new QPushButton("显示");
  if (toggleButton)
    *toggleButton = toggle;
  toggle->setObjectName("ghostBtn");
  toggle->setFixedWidth(56);
  toggle->setCursor(Qt::PointingHandCursor);
  QObject::connect(toggle, &QPushButton::clicked, wrap, [edit, toggle] {
    const bool hidden = edit->echoMode() == QLineEdit::Password;
    edit->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
    toggle->setText(hidden ? "隐藏" : "显示");
  });
  row->addWidget(edit, 1);
  row->addWidget(toggle);
  return wrap;
}

void applyTheme(QWidget *dialog, QListWidget *navList, const QString &mode) {
  const bool dark = vt::resolveDarkTheme(mode);
  const QString bg = dark ? "#111318" : "#ffffff";
  const QString sidebar = dark ? "#161920" : "#f8f9fb";
  const QString card = dark ? "#181c24" : "#ffffff";
  const QString input = dark ? "#1e232e" : "#f4f5f7";
  const QString border = dark ? "#272c38" : "#e4e4e7";
  const QString hairline = dark ? "#202530" : "#eceef2";
  const QString text = dark ? "#f4f4f5" : "#18181b";
  const QString muted = dark ? "#9ca3af" : "#64748b";
  const QString accent = dark ? "#3b82f6" : "#2563eb";
  const QString accentHover = dark ? "#60a5fa" : "#1d4ed8";
  const QString accentSoft = dark ? "#172554" : "#eff6ff";
  const QString accentBorder = dark ? "#1d4ed8" : "#bfdbfe";
  const QString hoverBg = dark ? "#202634" : "#eef1f6";
  const QString readyBg = dark ? "#052e16" : "#ecfdf5";
  const QString readyBorder = dark ? "#166534" : "#a7f3d0";
  const QString readyText = dark ? "#4ade80" : "#047857";
  const QString planBg = dark ? "#451a03" : "#fffbeb";
  const QString planBorder = dark ? "#92400e" : "#fde68a";
  const QString planText = dark ? "#fbbf24" : "#b45309";
  const QString errText = dark ? "#fca5a5" : "#b91c1c";

  dialog->setStyleSheet(
      QStringLiteral(
          "QDialog{background:%1;color:%7;font-size:13px;}"
          "QWidget#workspace,QScrollArea,QScrollArea > QWidget > "
          "QWidget{background:%1;}"
          "QFrame#sidebar{background:%2;border-right:1px solid %6;}"
          "QFrame#pageHeader{background:%1;border-bottom:1px solid %6;}"
          "QFrame#footerBar{background:%2;border-top:1px solid %6;}"
          "QFrame#sectionCard{background:%3;border:1px solid "
          "%5;border-radius:10px;}"
          "QLabel{color:%7;background:transparent;}"
          "QLabel#brandName{font-size:15px;font-weight:600;}"
          "QLabel#brandStatus{font-size:11.5px;color:%8;}"
          "QLabel#brandStatus[statusOnline=\"true\"]{color:%16;}"
          "QLabel#pageTitle{font-size:18px;font-weight:600;}"
          "QLabel[cardTitle=\"true\"]{font-size:14px;font-weight:600;}"
          "QLabel[sectionMini=\"true\"]{font-size:12px;font-weight:600;color:%"
          "8;margin-top:4px;}"
          "QLabel[mutedText=\"true\"]{color:%8;font-size:12px;}"
          "QLabel[badgeKind=\"ready\"]{background:%14;border:1px solid "
          "%15;color:%16;border-radius:9px;padding:2px "
          "8px;font-size:11px;font-weight:600;}"
          "QLabel[badgeKind=\"planned\"]{background:%17;border:1px solid "
          "%18;color:%19;border-radius:9px;padding:2px "
          "8px;font-size:11px;font-weight:600;}"
          "QLabel[badgeKind=\"configured\"]{background:%11;border:1px solid "
          "%12;color:%9;border-radius:9px;padding:2px "
          "8px;font-size:11px;font-weight:600;}"
          "QLabel[badgeKind=\"empty\"]{background:%4;border:1px solid "
          "%5;color:%8;border-radius:9px;padding:2px "
          "8px;font-size:11px;font-weight:500;}"
          "QFrame#plannedBanner{background:%17;border:1px solid "
          "%18;border-radius:8px;}"
          "QFrame#plannedBanner QLabel{color:%19;font-size:12.5px;}"
          "QLabel#feedbackLabel{font-size:12.5px;color:%8;}"
          "QLabel#feedbackLabel[kind=\"error\"]{color:%20;font-weight:500;}"
          "QLabel#feedbackLabel[kind=\"ok\"]{color:%16;font-weight:500;}"
          "QListWidget#navList{background:transparent;outline:none;}"
          "QListWidget#navList::item{padding:6px "
          "10px;border-radius:8px;color:%7;}"
          "QListWidget#navList::item:hover{background:%13;}"
          "QListWidget#navList::item:selected{background:%11;color:%9;font-"
          "weight:600;}"
          "QListWidget#profileList{background:%4;border:1px solid "
          "%5;border-radius:8px;padding:4px;outline:none;}"
          "QListWidget#profileList::item{border:1px solid "
          "transparent;border-radius:7px;}"
          "QListWidget#profileList::item:hover{background:%13;}"
          "QListWidget#profileList::item:selected{background:%11;border:1px "
          "solid %12;}"
          "QListWidget#skinList{background:%4;border:1px solid "
          "%5;border-radius:8px;padding:6px;outline:none;}"
          "QListWidget#skinList::item{padding:6px 8px;border:1px solid "
          "transparent;border-radius:8px;color:%7;}"
          "QListWidget#skinList::item:hover{background:%13;}"
          "QListWidget#skinList::item:selected{background:%11;border:1px solid "
          "%12;color:%9;font-weight:600;}"
          "QLineEdit,QPlainTextEdit,QComboBox,QSpinBox{background:%4;color:%7;"
          "border:1px solid %5;border-radius:7px;padding:6px "
          "10px;min-height:20px;selection-background-color:%9;selection-color:#"
          "ffffff;}"
          "QLineEdit:focus,QPlainTextEdit:focus,QComboBox:focus,QSpinBox:focus{"
          "background:%3;border:1px solid %9;}"
          "QComboBox::drop-down{border:0;width:24px;}"
          "QComboBox QAbstractItemView{background:%3;color:%7;border:1px solid "
          "%5;selection-background-color:%11;selection-color:%9;outline:none;}"
          "QCheckBox{spacing:8px;color:%7;}"
          "QCheckBox::indicator{width:15px;height:15px;border-radius:4px;"
          "border:1.5px solid %5;background:%4;}"
          "QCheckBox::indicator:hover{border-color:%9;}"
          "QCheckBox::indicator:checked{width:9px;height:9px;border-radius:4px;"
          "border:4.5px solid %9;background:#ffffff;}"
          "QPushButton{border-radius:7px;padding:6px 14px;font-weight:500;}"
          "QPushButton#primaryBtn{background:%9;color:#ffffff;border:1px solid "
          "%9;min-width:96px;padding:7px 16px;}"
          "QPushButton#primaryBtn:hover{background:%10;border-color:%10;}"
          "QPushButton[accentOutline=\"true\"]{background:%11;color:%9;border:"
          "1px solid %12;padding:5px 12px;font-weight:600;}"
          "QPushButton[accentOutline=\"true\"]:hover{background:%9;color:#"
          "ffffff;border-color:%9;}"
          "QPushButton#secondaryBtn,QPushButton[secondaryBtn=\"true\"]{"
          "background:%3;color:%7;border:1px solid %5;padding:7px 14px;}"
          "QPushButton#secondaryBtn:hover,"
          "QPushButton[secondaryBtn=\"true\"]:hover{background:%13;}"
          "QPushButton#ghostBtn{background:transparent;color:%8;border:1px "
          "solid %5;padding:5px 10px;}"
          "QPushButton#ghostBtn:hover{background:%13;color:%7;}"
          "QPushButton[chipBtn=\"true\"]{background:%4;color:%7;border:1px "
          "solid %5;border-radius:6px;padding:3px 9px;font-size:12px;}"
          "QPushButton[chipBtn=\"true\"]:hover{background:%11;border-color:%12;"
          "color:%9;}"
          "QPushButton[asrCard=\"true\"]{background:%3;border:1px solid "
          "%5;border-radius:10px;text-align:left;padding:0;}"
          "QPushButton[asrCard=\"true\"]:hover{background:%13;border-color:%12;"
          "}"
          "QPushButton[asrCard=\"true\"]:checked{background:%11;border:1.5px "
          "solid %9;}"
          "QFrame#themeSegment{background:%4;border:1px solid "
          "%5;border-radius:8px;}"
          "QPushButton[segBtn=\"true\"]{background:transparent;color:%8;border:"
          "0;border-radius:6px;padding:4px 8px;font-size:12px;}"
          "QPushButton[segBtn=\"true\"]:checked{background:%3;color:%7;font-"
          "weight:600;border:1px solid %5;}"
          "QTableWidget{background:%3;alternate-background-color:%4;color:%7;"
          "border:1px solid "
          "%5;border-radius:8px;outline:none;selection-background-color:%11;"
          "selection-color:%9;}"
          "QHeaderView::section{background:%2;color:%8;border:0;border-bottom:"
          "1px solid %5;padding:7px 10px;font-weight:600;font-size:12px;}"
          "QScrollBar:vertical{background:transparent;width:8px;margin:2px;}"
          "QScrollBar::handle:vertical{background:%5;border-radius:4px;min-"
          "height:28px;}"
          "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:"
          "0;}")
          .arg(bg, sidebar, card, input, border, hairline, text, muted, accent)
          .arg(accentHover, accentSoft, accentBorder, hoverBg, readyBg,
               readyBorder, readyText, planBg, planBorder)
          .arg(planText, errText));

  // Re-apply PreferNoHinting after setStyleSheet (Windows Qt6 resets class
  // font tables on stylesheet changes).
  dialog->setFont(vt::uiFont(10.0));
  vt::applyAppFont(*qApp);
  vt::applyWindowsTitlebar(dialog, dark);

  const QColor iconColor(dark ? "#cbd5e1" : "#475569");
  for (int i = 0; i < navList->count(); ++i)
    navList->item(i)->setIcon(makeNavIcon(i, iconColor));
}
