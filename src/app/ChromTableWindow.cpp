#include "app/ChromTableWindow.h"
#include "app/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <set>

#include "app/CalibrationDialog.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Project.h"
#include "app/Settings.h"

namespace chrom = sing::chrom;

namespace {
constexpr int kInputs = ChromTableWindow::Conc;  // the first columns are written by the user
constexpr int kImplied = Qt::UserRole + 1;       // what an empty cell stands for

QString num(double v, int p = 5) { return std::isfinite(v) ? prefs::inSheet(QString::number(v, 'g', p)) : QString("—"); }

double number(QString t, bool* ok) {
    const double v = t.trimmed().replace(',', '.').replace(QChar(0x2212), '-').toDouble(ok);
    if (!std::isfinite(v)) *ok = false;
    return *ok ? v : NAN;
}

// Shows in grey what an empty cell stands for; the compounds in a list.
class Cells : public QStyledItemDelegate {
public:
    Cells(QObject* parent, std::function<QStringList()> names) : QStyledItemDelegate(parent), names_(std::move(names)) {}
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& o, const QModelIndex& i) const override {
        if (i.column() != ChromTableWindow::Name) return QStyledItemDelegate::createEditor(parent, o, i);
        auto* c = new QComboBox(parent);
        c->setEditable(true);
        c->setInsertPolicy(QComboBox::NoInsert);
        c->addItem("");
        c->addItems(names_());
        return c;
    }

protected:
    void initStyleOption(QStyleOptionViewItem* o, const QModelIndex& i) const override {
        QStyledItemDelegate::initStyleOption(o, i);
        const QString implied = i.data(kImplied).toString();
        if (!o->text.isEmpty() || implied.isEmpty()) return;
        o->text = implied;
        o->features |= QStyleOptionViewItem::HasDisplay;
        o->font.setItalic(true);
        o->palette.setColor(QPalette::Text, theme::tint(QColor(130, 130, 130)));
    }

private:
    std::function<QStringList()> names_;
};
}  // namespace

