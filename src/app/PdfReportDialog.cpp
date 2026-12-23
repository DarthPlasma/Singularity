#include "app/PdfReportDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/PlotWidget.h"
#include "app/Project.h"

using pdf::Item;

namespace {
constexpr int kItem = Qt::UserRole;

QString kindName(const QString& k) {
    return k == "graph" ? tx("Grafico") : k == "layout" ? tx("Layout") : k == "analysis" ? tx("Analisi ").trimmed() : k == "sheet" ? tx("Foglio") : k == "note" ? tx("Nota")
         : k == "log" ? tx("Risultati") : k == "heading" ? tx("Titolo") : k == "text" ? tx("Testo") : QString();
}
}  // namespace

PdfReportDialog::PdfReportDialog(MainWindow& mw) : QDialog(&mw), mw_(mw), project_(mw.project()), sources_(mw) {
    setWindowTitle(tx("Report in PDF"));
    const bool first = project_->reportChoices.isEmpty();
    spec_ = first ? pdf::suggested(*project_) : pdf::saved(*project_);
    if (first) {
        if (!project_->filePath.isEmpty()) spec_.title = QFileInfo(project_->filePath).completeBaseName();
        spec_.author = QSettings().value("report/author").toString();
    }
    // what is no longer in the project
    spec_.items.removeIf([this](const Item& i) { return pdf::nameOf(*project_, i).isEmpty(); });

    auto* all = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    all->addLayout(left, 3);

    auto* top = new QFormLayout;
    title_ = new QLineEdit(spec_.title);
    author_ = new QLineEdit(spec_.author);
    auto* look = new QHBoxLayout;
    paper_ = new QComboBox;
    paper_->addItem("A4", "A4");
    paper_->addItem("Letter", "Letter");
    paper_->setCurrentIndex(spec_.paper == "Letter" ? 1 : 0);
    landscape_ = new QCheckBox(tx("Orizzontale"));
    landscape_->setChecked(spec_.landscape);
    date_ = new QCheckBox(tx("Data di oggi"));
    date_->setChecked(spec_.date);
    look->addWidget(paper_);
    look->addWidget(landscape_);
    look->addWidget(date_);
    look->addStretch();
    top->addRow(tx("Titolo:"), title_);
    top->addRow(tx("Autore:"), author_);
    top->addRow(tx("Pagina:"), look);
    left->addLayout(top);

    auto* two = new QHBoxLayout;
    left->addLayout(two, 1);
    auto* a = new QVBoxLayout;
    a->addWidget(new QLabel(tx("Nel progetto:")));
    there_ = new QTreeWidget;
    there_->setHeaderHidden(true);
    there_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    there_->setMinimumWidth(190);
    a->addWidget(there_, 1);
    auto* put = new QPushButton(tx("Aggiungi →"));
    a->addWidget(put);
    two->addLayout(a, 1);

    auto* b = new QVBoxLayout;
    b->addWidget(new QLabel(tx("Nel report:")));
    list_ = new QListWidget;
    list_->setMinimumWidth(220);
    b->addWidget(list_, 1);
    auto* moves = new QHBoxLayout;
    up_ = new QPushButton(tx("Su"));
    down_ = new QPushButton(tx("Giù"));
    remove_ = new QPushButton(tx("Togli"));
    for (auto* x : {up_, down_, remove_}) moves->addWidget(x);
    b->addLayout(moves);
    auto* more = new QHBoxLayout;
    auto extra = [&](const QString& name, const char* kind) {
        auto* x = new QPushButton(name);
        more->addWidget(x);
        connect(x, &QPushButton::clicked, this, [this, kind] {
            Item i;
            i.kind = kind;
            add(i);
            if (i.kind != "break") text_->setFocus();
        });
    };
    extra(tx("+ Titolo"), "heading");
    extra(tx("+ Testo"), "text");
    extra(tx("+ Pagina nuova"), "break");
    b->addLayout(more);
    two->addLayout(b, 1);

    options_ = new QWidget;
    auto* form = new QFormLayout(options_);
    form->setContentsMargins(0, 0, 0, 0);
    text_ = new QPlainTextEdit;
    text_->setMaximumHeight(90);
    caption_ = new QLineEdit;
    width_ = new QComboBox;
    width_->addItems({tx("Come nel progetto"), tx("Metà pagina"), tx("Tutta la larghezza")});
    parts_ = new QListWidget;
    parts_->setMaximumHeight(96);
    table_ = new QCheckBox(tx("Tabella dei risultati"));
    rows_ = new QSpinBox;
    rows_->setRange(0, 100000);
    rows_->setSpecialValueText(tx("tutte"));
    digits_ = new QSpinBox;
    digits_->setRange(2, 15);
    form->addRow(tx("Testo:"), text_);
    form->addRow(tx("Didascalia:"), caption_);
    form->addRow(tx("Larghezza:"), width_);
    form->addRow(tx("Comprende:"), parts_);
    form->addRow(QString(), table_);
    form->addRow(tx("Righe al massimo:"), rows_);
    form->addRow(tx("Cifre:"), digits_);
    left->addWidget(options_);
    hint_ = new QLabel;
    hint_->setWordWrap(true);
    hint_->setStyleSheet("color:gray");
    left->addWidget(hint_);

    auto* right = new QVBoxLayout;
    all->addLayout(right, 3);
    scroll_ = new QScrollArea;
    scroll_->setMinimumSize(420, 560);
    scroll_->setAlignment(Qt::AlignCenter);
    scroll_->setStyleSheet("QScrollArea{background:#c9ced6}");
    sheet_ = new QLabel;
    scroll_->setWidget(sheet_);
    right->addWidget(scroll_, 1);
    auto* turn = new QHBoxLayout;
    back_ = new QPushButton("◀");
    next_ = new QPushButton("▶");
    number_ = new QLabel;
    number_->setAlignment(Qt::AlignCenter);
    turn->addStretch();
    turn->addWidget(back_);
    turn->addWidget(number_);
    turn->addWidget(next_);
    turn->addStretch();
    right->addLayout(turn);
    auto* end = new QHBoxLayout;
    open_ = new QCheckBox(tx("Apri dopo l'esportazione"));
    open_->setChecked(QSettings().value("report/open", true).toBool());
    export_ = new QPushButton(tx("Esporta PDF…"));
    export_->setDefault(true);
    auto* close = new QPushButton(tx("Chiudi"));
    end->addWidget(open_);
    end->addStretch();
    end->addWidget(export_);
    end->addWidget(close);
    right->addLayout(end);

    connect(put, &QPushButton::clicked, this, &PdfReportDialog::addChosen);
    connect(there_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* i) {
        if (i->parent()) addChosen();
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (loading_) return;
        load();
        if (row >= 0 && document_ && !refresh_.isActive()) showPage(document_->pageOf(row));
    });
    connect(up_, &QPushButton::clicked, this, [this] { moveCurrent(-1); });
    connect(down_, &QPushButton::clicked, this, [this] { moveCurrent(1); });
    connect(remove_, &QPushButton::clicked, this, &PdfReportDialog::removeCurrent);
    connect(back_, &QPushButton::clicked, this, [this] { showPage(page_ - 1); });
    connect(next_, &QPushButton::clicked, this, [this] { showPage(page_ + 1); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(export_, &QPushButton::clicked, this, &PdfReportDialog::askAndExport);
    for (auto* e : {title_, author_, caption_}) connect(e, &QLineEdit::textEdited, this, &PdfReportDialog::changed);
    for (auto* c : {date_, landscape_, table_}) connect(c, &QCheckBox::toggled, this, &PdfReportDialog::changed);
    for (auto* c : {paper_, width_}) connect(c, &QComboBox::currentIndexChanged, this, &PdfReportDialog::changed);
    for (auto* s : {rows_, digits_}) connect(s, &QSpinBox::valueChanged, this, &PdfReportDialog::changed);
    connect(text_, &QPlainTextEdit::textChanged, this, &PdfReportDialog::changed);
    connect(parts_, &QListWidget::itemChanged, this, &PdfReportDialog::changed);
    refresh_.setSingleShot(true);
    refresh_.setInterval(300);
    connect(&refresh_, &QTimer::timeout, this, [this] { rebuild(); });

    fillThere();
    fillList();
    list_->setCurrentRow(spec_.items.isEmpty() ? -1 : 0);
    load();
    resize(1120, 800);
    rebuild();
    showPage(0);
}

QString PdfReportDialog::label(const Item& i) const {
    const QString name = pdf::nameOf(*project_, i), kind = kindName(i.kind);
    return i.kind == "break" ? "— " + name + " —" : kind == name ? kind : kind + ": " + name;
}

void PdfReportDialog::fillThere() {
    auto group = [this](const QString& name) {
        auto* g = new QTreeWidgetItem(there_, {name});
        g->setFlags(Qt::ItemIsEnabled);
        g->setExpanded(true);
        return g;
    };
    auto put = [](QTreeWidgetItem* g, const QString& name, const char* kind, quint64 id) {
        Item i;
        i.kind = kind;
        i.id = id;
        pdf::Spec one;
        one.items = {i};
        (new QTreeWidgetItem(g, {name}))->setData(0, kItem, pdf::toJson(one));
    };
    auto* g = group(tx("Grafici"));
    for (const auto& x : project_->graphs) put(g, x->name, "graph", x->id);
    g = group(tx("Layout"));
    for (const auto& x : project_->layouts) put(g, x->name, "layout", x->id);
    g = group(tx("Analisi"));
    for (const auto& x : project_->analyses)
        if (x->kind != "chromtable") put(g, x->name, "analysis", x->id);  // its numbers are in the sheet it makes
    g = group(tx("Fogli"));
    for (const auto& x : project_->sheets) put(g, qs(x->name), "sheet", x->id);
    put(g, qs(project_->constantsSheet()->name), "sheet", project_->constantsSheet()->id);
    g = group(tx("Note"));
    for (const auto& x : project_->notes) put(g, x->name, "note", x->id);
    g = group(tx("Riquadro Risultati"));
    for (const auto& r : mw_.records()) {
        Item i;
        i.kind = "log";
        i.caption = r.title;
        i.text = r.html;
        pdf::Spec one;
        one.items = {i};
        (new QTreeWidgetItem(g, {r.title + "  " + r.time}))->setData(0, kItem, pdf::toJson(one));
    }
    for (int k = there_->topLevelItemCount(); k-- > 0;)
        if (there_->topLevelItem(k)->childCount() == 0) delete there_->takeTopLevelItem(k);
}

void PdfReportDialog::fillList() {
    const QSignalBlocker quiet(list_);
    list_->clear();
    for (const Item& i : spec_.items) list_->addItem(label(i));
}

Item* PdfReportDialog::current() {
    const int row = list_->currentRow();
    return row >= 0 && row < spec_.items.size() ? &spec_.items[row] : nullptr;
}

void PdfReportDialog::add(const Item& item) {
    const int at = current() ? list_->currentRow() + 1 : static_cast<int>(spec_.items.size());
    spec_.items.insert(at, item);
    fillList();
    select(at);
    refresh_.start();
}

void PdfReportDialog::addChosen() {
    for (QTreeWidgetItem* i : there_->selectedItems()) {
        const pdf::Spec one = pdf::fromJson(i->data(0, kItem).toJsonObject());
        if (!one.items.isEmpty()) add(one.items[0]);
    }
}

void PdfReportDialog::select(int row) {
    list_->setCurrentRow(row);
    load();
}

void PdfReportDialog::removeCurrent() {
    if (!current()) return;
    const int row = list_->currentRow();
    spec_.items.removeAt(row);
    fillList();
    select(std::min(row, static_cast<int>(spec_.items.size()) - 1));
    refresh_.start();
}

void PdfReportDialog::moveCurrent(int by) {
    const int row = list_->currentRow(), to = row + by;
    if (!current() || to < 0 || to >= spec_.items.size()) return;
    spec_.items.move(row, to);
    fillList();
    select(to);
    refresh_.start();
}

void PdfReportDialog::load() {
    loading_ = true;
    const Item* i = current();
    const QString k = i ? i->kind : QString();
    const bool picture = k == "graph" || k == "layout" || k == "analysis", sheet = k == "sheet", analysis = k == "analysis", words = k == "heading" || k == "text";
    auto* form = static_cast<QFormLayout*>(options_->layout());
    form->setRowVisible(text_, words);
    form->setRowVisible(caption_, picture || sheet || k == "note" || k == "log");
    form->setRowVisible(width_, picture);
    form->setRowVisible(parts_, sheet || analysis);
    form->setRowVisible(table_, analysis);
    form->setRowVisible(rows_, sheet);
    form->setRowVisible(digits_, sheet || analysis);
    parts_->clear();
    if (i) {
        if (text_->toPlainText() != i->text) text_->setPlainText(words ? i->text : QString());
        caption_->setText(i->caption);
        Item plain = *i;
        plain.caption.clear();
        caption_->setPlaceholderText(pdf::nameOf(*project_, plain));
        width_->setCurrentIndex(i->width);
        table_->setChecked(i->table);
        rows_->setValue(i->rows);
        digits_->setValue(i->digits);
        auto part = [this](const QString& name, const QVariant& id, bool on) {
            auto* x = new QListWidgetItem(name, parts_);
            x->setData(kItem, id);
            x->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            x->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        };
        if (sheet) {
            for (const auto& c : project_->sheet(i->id)->columns) {
                const bool some = c.size() > 0;
                part(qs(c.name) + (c.longName.empty() ? QString() : " — " + qs(c.longName)), QVariant::fromValue<qulonglong>(c.id), i->columns.isEmpty() ? some : i->columns.contains(c.id));
            }
        } else if (analysis) {
            if (AnalysisView* v = sources_.analysis(i->id)) {
                const auto pics = v->pictures();
                for (int n = 0; n < pics.size(); ++n) part(pics[n].first, n, i->views.contains(n));
            }
        }
    }
    const int row = list_->currentRow();
    up_->setEnabled(i && row > 0);
    down_->setEnabled(i && row + 1 < spec_.items.size());
    remove_->setEnabled(i);
    hint_->setText(spec_.items.isEmpty() ? tx("Scegli a sinistra che cosa mettere nel report.")
                   : i && picture && i->width == Item::Half ? tx("Due figure a metà pagina, una dopo l'altra, stanno affiancate.")
                                                            : QString());
    loading_ = false;
}

void PdfReportDialog::changed() {
    if (loading_) return;
    spec_.title = title_->text();
    spec_.author = author_->text();
    spec_.date = date_->isChecked();
    spec_.landscape = landscape_->isChecked();
    spec_.paper = paper_->currentData().toString();
    if (Item* i = current()) {
        if (i->kind == "heading" || i->kind == "text") i->text = text_->toPlainText();
        // the results have no other name
        else if (i->kind != "log" || !caption_->text().trimmed().isEmpty()) i->caption = caption_->text();
        i->width = width_->currentIndex();
        i->table = table_->isChecked();
        i->rows = rows_->value();
        i->digits = digits_->value();
        if (i->kind == "sheet" && sender() == parts_) {
            i->columns.clear();
            for (int k = 0; k < parts_->count(); ++k)
                if (parts_->item(k)->checkState() == Qt::Checked) i->columns.append(parts_->item(k)->data(kItem).toULongLong());
        } else if (i->kind == "analysis" && sender() == parts_) {
            i->views.clear();
            for (int k = 0; k < parts_->count(); ++k)
                if (parts_->item(k)->checkState() == Qt::Checked) i->views.append(parts_->item(k)->data(kItem).toInt());
        }
        list_->currentItem()->setText(label(*i));
        if (sender() == width_) load();
    }
    refresh_.start();
}

void PdfReportDialog::rebuild() {
    refresh_.stop();
    document_ = std::make_unique<pdf::Document>(sources_, spec_);
    export_->setEnabled(!spec_.items.isEmpty());
    showPage(current() ? document_->pageOf(list_->currentRow()) : page_);
}

int PdfReportDialog::pages() {
    if (refresh_.isActive() || !document_) rebuild();
    return document_->pages();
}

void PdfReportDialog::showPage(int page) {
    page_ = std::clamp(page, 0, document_->pages() - 1);
    const QSizeF size = document_->pageSize();
    const double zoom = std::max(0.3, std::min((scroll_->width() - 24) / size.width(), (scroll_->height() - 24) / size.height())), dpr = devicePixelRatioF();
    QPixmap px((size * zoom * dpr).toSize());
    px.fill(Qt::white);
    {
        QPainter p(&px);
        p.scale(zoom * dpr, zoom * dpr);
        document_->paint(p, page_);
    }
    px.setDevicePixelRatio(dpr);
    sheet_->setPixmap(px);
    sheet_->resize((size * zoom).toSize());
    number_->setText(QString(tx("Pagina %1 di %2")).arg(page_ + 1).arg(document_->pages()));
    back_->setEnabled(page_ > 0);
    next_->setEnabled(page_ + 1 < document_->pages());
}

void PdfReportDialog::resizeEvent(QResizeEvent* e) {
    QDialog::resizeEvent(e);
    QTimer::singleShot(0, this, [this] {  // when the page's place has its new size
        if (document_) showPage(page_);
    });
}

bool PdfReportDialog::exportTo(const QString& path, QString* err) {
    if (refresh_.isActive()) rebuild();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = document_->write(path, err);
    QApplication::restoreOverrideCursor();
    return ok;
}

void PdfReportDialog::askAndExport() {
    const QString folder = project_->filePath.isEmpty() ? QDir::homePath() : QFileInfo(project_->filePath).absolutePath();
    QString name = spec_.title.simplified().isEmpty() ? QString("report") : spec_.title.simplified();
    for (QChar& c : name)
        if (QString("/\\:*?\"<>|").contains(c)) c = '-';
    QString path = QFileDialog::getSaveFileName(this, tx("Report in PDF"), QDir(folder).filePath(name + ".pdf"), "PDF (*.pdf)");
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().toLower() != "pdf") path += ".pdf";
    QString err;
    if (!exportTo(path, &err)) {
        QMessageBox::warning(this, tx("Report in PDF"), err);
        return;
    }
    QSettings().setValue("report/open", open_->isChecked());
    if (!spec_.author.isEmpty()) QSettings().setValue("report/author", spec_.author);
    mw_.status(tx("Report salvato in ") + path);
    if (open_->isChecked()) QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    accept();
}

void PdfReportDialog::done(int result) {
    if (!spec_.items.isEmpty() || !project_->reportChoices.isEmpty()) pdf::keep(*project_, spec_);
    QDialog::done(result);
}
