#include "wordbook_page.h"
#include "settings_theme.h"

#include "config/secure_io.h"
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>
namespace vt {
WordBookPage::WordBookPage(const VoiceConfig &config, const QString &dir)
    : source(config), configDir(dir) {

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 20, 28, 20);
  layout->setSpacing(12);

  auto *card = makeCard();
  auto *cardLayout = qobject_cast<QVBoxLayout *>(card->layout());

  auto *toolbar = new QHBoxLayout;
  toolbar->setSpacing(8);
  wordBookEnabledCheck = new QCheckBox("启用错词本");
  wordBookEnabledCheck->setChecked(true);
  wordSearchEdit = new QLineEdit;
  wordSearchEdit->setPlaceholderText("搜索词条…");
  wordSearchEdit->setMaximumWidth(220);
  auto *addBtn = new QPushButton("添加");
  addBtn->setObjectName("secondaryBtn");
  addBtn->setCursor(Qt::PointingHandCursor);
  auto *delBtn = new QPushButton("删除");
  delBtn->setObjectName("ghostBtn");
  delBtn->setCursor(Qt::PointingHandCursor);
  toolbar->addWidget(wordBookEnabledCheck);
  toolbar->addStretch(1);
  toolbar->addWidget(wordSearchEdit);
  toolbar->addWidget(addBtn);
  toolbar->addWidget(delBtn);
  cardLayout->addLayout(toolbar);

  wordTable = new QTableWidget(0, 2);
  wordTable->setHorizontalHeaderLabels({"错词", "正确写法"});
  wordTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  wordTable->verticalHeader()->hide();
  wordTable->setSelectionBehavior(QAbstractItemView::SelectRows);
  wordTable->setSelectionMode(QAbstractItemView::SingleSelection);
  wordTable->setAlternatingRowColors(true);
  wordTable->setShowGrid(false);
  cardLayout->addWidget(wordTable, 1);
  layout->addWidget(card, 1);

  connect(wordBookEnabledCheck, &QCheckBox::toggled, this,
          [this] { wordBookDirty = true; });
  connect(wordSearchEdit, &QLineEdit::textChanged, this,
          &WordBookPage::filterWordTable);
  connect(wordTable, &QTableWidget::itemChanged, this,
          [this] { wordBookDirty = true; });
  connect(addBtn, &QPushButton::clicked, this, [this] {
    wordSearchEdit->clear();
    addWordRow({}, {});
    const int row = wordTable->rowCount() - 1;
    wordTable->setCurrentCell(row, 0);
    wordTable->editItem(wordTable->item(row, 0));
    wordBookDirty = true;
  });
  connect(delBtn, &QPushButton::clicked, this, [this] {
    const int row = wordTable->currentRow();
    if (row >= 0) {
      wordTable->removeRow(row);
      wordBookDirty = true;
    }
  });
}

void WordBookPage::loadWordBookJson() {
  wordBookReadable = true;
  wordBookDirty = false;
  wordTable->blockSignals(true);
  wordTable->setRowCount(0);
  auto book = source.root.value("corrections").toObject();
  if (!source.unified()) {
    bool exists = false;
    loadedWordBook = readRegularFile(configDir + "corrections.json", exists);
    if (!loadedWordBook) {
      wordBookReadable = false;
      emit feedback("无法读取 corrections.json，为避免覆盖将不会自动改写它",
                    "error");
      wordTable->blockSignals(false);
      return;
    }
    if (!exists) {
      wordTable->blockSignals(false);
      return;
    }
    book = QJsonDocument::fromJson(*loadedWordBook).object();
    if (!validWordBookObject(book)) {
      wordBookReadable = false;
      emit feedback("corrections.json 格式损坏，为避免覆盖将不会自动改写它",
                    "error");
      wordTable->blockSignals(false);
      return;
    }
  }
  wordBookEnabledCheck->setChecked(book.value("enabled").toBool());
  const auto words = book.value("words").toObject();
  for (auto it = words.begin(); it != words.end(); ++it)
    addWordRow(it.key(), it.value().toString());
  wordBookDirty = false;
  wordTable->blockSignals(false);
}

