#include "app/TableDialogs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Settings.h"
#include "app/WorksheetWindow.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Filter;
using sing::Worksheet;

namespace {

bool number(QString t, double& v) {
    bool ok = false;
    v = t.trimmed().replace(',', '.').replace(QChar(0x2212), '-').toDouble(&ok);
    return ok && std::isfinite(v);
}

QString cell(const Column& c, size_t row) { return c.kind == ColumnKind::Text ? qs(c.textAt(row)).trimmed() : prefs::inSheet(qs(c.numberText(row, false))); }

QString columnName(const Column& c) { return c.longName.empty() ? qs(c.name) : qs(c.name) + " — " + qs(c.axisLabel()); }

QString unitOf(const Column& c) {
    if (c.kind == ColumnKind::Text || c.unit.empty()) return {};
    const auto u = c.parsedUnit();
    return qs(u.ok ? u.unit.pretty() : c.unit);
}

QDialogButtonBox* buttons(QDialog* d) {
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(bb, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return bb;
}

void check(QListWidget* l, const QString& text, bool on, const QVariant& data) {
    auto* i = new QListWidgetItem(text, l);
    i->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
    i->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    i->setData(Qt::UserRole, data);
}

std::vector<int> checked(const QListWidget* l) {
    std::vector<int> v;
    for (int i = 0; i < l->count(); ++i)
        if (l->item(i)->checkState() == Qt::Checked) v.push_back(l->item(i)->data(Qt::UserRole).toInt());
    return v;
}

constexpr size_t kMaxValues = 1000;

}  // namespace

// ================================================================== filter

FilterDialog::FilterDialog(const Worksheet& w, int column, QWidget* parent) : QDialog(parent), w_(w), column_(column) {
    const Column& c = w_.columns[static_cast<size_t>(column)];
    const bool text = c.kind == ColumnKind::Text;
    setWindowTitle(tx("Filtro") + " — " + columnName(c));
    byCondition_ = new QRadioButton(tx("Righe in cui il valore è:"));
    byValue_ = new QRadioButton(tx("Solo questi valori:"));
    op_ = new QComboBox;
    auto add = [this](const QString& t, Filter::Op o) { op_->addItem(t, static_cast<int>(o)); };
    if (text) {
        add(tx("uguale a"), Filter::Equal);
        add(tx("diverso da"), Filter::NotEqual);
        add(tx("contiene"), Filter::Contains);
        add(tx("non contiene"), Filter::NotContains);
        add(tx("inizia con"), Filter::StartsWith);
    } else {
        add(tx("maggiore di"), Filter::Greater);
        add(tx("maggiore o uguale a"), Filter::GreaterEqual);
        add(tx("minore di"), Filter::Less);
        add(tx("minore o uguale a"), Filter::LessEqual);
        add(tx("compreso tra"), Filter::Between);
        add(tx("fuori da"), Filter::Outside);
        add(tx("uguale a"), Filter::Equal);
        add(tx("diverso da"), Filter::NotEqual);
    }
    add(tx("vuoto"), Filter::Empty);
    add(tx("non vuoto"), Filter::NotEmpty);
    a_ = new QLineEdit;
    b_ = new QLineEdit;
    and_ = new QLabel(tx("e"));
    auto* row = new QHBoxLayout;
    row->addWidget(op_);
    row->addWidget(a_, 1);
    row->addWidget(and_);
    row->addWidget(b_, 1);
    row->addWidget(new QLabel(unitOf(c)));
    values_ = new QListWidget;
    values_->setMinimumHeight(180);
    const auto distinct = sing::distinctRows(c, w_.rowCount());
    for (size_t i = 0; i < std::min(distinct.size(), kMaxValues); ++i) {
        const size_t r = distinct[i];
        bool on = true;
        if (c.filter && c.filter->op == Filter::OneOf)
            on = text ? std::find(c.filter->texts.begin(), c.filter->texts.end(), ss(cell(c, r))) != c.filter->texts.end()
                      : std::any_of(c.filter->numbers.begin(), c.filter->numbers.end(), [&](double v) { return sing::sameNumber(v, c.value(r)); });
        check(values_, cell(c, r), on, text ? QVariant(cell(c, r)) : QVariant(c.value(r)));
    }
    if (distinct.size() > kMaxValues) {
        byValue_->setEnabled(false);
        values_->clear();
        byValue_->setText(tx("Solo questi valori: sono troppi per un elenco, usa la condizione"));
    }
    auto* all = new QPushButton(tx("Tutti"));
    auto* none = new QPushButton(tx("Nessuno"));
    auto* pick = new QHBoxLayout;
    for (QPushButton* b : {all, none}) {
        b->setAutoDefault(false);
        pick->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, on = b == all] {
            byValue_->setChecked(true);
            for (int i = 0; i < values_->count(); ++i) values_->item(i)->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        });
    }
    pick->addStretch(1);
    info_ = new QLabel;
    auto* hint = new QLabel(tx("Le altre righe si nascondono e restano fuori da grafici, fit e statistiche. Le formule le usano ancora."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#555");
    auto* bb = buttons(this);
    auto* off = bb->addButton(tx("Togli il filtro"), QDialogButtonBox::ResetRole);
    off->setEnabled(c.filter.has_value());
    connect(off, &QPushButton::clicked, this, [this] {
        filter_.reset();
        QDialog::accept();
    });
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(byCondition_);
    lay->addLayout(row);
    lay->addWidget(byValue_);
    lay->addWidget(values_, 1);
    lay->addLayout(pick);
    lay->addWidget(info_);
    lay->addWidget(hint);
    lay->addWidget(bb);

    byCondition_->setChecked(true);
    if (c.filter) {
        const Filter& f = *c.filter;
        byValue_->setChecked(f.op == Filter::OneOf && byValue_->isEnabled());
        if (f.op != Filter::OneOf) op_->setCurrentIndex(std::max(0, op_->findData(static_cast<int>(f.op))));
        auto shown = [](double v) { return prefs::inSheet(QString::number(v, 'g', 10)); };
        if (text) a_->setText(f.texts.empty() || f.op == Filter::OneOf ? QString() : qs(f.texts[0]));
        else if (Filter::forNumbers(f.op) || f.op == Filter::Equal || f.op == Filter::NotEqual) {
            a_->setText(shown(f.a));
            if (f.op == Filter::Between || f.op == Filter::Outside) b_->setText(shown(f.b));
        }
    }
    connect(op_, &QComboBox::currentIndexChanged, this, [this] {
        byCondition_->setChecked(true);
        refresh();
    });
    for (QLineEdit* e : {a_, b_})
        connect(e, &QLineEdit::textChanged, this, [this] {
            byCondition_->setChecked(true);
            refresh();
        });
    connect(byCondition_, &QRadioButton::toggled, this, &FilterDialog::refresh);
    connect(values_, &QListWidget::itemChanged, this, [this] {
        byValue_->setChecked(true);
        refresh();
    });
    refresh();
    a_->setFocus();
}

void FilterDialog::setCondition(Filter::Op op, const QString& a, const QString& b) {
    op_->setCurrentIndex(op_->findData(static_cast<int>(op)));
    a_->setText(a);
    b_->setText(b);
}

bool FilterDialog::read(Filter& f, QString* err) const {
    const bool text = w_.columns[static_cast<size_t>(column_)].kind == ColumnKind::Text;
    f = Filter();
    if (byValue_->isChecked()) {
        f.op = Filter::OneOf;
        for (int i = 0; i < values_->count(); ++i) {
            if (values_->item(i)->checkState() != Qt::Checked) continue;
            const QVariant v = values_->item(i)->data(Qt::UserRole);
            if (text) f.texts.push_back(ss(v.toString()));
            else f.numbers.push_back(v.toDouble());
        }
        if (f.texts.empty() && f.numbers.empty()) *err = tx("Scegli almeno un valore.");
        return err->isEmpty();
    }
    f.op = static_cast<Filter::Op>(op_->currentData().toInt());
    if (f.op == Filter::Empty || f.op == Filter::NotEmpty) return true;
    if (text) {
        if (a_->text().trimmed().isEmpty()) *err = tx("Scrivi il testo da confrontare.");
        f.texts = {ss(a_->text().trimmed())};
        return err->isEmpty();
    }
    const bool two = f.op == Filter::Between || f.op == Filter::Outside;
    if (!number(a_->text(), f.a) || (two && !number(b_->text(), f.b))) *err = two ? tx("Scrivi due numeri.") : tx("Scrivi un numero.");
    return err->isEmpty();
}

void FilterDialog::refresh() {
    const auto op = static_cast<Filter::Op>(op_->currentData().toInt());
    const bool two = op == Filter::Between || op == Filter::Outside;
    a_->setVisible(op != Filter::Empty && op != Filter::NotEmpty);
    and_->setVisible(two);
    b_->setVisible(two);
    Filter f;
    QString err;
    if (!read(f, &err)) return info_->setText(err);
    // the rows that pass the other filters too
    Column& c = w_.columns[static_cast<size_t>(column_)];
    c.filter = f;
    size_t pass = 0;
    const size_t n = w_.rowCount();
    for (size_t r = 0; r < n; ++r) pass += std::all_of(w_.columns.begin(), w_.columns.end(), [r](const Column& x) { return sing::passes(x, r); });
    info_->setText(QString(tx("Righe che restano: %1 di %2")).arg(pass).arg(n));
}

void FilterDialog::accept() {
    Filter f;
    QString err;
    if (!read(f, &err)) {
        QMessageBox::warning(this, tx("Filtro"), err);
        return;
    }
    filter_ = f;
    QDialog::accept();
}

// ==================================================================== join

JoinDialog::JoinDialog(Project* p, quint64 sheet, QWidget* parent) : QDialog(parent), project_(p) {
    setWindowTitle(tx("Unisci due fogli"));
    resize(680, 520);
    auto* hint = new QLabel(tx("Le righe si affiancano dove le due colonne in comune hanno lo stesso valore. Il risultato è un foglio nuovo, con i valori e non le formule: non segue le modifiche dei due di partenza."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#555");
    auto* mid = new QHBoxLayout;
    for (int k = 0; k < 2; ++k) {
        Side& s = side_[k];
        auto* box = new QGroupBox(k == 0 ? tx("Primo foglio") : tx("Secondo foglio"));
        s.sheet = new QComboBox;
        for (const auto& w : p->sheets) s.sheet->addItem(qs(w->name), QVariant::fromValue<quint64>(w->id));
        s.key = new QComboBox;
        s.columns = new QListWidget;
        auto* f = new QFormLayout;
        f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        f->addRow(tx("Foglio:"), s.sheet);
        f->addRow(tx("Colonna in comune:"), s.key);
        auto* l = new QVBoxLayout(box);
        l->addLayout(f);
        l->addWidget(new QLabel(tx("Colonne da copiare:")));
        l->addWidget(s.columns, 1);
        mid->addWidget(box);
    }
    keep_ = new QComboBox;  // as sing::Join::Keep
    keep_->addItems({tx("Solo quelle presenti in tutti e due"), tx("Tutte quelle del primo foglio"), tx("Tutte quelle dei due fogli")});
    tolerance_ = new QLineEdit;
    tolerance_->setMaximumWidth(120);
    tolerance_->setPlaceholderText(tx("valori uguali"));
    tolerance_->setToolTip(tx("Per dati misurati con strumenti diversi: a ogni riga del primo foglio va la riga più vicina del secondo, se è entro questa distanza."));
    unit_ = new QLabel;
    auto* tol = new QHBoxLayout;
    tol->addWidget(tolerance_);
    tol->addWidget(unit_);
    tol->addStretch(1);
    auto* f = new QFormLayout;
    f->addRow(tx("Righe:"), keep_);
    f->addRow(tx("Tolleranza:"), tol);
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(hint);
    lay->addLayout(mid, 1);
    lay->addLayout(f);
    lay->addWidget(buttons(this));

    const int first = std::max(0, side_[0].sheet->findData(QVariant::fromValue<quint64>(sheet)));
    side_[0].sheet->setCurrentIndex(first);
    side_[1].sheet->setCurrentIndex(first == 0 && p->sheets.size() > 1 ? 1 : 0);
    fill(0);
    fill(1);
    for (int k = 0; k < 2; ++k) connect(side_[k].sheet, &QComboBox::currentIndexChanged, this, [this, k] { fill(k); });
    connect(side_[0].key, &QComboBox::currentIndexChanged, this, &JoinDialog::keyChanged);
}

void JoinDialog::fill(int k) {
    Side& s = side_[k];
    const Worksheet* w = project_->sheet(s.sheet->currentData().toULongLong());
    s.key->clear();
    s.columns->clear();
    if (!w) return;
    int key = 0;
    for (size_t c = 0; c < w->columns.size(); ++c) {
        s.key->addItem(columnName(w->columns[c]));
        check(s.columns, columnName(w->columns[c]), true, static_cast<int>(c));
    }
    // the column with the same name as in the other sheet
    if (k == 1)
        if (const Worksheet* a = project_->sheet(side_[0].sheet->currentData().toULongLong()); a && side_[0].key->currentIndex() >= 0) {
            const Column& wanted = a->columns[static_cast<size_t>(side_[0].key->currentIndex())];
            for (size_t c = w->columns.size(); c-- > 0;)
                if (sing::folded(w->columns[c].displayName()) == sing::folded(wanted.displayName())) key = static_cast<int>(c);
        }
    s.key->setCurrentIndex(w->columns.empty() ? -1 : key);
    keyChanged();
}

void JoinDialog::keyChanged() {
    const Worksheet* w = project_->sheet(side_[0].sheet->currentData().toULongLong());
    const int k = side_[0].key->currentIndex();
    const Column* c = w && k >= 0 && k < static_cast<int>(w->columns.size()) ? &w->columns[static_cast<size_t>(k)] : nullptr;
    tolerance_->setEnabled(c && c->kind == ColumnKind::Number);
    unit_->setText(c ? unitOf(*c) : QString());
}

void JoinDialog::choose(int side, quint64 sheet, int key) {
    side_[side].sheet->setCurrentIndex(side_[side].sheet->findData(QVariant::fromValue<quint64>(sheet)));
    side_[side].key->setCurrentIndex(key);
}

void JoinDialog::setTolerance(const QString& t) { tolerance_->setText(t); }

void JoinDialog::accept() {
    sing::Join how;
    how.keep = static_cast<sing::Join::Keep>(keep_->currentIndex());
    how.left = checked(side_[0].columns);
    how.right = checked(side_[1].columns);
    try {
        if (side_[0].key->currentIndex() < 0 || side_[1].key->currentIndex() < 0) throw std::invalid_argument(ss(tx("Un foglio è senza colonne.")));
        if (tolerance_->isEnabled() && !tolerance_->text().trimmed().isEmpty() && (!number(tolerance_->text(), how.tolerance) || how.tolerance < 0))
            throw std::invalid_argument(ss(tx("La tolleranza deve essere un numero positivo.")));
        result_ = tables::join(project_, side_[0].sheet->currentData().toULongLong(), side_[0].key->currentIndex(), side_[1].sheet->currentData().toULongLong(),
                               side_[1].key->currentIndex(), how);
    } catch (const std::invalid_argument& e) {
        QMessageBox::warning(this, tx("Unisci due fogli"), qs(e.what()));
        return;
    }
    QDialog::accept();
}

// =================================================================== pivot

PivotDialog::PivotDialog(Project* p, quint64 sheet, QWidget* parent) : QDialog(parent), project_(p) {
    setWindowTitle(tx("Tabella pivot"));
    resize(520, 560);
    auto* hint = new QLabel(tx("Raggruppa le righe con lo stesso valore e ne calcola medie, somme e altro. Il risultato è un foglio nuovo, che non segue le modifiche di quello di partenza."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#555");
    sheet_ = new QComboBox;
    for (const auto& w : p->sheets) sheet_->addItem(qs(w->name), QVariant::fromValue<quint64>(w->id));
    row_ = new QComboBox;
    row2_ = new QComboBox;
    column_ = new QComboBox;
    column_->setToolTip(tx("Per ogni valore di questa colonna il risultato ha una colonna sua: per esempio una per materiale"));
    values_ = new QListWidget;
    auto* f = new QFormLayout;
    f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    f->addRow(tx("Foglio:"), sheet_);
    f->addRow(tx("Una riga per ogni:"), row_);
    f->addRow(tx("e per ogni:"), row2_);
    f->addRow(tx("Una colonna per ogni:"), column_);
    f->addRow(tx("Valori:"), values_);
    auto* box = new QGroupBox(tx("Calcoli"));
    auto* g = new QGridLayout(box);
    const QString names[] = {tx("Numero di valori (n)"), tx("Somma"), tx("Media"), tx("Deviazione standard"), tx("Errore standard"), tx("Minimo"), tx("Massimo"), tx("Mediana")};
    for (int k = 0; k < 8; ++k) {
        stats_.push_back(new QCheckBox(names[k]));
        stats_.back()->setChecked(k == static_cast<int>(sing::Stat::Mean) || k == static_cast<int>(sing::Stat::Sd));
        g->addWidget(stats_.back(), k / 2, k % 2);
    }
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(hint);
    lay->addLayout(f, 1);
    lay->addWidget(box);
    lay->addWidget(buttons(this));
    sheet_->setCurrentIndex(std::max(0, sheet_->findData(QVariant::fromValue<quint64>(sheet))));
    fill();
    connect(sheet_, &QComboBox::currentIndexChanged, this, &PivotDialog::fill);
}

void PivotDialog::fill() {
    for (QComboBox* c : {row_, row2_, column_}) c->clear();
    values_->clear();
    for (QComboBox* c : {row2_, column_}) c->addItem(tx("nessuna"));
    const Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    if (!w) return;
    int group = -1;
    for (size_t c = 0; c < w->columns.size(); ++c) {
        const Column& k = w->columns[c];
        for (QComboBox* b : {row_, row2_, column_}) b->addItem(columnName(k));
        if (k.kind == ColumnKind::Text && group < 0) group = static_cast<int>(c);
        if (k.kind == ColumnKind::Number) check(values_, columnName(k), k.role == ColumnRole::Y, static_cast<int>(c));
    }
    if (group >= 0) row_->setCurrentIndex(group);
}

void PivotDialog::set(const sing::Pivot& how) {
    row_->setCurrentIndex(how.rows[0]);
    row2_->setCurrentIndex(how.rows.size() > 1 ? how.rows[1] + 1 : 0);
    column_->setCurrentIndex(how.column + 1);
    for (int i = 0; i < values_->count(); ++i)
        values_->item(i)->setCheckState(std::count(how.values.begin(), how.values.end(), values_->item(i)->data(Qt::UserRole).toInt()) ? Qt::Checked : Qt::Unchecked);
    for (size_t k = 0; k < stats_.size(); ++k) stats_[k]->setChecked(std::count(how.stats.begin(), how.stats.end(), static_cast<sing::Stat>(k)));
}

void PivotDialog::accept() {
    sing::Pivot how;
    if (row_->currentIndex() >= 0) how.rows.push_back(row_->currentIndex());
    if (row2_->currentIndex() > 0 && row2_->currentIndex() - 1 != row_->currentIndex()) how.rows.push_back(row2_->currentIndex() - 1);
    how.column = column_->currentIndex() - 1;
    how.values = checked(values_);
    // the error beside its mean, to be drawn with it
    for (sing::Stat s : {sing::Stat::Mean, sing::Stat::Sd, sing::Stat::Sem, sing::Stat::Median, sing::Stat::Min, sing::Stat::Max, sing::Stat::Sum, sing::Stat::Count})
        if (stats_[static_cast<size_t>(s)]->isChecked()) how.stats.push_back(s);
    try {
        result_ = tables::pivot(project_, sheet_->currentData().toULongLong(), how, &skipped_);
    } catch (const std::invalid_argument& e) {
        QMessageBox::warning(this, tx("Tabella pivot"), qs(e.what()));
        return;
    }
    QDialog::accept();
}

// ================================================================== actions

namespace tables {
namespace {
quint64 made(Project* p, const Worksheet& from, const QString& name) {
    Worksheet* w = p->addSheet(name);
    w->columns = from.columns;
    w->recalc();
    p->setModified();
    emit p->sheetChanged(w->id);
    return w->id;
}
}  // namespace

quint64 join(Project* p, quint64 a, int keyA, quint64 b, int keyB, const sing::Join& how) {
    const Worksheet &x = *p->sheet(a), &y = *p->sheet(b);
    Worksheet out;
    out.constants = x.constants;  // names already taken
    sing::join(x, keyA, y, keyB, how, out);
    return made(p, out, qs(x.name) + " + " + qs(y.name));
}

quint64 pivot(Project* p, quint64 sheet, const sing::Pivot& how, size_t* skipped) {
    const Worksheet& w = *p->sheet(sheet);
    Worksheet out;
    out.constants = w.constants;
    const size_t left = sing::pivot(w, how, out);
    if (skipped) *skipped = left;
    return made(p, out, tx("Pivot ") + qs(w.name));
}

quint64 copyVisible(Project* p, quint64 sheet) {
    const Worksheet& w = *p->sheet(sheet);
    Worksheet out;
    out.constants = w.constants;
    sing::copyVisible(w, out);
    return made(p, out, qs(w.name) + tx(" filtrato"));
}

void joinAsking(MainWindow& mw) {
    if (mw.project()->sheets.size() < 2) {
        QMessageBox::information(&mw, tx("Unisci due fogli"), tx("Servono almeno due fogli."));
        return;
    }
    const auto* s = mw.activeSheetWindow();
    JoinDialog d(mw.project(), s ? s->sheetId() : 0, &mw);
    if (d.exec() != QDialog::Accepted) return;
    mw.openSheet(d.result());
    mw.status(QString(tx("Righe unite: %1.")).arg(mw.project()->sheet(d.result())->rowCount()));
}

void pivotAsking(MainWindow& mw) {
    if (mw.project()->sheets.empty()) return mw.status(tx("Il progetto non ha fogli."));
    const auto* s = mw.activeSheetWindow();
    PivotDialog d(mw.project(), s ? s->sheetId() : 0, &mw);
    if (d.exec() != QDialog::Accepted) return;
    mw.openSheet(d.result());
    if (d.skipped()) mw.status(QString(tx("Righe non contate, perché senza gruppo: %1.")).arg(d.skipped()));
}
}  // namespace tables
