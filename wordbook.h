#pragma once

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <optional>

// Paint a range without making the transcript a primary clipboard selection.
class Transcript : public QPlainTextEdit {
  int anchor = 0;

  void mousePressEvent(QMouseEvent *e) override {
    if (e->button() != Qt::LeftButton)
      return;
    anchor = cursorForPosition(e->pos()).position();
    setExtraSelections({});
  }
  void mouseMoveEvent(QMouseEvent *e) override {
    if (!(e->buttons() & Qt::LeftButton))
      return;
    QTextEdit::ExtraSelection range;
    range.cursor = cursorForPosition(e->pos());
    range.cursor.setPosition(anchor, QTextCursor::KeepAnchor);
    range.format.setBackground(palette().highlight());
    range.format.setForeground(palette().highlightedText());
    setExtraSelections({range});
  }

public:
  QString picked() const {
    return extraSelections().value(0).cursor.selectedText().trimmed();
  }
};

class WordBook : public QDialog {
  QCheckBox enabled{"启用本地纠错"};
  QTableWidget table{0, 2};
  QLabel feedback;
  QString path;
  std::optional<QByteArray> readBook() const {
    QFile file(path);
    const QFileInfo info(file);
    if (info.isSymLink())
      return std::nullopt;
    if (!info.exists())
      return QByteArray{};
    if (!info.isFile() || !file.open(QIODevice::ReadOnly))
      return std::nullopt;
    const auto data = file.readAll();
    if (data.isEmpty() || file.error() != QFile::NoError)
      return std::nullopt;
    return data;
  }
  const std::optional<QByteArray> loaded = readBook();

  void addRow(const QString &wrong, const QString &right) {
    int row = table.rowCount();
    table.insertRow(row);
    table.setItem(row, 0, new QTableWidgetItem(wrong));
    table.setItem(row, 1, new QTableWidgetItem(right));
  }

  void save() {
    QJsonObject words;
    QSet<QString> seen;
    static const QRegularExpression term(
        R"(\A(?=.*\p{L})[\p{L}\p{N} _+.#-]{1,64}\z)");
    for (int row = 0; row < table.rowCount(); ++row) {
      const auto wrong = table.item(row, 0)->text().trimmed();
      const auto right = table.item(row, 1)->text().trimmed();
      if (!term.match(wrong).hasMatch() || !term.match(right).hasMatch()) {
        table.selectRow(row);
        feedback.setText(
            "请填写词语（含文字，最多 64 字），可用空格和 _ + . # -");
        return;
      }
      if (wrong == right || seen.contains(wrong.toLower())) {
        table.selectRow(row);
        feedback.setText("错词不能重复，也不能与正确写法相同。");
        return;
      }
      words.insert(wrong, right);
      seen.insert(wrong.toLower());
    }
    if (!loaded || readBook() != loaded) {
      feedback.setText("错词本已在外部更改或无法读取，请重新打开。");
      return;
    }
    QSaveFile file(path);
    const auto data =
        QJsonDocument(
            QJsonObject{{"enabled", enabled.isChecked()}, {"words", words}})
            .toJson();
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
        file.write(data) != data.size() || !file.commit()) {
      feedback.setText("无法保存错词本，请检查目录和文件权限。");
      return;
    }
    accept();
  }

  void startRow(const QString &wrong) {
    int row = 0;
    while (row < table.rowCount() &&
           table.item(row, 0)->text().compare(wrong, Qt::CaseInsensitive))
      ++row;
    if (row == table.rowCount())
      addRow(wrong, {});
    table.setCurrentCell(row, wrong.isEmpty() ? 0 : 1);
    table.editItem(table.currentItem());
  }

public:
  WordBook(const QString &dir, const QString &picked)
      : path(dir + "corrections.json") {
    setWindowTitle("VoiceType · 错词本");
    resize(540, 390);
    auto *layout = new QVBoxLayout(this);
    auto *row = new QHBoxLayout;
    layout->addLayout(row);
    row->addWidget(&enabled, 1);
    enabled.setChecked(true);
    auto *add = new QPushButton("添加词条");
    auto *remove = new QPushButton("删除所选");
    row->addWidget(add);
    row->addWidget(remove);
    table.setHorizontalHeaderLabels({"识别错词", "正确写法"});
    table.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table.verticalHeader()->hide();
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setSelectionMode(QAbstractItemView::SingleSelection);
    table.setAlternatingRowColors(true);
    layout->addWidget(&table);
    feedback.setWordWrap(true);
    feedback.setText(
        "双击可修改，保存后下次听写生效。AI "
        "润色会将识别原文和热词发给方舟文本模型。"
        "启用本地纠错后，每次润色还会发送全部词对，包括本次未用到的词。");
    layout->addWidget(&feedback);
    auto *buttons = new QDialogButtonBox;
    auto *saveButton = buttons->addButton("保存", QDialogButtonBox::AcceptRole);
    buttons->addButton("取消", QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(saveButton, &QPushButton::clicked, this, &WordBook::save);
    connect(add, &QPushButton::clicked, this, [this] { startRow({}); });
    connect(remove, &QPushButton::clicked, this,
            [this] { table.removeRow(table.currentRow()); });
    if (!loaded || !loaded->isEmpty()) {
      const auto book =
          QJsonDocument::fromJson(loaded.value_or(QByteArray{})).object();
      const auto words = book["words"].toObject();
      if (!book["enabled"].isBool() || !book["words"].isObject() ||
          !std::all_of(words.begin(), words.end(),
                       [](auto v) { return v.isString(); })) {
        feedback.setText("无法读取 corrections.json，不会覆盖原文件。");
        saveButton->setEnabled(false);
        return;
      }
      enabled.setChecked(book["enabled"].toBool());
      for (auto it = words.begin(); it != words.end(); ++it)
        addRow(it.key(), it.value().toString());
    }
    if (!picked.isEmpty())
      startRow(picked);
  }
};