void WordBookPage::addWordRow(const QString &wrong, const QString &right) {
  const int row = wordTable->rowCount();
  wordTable->insertRow(row);
  wordTable->setItem(row, 0, new QTableWidgetItem(wrong));
  wordTable->setItem(row, 1, new QTableWidgetItem(right));
}

void WordBookPage::filterWordTable(const QString &query) {
  const QString q = query.trimmed();
  for (int r = 0; r < wordTable->rowCount(); ++r) {
    const auto w =
        wordTable->item(r, 0) ? wordTable->item(r, 0)->text() : QString();
    const auto right =
        wordTable->item(r, 1) ? wordTable->item(r, 1)->text() : QString();
    const bool hide = !q.isEmpty() && !w.contains(q, Qt::CaseInsensitive) &&
                      !right.contains(q, Qt::CaseInsensitive);
    wordTable->setRowHidden(r, hide);
  }
}

bool WordBookPage::saveWordBookJson(QString &error, QJsonObject *config) {
  if (!wordBookDirty && !config)
    return true;
  if (!wordBookReadable) {
    emit invalidInput();
    error = "现有 corrections.json 无法读取或格式损坏，请先修复后再保存";
    return false;
  }
  QJsonObject words;
  QSet<QString> seen;
  for (int row = 0; row < wordTable->rowCount(); ++row) {
    const auto wrong = wordTable->item(row, 0)
                           ? wordTable->item(row, 0)->text().trimmed()
                           : QString();
    const auto right = wordTable->item(row, 1)
                           ? wordTable->item(row, 1)->text().trimmed()
                           : QString();
    if (!validWordBookTerm(wrong) || !validWordBookTerm(right)) {
      emit invalidInput();
      wordTable->selectRow(row);
      error = "错词本第 " + QString::number(row + 1) +
              " 行格式不合法（需含文字，最多 64 字，可用空格与 _ + . # -）";
      return false;
    }
    if (wrong == right || seen.contains(wrong.toLower())) {
      emit invalidInput();
      wordTable->selectRow(row);
      error = "错词本存在重复错词，或错词与正确写法完全相同";
      return false;
    }
    words.insert(wrong, right);
    seen.insert(wrong.toLower());
  }
  const QJsonObject book{{"enabled", wordBookEnabledCheck->isChecked()},
                         {"words", words}};
  bool exists = false;
  if (!source.unified() &&
      (!loadedWordBook || readRegularFile(configDir + "corrections.json",
                                          exists) != loadedWordBook)) {
    emit invalidInput();
    error = "错词本已在外部修改，请重新打开设置后再保存";
    return false;
  }
  if (config) {
    (*config)["corrections"] = book;
    return true;
  }
  const auto bytes = QJsonDocument(book).toJson();
  if (!writeOwnerOnlyFile(configDir + "corrections.json", bytes, error))
    return false;
  loadedWordBook = bytes;
  wordBookDirty = false;
  return true;
}

QMap<QString, QString> WordBookPage::activeHints() const {
  QMap<QString, QString> hints;
  if (!wordBookReadable || !wordBookEnabledCheck->isChecked())
    return hints;
  QSet<QString> seen;
  for (int row = 0; row < wordTable->rowCount(); ++row) {
    const auto wrong = wordTable->item(row, 0)
                           ? wordTable->item(row, 0)->text().trimmed()
                           : QString();
    const auto right = wordTable->item(row, 1)
                           ? wordTable->item(row, 1)->text().trimmed()
                           : QString();
    if (!validWordBookTerm(wrong) || !validWordBookTerm(right) ||
        wrong == right || seen.contains(wrong.toLower()))
      continue;
    seen.insert(wrong.toLower());
    hints.insert(wrong, right);
  }
  return hints;
}

void WordBookPage::pick(const QString &pickedWrongWord) {
  wordSearchEdit->clear();
  int row = 0;
  while (row < wordTable->rowCount() &&
         wordTable->item(row, 0)->text().compare(pickedWrongWord,
                                                 Qt::CaseInsensitive) != 0)
    ++row;
  if (row == wordTable->rowCount()) {
    addWordRow(pickedWrongWord, {});
    wordBookDirty = true;
  }
  wordTable->setCurrentCell(row, 1);
  wordTable->editItem(wordTable->item(row, 1));
}

} // namespace vt