ChromTableWindow::ChromTableWindow(MainWindow* mw, QWidget* parent) : QWidget(parent), mw_(mw), project_(mw->project()) {
    auto* calBox = new QGroupBox(tx("Taratura"));
    calibration_ = new QComboBox;
    auto* editCal = new QPushButton(tx("Rette e tempi di ritenzione…"));
    auto* cl = new QVBoxLayout(calBox);
    cl->addWidget(calibration_);
    cl->addWidget(editCal);

    auto* kindBox = new QGroupBox(tx("Analisi ").trimmed());
    technique_ = new QComboBox;
    technique_->addItems({tx("Gascromatografia (GC)"), tx("Cromatografia liquida (LC)")});
    mode_ = new QComboBox;
    mode_->addItems({tx("Concentrazioni"), tx("Frazioni molari"), tx("Volumi")});  // as chrom::Output
    signalUnit_ = new QLineEdit;
    signalUnit_->setPlaceholderText(tx("come nella taratura"));
    signalUnit_->setToolTip(tx("Scrivila solo se le aree sono in un'unità diversa da quella della taratura, per esempio mV·s invece di mV·min."));
    timeUnit_ = new QLineEdit;
    timeUnit_->setPlaceholderText(tx("come nella taratura"));
    injected_ = new QLineEdit;
    injected_->setPlaceholderText(tx("facoltativo"));
    injected_->setToolTip(tx("Con il volume iniettato (il loop o la siringa) le percentuali sono sul campione intero; senza, sulla somma dei composti."));
    injectedUnit_ = new QLineEdit("µL");
    injectedUnit_->setMaximumWidth(70);
    auto* inj = new QWidget;
    auto* il = new QHBoxLayout(inj);
    il->setContentsMargins(0, 0, 0, 0);
    il->addWidget(injected_, 1);
    il->addWidget(injectedUnit_);
    form_ = new QFormLayout(kindBox);
    form_->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form_->addRow(tx("Tipologia:"), technique_);
    form_->addRow(tx("Risultato:"), mode_);
    form_->addRow(tx("Unità delle aree:"), signalUnit_);
    form_->addRow(tx("Unità del tempo:"), timeUnit_);
    form_->addRow(tx("Volume iniettato:"), inj);
    internalConc_ = new QLineEdit;
    form_->addRow(tx("Conc. IS") + ":", internalConc_);

    auto* hint = new QLabel(tx("Scrivi le aree o incollale da Excel. Il composto si sceglie per nome, oppure si riconosce dal tempo di ritenzione. "
                               "Il campione serve solo se ne hai più di uno: vuoto è quello della riga sopra."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#555");
    info_ = new QLabel;
    info_->setWordWrap(true);
    info_->setTextFormat(Qt::RichText);
    auto* toSheet = new QPushButton(tx("Crea un foglio con i risultati"));
    toSheet->setStyleSheet("font-weight:bold");
    auto* left = new QWidget;
    auto* ll = new QVBoxLayout(left);
    for (QWidget* w : std::initializer_list<QWidget*>{calBox, kindBox, hint, info_, toSheet}) ll->addWidget(w);
    ll->addStretch(1);
    auto* scroll = new QScrollArea;
    scroll->setWidget(left);
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(340);

    table_ = new QTableWidget(0, Columns);
    table_->verticalHeader()->setDefaultSectionSize(24);
    table_->installEventFilter(this);
    table_->setItemDelegate(new Cells(table_, [this] {
        QStringList n;
        if (const auto* c = calibration())
            for (const auto& k : c->compounds) n << qs(k.name);
        return n;
    }));
    auto* compounds = new QPushButton(tx("Aggiungi i composti della taratura"));
    compounds->setToolTip(tx("Una riga per ogni composto: restano da scrivere le aree"));
    auto* more = new QPushButton(tx("Aggiungi righe"));
    auto* remove = new QPushButton(tx("Elimina le righe selezionate"));
    auto* tb = new QHBoxLayout;
    for (QPushButton* b : {compounds, more, remove}) tb->addWidget(b);
    tb->addStretch(1);
    auto* right = new QWidget;
    auto* rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(table_, 1);
    rl->addLayout(tb);
    auto* split = new QSplitter;
    split->addWidget(scroll);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->addWidget(split);

    connect(calibration_, &QComboBox::activated, this, [this] { setCalibration(calibration_->currentData().toULongLong()); });
    for (QComboBox* c : {technique_, mode_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            if (!loading_) refresh();
        });
    for (QLineEdit* e : {signalUnit_, timeUnit_, injected_, injectedUnit_, internalConc_}) connect(e, &QLineEdit::editingFinished, this, &ChromTableWindow::refresh);
    connect(table_, &QTableWidget::itemChanged, this, [this] {
        if (!loading_) refresh();
    });
    connect(editCal, &QPushButton::clicked, this, [this] {
        CalibrationDialog dlg(project_, calibration_->currentData().toULongLong(), this);
        if (dlg.exec() == QDialog::Accepted) setCalibration(dlg.selected());
    });
    connect(compounds, &QPushButton::clicked, this, &ChromTableWindow::addCompounds);
    connect(more, &QPushButton::clicked, this, [this] { addRows(10); });
    connect(remove, &QPushButton::clicked, this, [this] {
        std::set<int> gone;
        for (const QModelIndex& i : table_->selectionModel()->selectedIndexes()) gone.insert(i.row());
        for (auto it = gone.rbegin(); it != gone.rend(); ++it) table_->removeRow(*it);
        refresh();
    });
    connect(toSheet, &QPushButton::clicked, this, [this] {
        if (const quint64 id = resultsToSheet()) mw_->openSheet(id);
        else mw_->status(tx("Non ci sono ancora valori da scrivere."));
    });
    connect(project_, &Project::calibrationsChanged, this, &ChromTableWindow::fillCalibrations);
    connect(prefs::notifier(), &prefs::Notifier::changed, this, &ChromTableWindow::refresh);

    addRows(15);
    const int widths[] = {120, 150, 110, 110, 130, 80, 110};
    for (int c = 0; c < Columns; ++c) table_->setColumnWidth(c, widths[c]);
    fillCalibrations();
    if (project_->calibrations.size() == 1) setCalibration(project_->calibrations[0].id);
}

// -------------------------------------------------------------------- input

chrom::Output ChromTableWindow::output() const { return static_cast<chrom::Output>(std::clamp(mode_->currentIndex(), 0, 2)); }

const chrom::Calibration* ChromTableWindow::calibration() const {
    const CalibrationSpec* c = project_->calibration(calibration_->currentData().toULongLong());
    return c ? &c->data : nullptr;
}

QString ChromTableWindow::text(int row, int column) const { return table_->item(row, column)->text().trimmed(); }

void ChromTableWindow::fillCalibrations() {
    const bool was = loading_;
    loading_ = true;
    const quint64 cur = calibration_->currentData().toULongLong();
    calibration_->clear();
    calibration_->addItem(tx("Nessuna"), QVariant::fromValue<quint64>(0));
    for (const auto& c : project_->calibrations) calibration_->addItem(c.name, QVariant::fromValue<quint64>(c.id));
    calibration_->setCurrentIndex(std::max(0, calibration_->findData(QVariant::fromValue<quint64>(cur))));
    loading_ = was;
    if (!loading_) refresh();
}

void ChromTableWindow::setCalibration(quint64 id) {
    loading_ = true;
    calibration_->setCurrentIndex(std::max(0, calibration_->findData(QVariant::fromValue<quint64>(id))));
    if (const auto* c = calibration(); c && !c->compounds.empty()) {
        const sing::Dim litre = sing::parseUnit("L").unit.dim;
        const bool volumes = std::all_of(c->compounds.begin(), c->compounds.end(), [&](const auto& k) { return sing::parseUnit(k.concUnit).unit.dim == litre; });
        if (volumes && output() == chrom::Output::Concentrations) mode_->setCurrentIndex(static_cast<int>(chrom::Output::Volumes));
        if (!volumes && output() == chrom::Output::Volumes) mode_->setCurrentIndex(static_cast<int>(chrom::Output::Concentrations));
    }
    loading_ = false;
    refresh();
}

void ChromTableWindow::setMode(chrom::Technique t, chrom::Output o) {
    loading_ = true;
    technique_->setCurrentIndex(t == chrom::Technique::Liquid ? 1 : 0);
    mode_->setCurrentIndex(static_cast<int>(o));
    loading_ = false;
    refresh();
}

void ChromTableWindow::setInjected(const QString& value, const QString& unit) {
    injected_->setText(value);
    injectedUnit_->setText(unit);
    refresh();
}

void ChromTableWindow::setCell(int row, int column, const QString& t) {
    if (row >= table_->rowCount()) addRows(row - table_->rowCount() + 5);
    table_->item(row, column)->setText(t);
}

void ChromTableWindow::addRows(int n) {
    const bool was = loading_;
    loading_ = true;
    for (int i = 0; i < n; ++i) {
        const int r = table_->rowCount();
        table_->insertRow(r);
        for (int c = 0; c < Columns; ++c) {
            auto* it = new QTableWidgetItem;
            if (c >= Signal) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (c >= kInputs) {
                it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                it->setBackground(theme::tint(QColor(246, 247, 249)));
            }
            table_->setItem(r, c, it);
        }
    }
    loading_ = was;
}

void ChromTableWindow::addCompounds() {
    const auto* c = calibration();
    if (!c || c->compounds.empty()) return mw_->status(tx("Scegli prima una taratura."));
    int r = table_->rowCount();
    auto empty = [&](int row) {
        for (int k = 0; k < kInputs; ++k)
            if (!text(row, k).isEmpty()) return false;
        return true;
    };
    while (r > 0 && empty(r - 1)) --r;
    const int n = static_cast<int>(c->compounds.size());
    if (r + n > table_->rowCount()) addRows(r + n - table_->rowCount());
    loading_ = true;
    for (int k = 0; k < n; ++k) table_->item(r + k, Name)->setText(qs(c->compounds[static_cast<size_t>(k)].name));
    loading_ = false;
    refresh();
    table_->setCurrentCell(r, Signal);
}

void ChromTableWindow::paste(const QString& what, int row, int column) {
    QString t = what;
    while (t.endsWith('\n') || t.endsWith('\r')) t.chop(1);
    if (t.isEmpty() || column >= kInputs) return;
    QStringList lines = t.split('\n');
    // a first line without numbers over lines that have them: the titles
    auto numbers = [](const QString& l) {
        const QStringList cells = l.split('\t');
        return std::any_of(cells.begin(), cells.end(), [](const QString& c) {
            bool ok = false;
            number(c, &ok);
            return ok;
        });
    };
    if (lines.size() > 1 && !numbers(lines[0]) && numbers(lines[1])) lines.removeFirst();
    if (const int need = row + static_cast<int>(lines.size()) - table_->rowCount(); need > 0) addRows(need);
    loading_ = true;
    for (int i = 0; i < lines.size(); ++i) {
        const QStringList cells = lines[i].split('\t');
        for (int j = 0; j < cells.size() && column + j < kInputs; ++j) table_->item(row + i, column + j)->setText(cells[j].trimmed());
    }
    loading_ = false;
    refresh();
}

void ChromTableWindow::copy() const {
    const auto ranges = table_->selectedRanges();
    if (ranges.isEmpty()) return;
    int top = ranges[0].topRow(), bottom = ranges[0].bottomRow(), a = ranges[0].leftColumn(), b = ranges[0].rightColumn();
    for (const auto& r : ranges) {
        top = std::min(top, r.topRow());
        bottom = std::max(bottom, r.bottomRow());
        a = std::min(a, r.leftColumn());
        b = std::max(b, r.rightColumn());
    }
    QStringList lines;
    for (int r = top; r <= bottom; ++r) {
        QStringList cells;
        for (int c = a; c <= b; ++c) {
            const QTableWidgetItem* it = table_->item(r, c);
            cells << (!it->isSelected() ? QString() : it->text().isEmpty() ? it->data(kImplied).toString() : it->text());
        }
        lines << cells.join('\t');
    }
    QApplication::clipboard()->setText(lines.join('\n'));
}

bool ChromTableWindow::eventFilter(QObject* o, QEvent* e) {
    if (o == table_ && e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        if (k->matches(QKeySequence::Copy)) {
            copy();
            return true;
        }
        if (k->matches(QKeySequence::Paste)) {
            paste(QApplication::clipboard()->text(), std::max(0, table_->currentRow()), std::max(0, table_->currentColumn()));
            return true;
        }
        if (k->key() == Qt::Key_Delete || k->key() == Qt::Key_Backspace) {
            loading_ = true;
            for (const QModelIndex& i : table_->selectionModel()->selectedIndexes())
                if (i.column() < kInputs) table_->item(i.row(), i.column())->setText("");
            loading_ = false;
            refresh();
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}

// ------------------------------------------------------------------ results

void ChromTableWindow::refresh() {
    if (loading_) return;
    loading_ = true;
    rows_.clear();
    QStringList notes;
    auto once = [&](const QString& n) {
        if (!n.isEmpty() && !notes.contains(n)) notes << n;
    };
    const chrom::Calibration* cal = calibration();
    const bool volumes = output() == chrom::Output::Volumes;
    form_->setRowVisible(4, volumes);
    quantities::internalField(form_, internalConc_, cal);

    // ---- what is written
    const QColor wrong = theme::tint(QColor(198, 40, 40));
    QString sample;
    std::vector<int> chosen;
    int unnamed = 0;
    for (int r = 0; r < table_->rowCount(); ++r) {
        bool any = false;
        for (int c = 0; c < Columns; ++c) {
            QTableWidgetItem* it = table_->item(r, c);
            if (c < kInputs) any = any || !it->text().trimmed().isEmpty();
            else it->setText("");
            if (c == Conc) it->setBackground(theme::tint(QColor(246, 247, 249)));
            it->setData(kImplied, {});
            it->setForeground(QBrush());
            it->setToolTip("");
        }
        if (!any) continue;
        if (!text(r, Sample).isEmpty()) sample = text(r, Sample);
        else table_->item(r, Sample)->setData(kImplied, sample);
        Row row{r, sample, {}, NAN, NAN, NAN, {}, {}};
        bool bad = false;
        for (int c : {Signal, Time}) {
            if (text(r, c).isEmpty()) continue;
            bool ok = false;
            (c == Time ? row.time : row.signal) = number(text(r, c), &ok);
            if (ok) continue;
            bad = true;
            table_->item(r, c)->setForeground(wrong);
            table_->item(r, c)->setToolTip(tx("Non è un numero"));
            once(QString(tx("Riga %1: «%2» non è un numero.")).arg(r + 1).arg(text(r, c)));
        }
        int k = chrom::kAuto;
        if (const QString name = text(r, Name); !name.isEmpty() && cal) {
            k = chrom::kNobody;
            for (const bool exact : {false, true})  // an exact name wins
                for (size_t i = 0; i < cal->compounds.size(); ++i)
                    if (name.compare(qs(cal->compounds[i].name), exact ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0) k = static_cast<int>(i);
            if (k == chrom::kNobody) {
                table_->item(r, Name)->setForeground(wrong);
                table_->item(r, Name)->setToolTip(tx("Non è nella taratura"));
                once(QString(tx("«%1» non è nella taratura.")).arg(name));
            }
        }
        if (bad || !std::isfinite(row.signal)) continue;  // its area is still to be written
        rows_.push_back(row);
        chosen.push_back(k);
    }

    // ---- quantities, sample by sample
    const QString su = signalUnit_->text().trimmed(), tu = timeUnit_->text().trimmed();
    const auto sp = sing::parseUnit(ss(su)), tp = sing::parseUnit(tu.isEmpty() && cal ? cal->timeUnit : ss(tu));
    if (!sp.ok) once(tx("Unità del segnale non riconosciuta: ") + qs(sp.error));
    if (!tp.ok) once(tx("Unità del tempo non riconosciuta: ") + qs(tp.error));
    else if (!tp.unit.isPlain() && !tp.unit.compatible(sing::parseUnit("s").unit)) once(tx("L'asse del tempo non è in un'unità di tempo."));
    if (cal && sp.ok && tp.ok) {
        chrom::Calibration used = *cal;
        for (auto& k : used.compounds)
            if (su.isEmpty()) k.signalUnit.clear();  // the numbers are already in its unit
        double whole = NAN;
        bool badVolume = false;
        if (volumes && !injected_->text().trimmed().isEmpty()) {
            bool ok = false;
            const double v = number(injected_->text(), &ok);
            const auto u = sing::parseUnit(ss(injectedUnit_->text().trimmed()));
            if (ok && v > 0 && u.ok && u.unit.dim == sing::parseUnit("L").unit.dim) whole = u.unit.toSI(v);
            else {
                badVolume = true;
                once(tx("Il volume iniettato non è valido: serve un numero maggiore di zero con un'unità di volume."));
            }
        }
        std::vector<QString> samples;
        for (const Row& r : rows_)
            if (std::find(samples.begin(), samples.end(), r.sample) == samples.end()) samples.push_back(r.sample);
        std::vector<chrom::Quantity> every;
        for (const QString& s : samples) {
            std::vector<size_t> mine;
            std::vector<chrom::Peak> peaks;
            std::vector<int> who;
            std::set<int> named;
            for (size_t i = 0; i < rows_.size(); ++i) {
                if (rows_[i].sample != s) continue;
                mine.push_back(i);
                chrom::Peak p;
                p.time = rows_[i].time;
                p.area = p.height = rows_[i].signal;
                peaks.push_back(p);
                who.push_back(chosen[i]);
                if (chosen[i] >= 0 && !named.insert(chosen[i]).second)
                    once(QString(s.isEmpty() ? tx("%1 compare più volte: se sono campioni diversi, scrivi il nome del campione.")
                                             : tx("%1 compare più volte nello stesso campione.")).arg(qs(cal->compounds[static_cast<size_t>(chosen[i])].name)));
            }
            const auto q = chrom::quantify(peaks, tp.unit, used.height ? sp.unit : sp.unit / tp.unit, used, who, quantities::internalConc(internalConc_));
            every.insert(every.end(), q.begin(), q.end());
            std::string err;
            std::vector<double> f(q.size(), NAN);
            if (volumes && !badVolume) f = chrom::volumeFractions(q, used, whole, &err);
            if (output() == chrom::Output::MoleFractions)
                f = chrom::moleFractions(q, used, technique_->currentIndex() == 1 ? chrom::Technique::Liquid : chrom::Technique::Gas, &err);
            once(qs(err));
            if (volumes && std::accumulate(f.begin(), f.end(), 0.0, [](double a, double b) { return std::isfinite(b) ? a + b : a; }) > 1.0001)
                once(tx("La somma dei volumi supera il volume iniettato."));
            for (size_t i = 0; i < mine.size(); ++i) {
                Row& r = rows_[mine[i]];
                r.q = q[i];
                r.fraction = f[i];
                unnamed += q[i].compound < 0;
                if (q[i].compound < 0) continue;
                const chrom::Compound& k = cal->compounds[static_cast<size_t>(q[i].compound)];
                r.compound = qs(k.name);
                r.unit = qs(sing::parseUnit(k.concUnit).unit.pretty());
                if (output() == chrom::Output::Concentrations && sing::parseUnit(k.concUnit).unit.dim == sing::parseUnit("L").unit.dim)
                    once(tx("La taratura è in volume: scegli «Volumi» come risultato."));
            }
        }
        if (unnamed) once(QString(output() == chrom::Output::Concentrations || std::isfinite(whole) ? tx("Righe senza composto: %1.")
                                                                                                  : tx("Righe senza composto, escluse dalla somma: %1.")).arg(unnamed));
        quantities::remarks(every, *cal, notes);
    } else if (!cal) {
        once(tx("Scegli una taratura per avere i composti e le concentrazioni."));
    }

    // ---- the table: one unit goes to the title, several beside their numbers
    std::set<QString> units;
    for (const Row& r : rows_)
        if (std::isfinite(r.q.conc)) units.insert(r.unit);
    const bool one = units.size() == 1;
    for (const Row& r : rows_) {
        auto item = [&](int c) { return table_->item(r.row, c); };
        if (text(r.row, Name).isEmpty() && !r.compound.isEmpty()) item(Name)->setData(kImplied, r.compound);
        const bool have = std::isfinite(r.q.conc);
        item(Conc)->setText(num(r.q.conc) + (have && !one ? " " + r.unit : QString()));
        if (have && r.q.seConc > 0) item(Err)->setText(num(r.q.seConc, 2));
        if (std::isfinite(r.fraction)) item(Frac)->setText(num(100 * r.fraction, 4));
        quantities::show(item(Conc), r.q);
    }
    auto head = [](const QString& n, const QString& u) { return u.isEmpty() ? n : n + "\n(" + u + ")"; };
    QString shownSignal = su;
    if (su.isEmpty() && cal) {
        std::set<std::string> all;
        for (const auto& k : cal->compounds) all.insert(k.signalUnit);
        if (all.size() == 1) shownSignal = qs(*all.begin());
    }
    table_->setHorizontalHeaderLabels({tx("Campione"), tx("Composto"), head(cal && cal->height ? tx("Altezza") : tx("Area"), shownSignal),
                                       head(tx("t ritenzione"), tu.isEmpty() && cal ? qs(cal->timeUnit) : tu),
                                       head(volumes ? tx("Volume") : tx("Concentrazione"), one ? *units.begin() : QString()), "±",
                                       volumes ? tx("% in volume") + "\n" + (injected_->text().trimmed().isEmpty() ? tx("(sulla somma)") : tx("(sull'iniettato)"))
                                               : tx("Frazione") + "\n" + tx("molare (%)")});
    table_->setColumnHidden(Frac, output() == chrom::Output::Concentrations);
    for (QString& n : notes) n = n.toHtmlEscaped();
    info_->setText(notes.isEmpty() ? QString() : "<span style='color:#a60'>" + notes.join("<br>") + "</span>");
    loading_ = false;
    mw_->analysisTouched(this);
}

quint64 ChromTableWindow::resultsToSheet() {
    setFocus();  // ends the cell being written
    if (rows_.empty()) return 0;
    const bool volumes = output() == chrom::Output::Volumes, frac = output() != chrom::Output::Concentrations;
    const chrom::Calibration* cal = calibration();
    const QString tu = !timeUnit_->text().trimmed().isEmpty() || !cal ? timeUnit_->text().trimmed() : qs(cal->timeUnit);
    QString su = signalUnit_->text().trimmed();
    if (su.isEmpty() && cal) {
        std::set<std::string> all;
        for (const auto& k : cal->compounds) all.insert(k.signalUnit);
        if (all.size() == 1) su = qs(*all.begin());
    }
    QString cu;
    for (const Row& r : rows_)
        if (std::isfinite(r.q.conc) && cu.isEmpty()) cu = r.unit;
    sing::Worksheet* w = project_->addSheet(volumes ? tx("Volumi cromatografia") : tx("Risultati cromatografia"));
    using R = sing::ColumnRole;
    auto column = [&](R role, const QString& name, const QString& unit, bool words = false) {
        sing::Column& c = w->addColumn(role, ss(name), ss(unit));
        c.unitAuto = false;
        if (words) c.kind = sing::ColumnKind::Text;
    };
    column(R::Label, tx("Campione"), "", true);
    column(R::Label, tx("Composto"), "", true);
    column(R::X, tx("t ritenzione"), tu);
    column(R::Y, cal && cal->height ? tx("Altezza") : tx("Area"), su);
    column(R::Y, volumes ? tx("Volume") : tx("Concentrazione"), cu);
    column(R::YErr, tx("Errore"), cu);
    column(R::Label, volumes ? tx("Unità del volume") : tx("Unità conc."), "", true);
    if (frac) column(R::Y, volumes ? tx("Frazione in volume") : tx("Frazione molare"), "%");
    column(R::Label, tx("Nota"), "", true);
    project_->beginEdit(w->id);
    auto& c = w->columns;
    const sing::Unit to = sing::parseUnit(ss(cu)).unit;
    for (size_t i = 0; i < rows_.size(); ++i) {
        const Row& r = rows_[i];
        c[0].setText(i, ss(r.sample));
        c[1].setText(i, ss(r.compound.isEmpty() ? text(r.row, Name) : r.compound));
        if (std::isfinite(r.time)) c[2].setValue(i, r.time);
        c[3].setValue(i, r.signal);
        if (std::isfinite(r.q.conc)) {
            // another quantity than the column's keeps its own number: the unit is written beside
            const sing::Unit from = sing::parseUnit(ss(r.unit)).unit;
            if (from.compatible(to)) {
                c[4].setValue(i, sing::convertValue(r.q.conc, from, to));
                if (r.q.seConc > 0) c[5].setValue(i, sing::convertValue(r.q.seConc, from, to));
                c[6].setText(i, ss(cu));
            } else {
                c[6].setText(i, ss(num(r.q.conc) + " " + r.unit));
            }
        }
        if (const QString n = quantities::note(r.q); !n.isEmpty()) c.back().setText(i, ss(n));
        if (frac && std::isfinite(r.fraction)) c[7].setValue(i, 100 * r.fraction);
    }
    project_->endEdit(w->id);
    return w->id;
}

// -------------------------------------------------------------------- state

QJsonObject ChromTableWindow::state() {
    QJsonArray rows;
    int last = -1;
    for (int r = 0; r < table_->rowCount(); ++r) {
        QJsonArray cells;
        for (int c = 0; c < kInputs; ++c) {
            cells.append(text(r, c));
            if (!text(r, c).isEmpty()) last = r;
        }
        rows.append(cells);
    }
    while (rows.size() > last + 1) rows.removeLast();
    return {{"sheet", "0"},
            {"rows", rows},
            {"liquid", technique_->currentIndex() == 1},
            {"output", mode_->currentIndex()},
            {"signalUnit", signalUnit_->text()},
            {"timeUnit", timeUnit_->text()},
            {"injected", injected_->text()},
            {"injectedUnit", injectedUnit_->text()},
            {"internalConc", internalConc_->text()},
            {"calibration", QString::number(calibration_->currentData().toULongLong())}};
}

void ChromTableWindow::restore(const QJsonObject& o) {
    loading_ = true;
    technique_->setCurrentIndex(o["liquid"].toBool() ? 1 : 0);
    mode_->setCurrentIndex(std::clamp(o["output"].toInt(), 0, 2));
    signalUnit_->setText(o["signalUnit"].toString());
    timeUnit_->setText(o["timeUnit"].toString());
    injected_->setText(o["injected"].toString());
    injectedUnit_->setText(o["injectedUnit"].toString("µL"));
    internalConc_->setText(o["internalConc"].toString());
    calibration_->setCurrentIndex(std::max(0, calibration_->findData(QVariant::fromValue<quint64>(o["calibration"].toString().toULongLong()))));
    const QJsonArray rows = o["rows"].toArray();
    table_->setRowCount(0);
    addRows(std::max<int>(15, static_cast<int>(rows.size()) + 5));
    for (int r = 0; r < rows.size(); ++r)
        for (int c = 0; c < kInputs; ++c) table_->item(r, c)->setText(rows[r].toArray()[c].toString());
    loading_ = false;
    refresh();
}

QString ChromTableWindow::debugState() const {
    QString s;
    QTextStream o(&s);
    o << "table; " << technique_->currentText() << ", " << mode_->currentText() << "; units \"" << signalUnit_->text() << "\", \"" << timeUnit_->text()
      << "\"; injected \"" << injected_->text() << "\" [" << injectedUnit_->text() << "]; calibration \"" << calibration_->currentText() << "\"";
    for (const Row& r : rows_)
        o << "\nrow " << r.row + 1 << " \"" << r.sample << "\" \"" << r.compound << "\" t " << r.time << " signal " << r.signal << " conc " << r.q.conc << " "
          << r.unit << " fraction " << r.fraction << " " << qs(r.q.error);
    return s;
}
