#include "app/FindBar.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "app/Lang.h"
#include "app/Settings.h"
#include "app/WorksheetWindow.h"

FindBar::FindBar(WorksheetWindow* w) : QWidget(w), w_(w) {
    what_ = new QLineEdit;
    what_->setPlaceholderText(tx("testo o numero"));
    with_ = new QLineEdit;
    case_ = new QCheckBox(tx("Maiuscole/minuscole"));
    whole_ = new QCheckBox(tx("Cella intera"));
    whole_->setToolTip(tx("Per i numeri confronta il valore: 0,3 trova anche 0,30. Con il campo vuoto trova le celle vuote."));
    only_ = new QCheckBox(tx("Solo nelle colonne selezionate"));
    auto button = [this](const QString& t, auto f) {
        auto* b = new QPushButton(t);
        b->setAutoDefault(false);
        connect(b, &QPushButton::clicked, this, f);
        return b;
    };
    auto* back = button("◀", [this] { next(false); });
    auto* on = button("▶", [this] { next(true); });
    back->setToolTip(tx("Precedente (Maiusc+Invio)"));
    on->setToolTip(tx("Successivo (Invio)"));
    for (auto* b : {back, on}) b->setMaximumWidth(44);
    one_ = button(tx("Sostituisci"), [this] { replaceOne(); });
    all_ = button(tx("Sostituisci tutto"), [this] { replaceAll(); });
    info_ = new QLabel;
    info_->setStyleSheet("color:#555");
    auto* shut = new QToolButton;
    shut->setText("✕");
    shut->setAutoRaise(true);
    shut->setToolTip(tx("Chiudi (Esc)"));
    connect(shut, &QToolButton::clicked, this, [this] {
        hide();
        w_->table()->setFocus();
    });
    auto* a = new QHBoxLayout;
    a->addWidget(new QLabel(tx("Trova:")));
    a->addWidget(what_, 1);
    a->addWidget(back);
    a->addWidget(on);
    a->addSpacing(8);
    a->addWidget(new QLabel(tx("Sostituisci con:")));
    a->addWidget(with_, 1);
    a->addWidget(one_);
    a->addWidget(all_);
    a->addWidget(shut);
    auto* b = new QHBoxLayout;
    for (QWidget* c : std::initializer_list<QWidget*>{case_, whole_, only_}) b->addWidget(c);
    b->addStretch(1);
    b->addWidget(info_);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 4, 6, 4);
    lay->setSpacing(4);
    lay->addLayout(a);
    lay->addLayout(b);

    later_ = new QTimer(this);
    later_->setSingleShot(true);
    later_->setInterval(250);
    connect(later_, &QTimer::timeout, this, [this] { count(false); });
    connect(what_, &QLineEdit::textChanged, this, [this] { later_->start(); });
    for (QCheckBox* c : {case_, whole_}) connect(c, &QCheckBox::toggled, this, [this] { later_->start(); });
    connect(only_, &QCheckBox::toggled, this, [this](bool yes) {
        columns_ = yes ? w_->selectedColumns() : QList<int>();  // searching moves the selection: they are those of now
        QStringList names;
        for (int c : columns_)
            if (c < static_cast<int>(w_->sheet()->columns.size())) names << qs(w_->sheet()->columns[static_cast<size_t>(c)].name);
        only_->setText(yes ? tx("Solo nelle colonne: ") + names.join(", ") : tx("Solo nelle colonne selezionate"));
        later_->start();
    });
    hide();
}

void FindBar::open() {
    show();
    const bool fixed = w_->isConstants();  // its names are used by the formulas
    for (QWidget* x : std::initializer_list<QWidget*>{with_, one_, all_}) x->setEnabled(!fixed);
    what_->setFocus();
    what_->selectAll();
    later_->start();
}

void FindBar::set(const QString& what, const QString& with, bool whole, bool matchCase) {
    what_->setText(what);
    with_->setText(with);
    whole_->setChecked(whole);
    case_->setChecked(matchCase);
}

void FindBar::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape) {
        hide();
        w_->table()->setFocus();
    } else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (with_->hasFocus()) replaceOne();
        else next(!(e->modifiers() & Qt::ShiftModifier));
    } else {
        QWidget::keyPressEvent(e);
    }
}

sing::Search FindBar::search() const {
    return {ss(what_->text()), case_->isChecked(), whole_->isChecked(), prefs::inSheet("1.5").contains(',') ? ',' : '.'};
}

QList<int> FindBar::columns() const {
    if (only_->isChecked()) return columns_;
    QList<int> all;
    for (int c = 0; c < static_cast<int>(w_->sheet()->columns.size()); ++c) all << c;
    return all;
}

bool FindBar::nothing() const { return !w_->sheet() || (what_->text().isEmpty() && !whole_->isChecked()); }

void FindBar::count(bool always) {
    if (!isVisibleTo(w_) || nothing()) return info_->clear();
    const auto rows = w_->visibleRows();
    const QList<int> cols = columns();
    if (!always && rows.size() * static_cast<size_t>(cols.size()) > 300000) return info_->clear();  // not at every letter
    const sing::Search s = search();
    int n = 0;
    for (int c : cols)
        if (c < static_cast<int>(w_->sheet()->columns.size()))
            for (size_t r : rows) n += sing::matches(w_->sheet()->columns[static_cast<size_t>(c)], r, s);
    info_->setText(n ? QString(tx("Celle trovate: %1")).arg(n) : tx("Nessuna cella trovata"));
}

bool FindBar::next(bool forward) {
    if (nothing()) return false;
    const auto rows = w_->visibleRows();
    const QList<int> cols = columns();
    const int nr = static_cast<int>(rows.size()), nc = static_cast<int>(cols.size());
    if (!nr || !nc) return false;
    const sing::Search s = search();
    // row by row, from the cell after the current one, all around
    const QModelIndex cur = w_->table()->currentIndex();
    const int row = cur.isValid() ? cur.row() - WorksheetModel::kMeta : -1;
    const long total = static_cast<long>(nr) * nc;
    long at = -1;
    if (row >= 0 && row < nr) {
        at = static_cast<long>(row) * nc;
        int k = 0;
        while (k < nc && cols[k] < cur.column()) ++k;
        at += k < nc && cols[k] == cur.column() ? k : forward ? k - 1 : k;
    } else if (!forward) {
        at = 0;
    }
    for (long i = 1; i <= total; ++i) {
        const long k = ((forward ? at + i : at - i) % total + total) % total;
        const int c = cols[static_cast<int>(k % nc)];
        if (c >= static_cast<int>(w_->sheet()->columns.size())) continue;
        if (!sing::matches(w_->sheet()->columns[static_cast<size_t>(c)], rows[static_cast<size_t>(k / nc)], s)) continue;
        const QModelIndex to = w_->table()->model()->index(WorksheetModel::kMeta + static_cast<int>(k / nc), c);
        w_->table()->setCurrentIndex(to);
        w_->table()->scrollTo(to);
        count(false);
        return true;
    }
    info_->setText(tx("Nessuna cella trovata"));
    return false;
}

void FindBar::replaceOne() {
    if (nothing() || w_->isConstants()) return;
    const QModelIndex cur = w_->table()->currentIndex();
    const sing::Search s = search();
    const auto rows = w_->visibleRows();
    const int k = cur.isValid() ? cur.row() - WorksheetModel::kMeta : -1;
    if (k >= 0 && k < static_cast<int>(rows.size()) && columns().contains(cur.column())) {
        const size_t r = rows[static_cast<size_t>(k)], c = static_cast<size_t>(cur.column());
        if (sing::matches(w_->sheet()->columns[c], r, s)) {
            bool done = false;
            w_->edit([&](sing::Worksheet& w) { done = sing::replaceIn(w.columns[c], r, s, ss(with_->text())); });
            if (!done) {
                info_->setText(w_->sheet()->columns[c].formula.empty() ? tx("Non sostituita: la cella non sarebbe più un numero")
                                                                       : tx("Non sostituita: la colonna è calcolata da una formula"));
                return;
            }
        }
    }
    next();
}

int FindBar::replaceAll() {
    if (nothing() || w_->isConstants()) return 0;
    const sing::Search s = search();
    const auto rows = w_->visibleRows();
    const QList<int> cols = columns();
    const std::string with = ss(with_->text());
    int done = 0, left = 0;
    std::vector<std::pair<size_t, size_t>> found;
    for (int c : cols)
        if (c < static_cast<int>(w_->sheet()->columns.size()))
            for (size_t r : rows)
                if (sing::matches(w_->sheet()->columns[static_cast<size_t>(c)], r, s)) found.push_back({static_cast<size_t>(c), r});
    if (!found.empty())
        w_->edit([&](sing::Worksheet& w) {
            for (const auto& [c, r] : found) (sing::replaceIn(w.columns[c], r, s, with) ? done : left)++;
        });
    info_->setText(found.empty() ? tx("Nessuna cella trovata")
                                 : QString(tx("Celle sostituite: %1")).arg(done) + (left ? "; " + QString(tx("lasciate com'erano, perché calcolate o non più numeri: %1")).arg(left) : QString()));
    return done;
}
