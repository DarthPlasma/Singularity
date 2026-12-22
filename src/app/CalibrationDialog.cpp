#include "app/CalibrationDialog.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QScreen>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "app/CalibrationLineDialog.h"
#include "app/Lang.h"
#include "app/Settings.h"

namespace chrom = sing::chrom;

namespace {
QString cellNumber(double v) { return std::isfinite(v) ? prefs::inSheet(QString::number(v, 'g', 10)) : QString(); }
// The standards stay with their row, on its first cell.
constexpr int kStandards = Qt::UserRole + 1, kThroughZero = Qt::UserRole + 2;
}  // namespace

CalibrationDialog::CalibrationDialog(Project* p, quint64 selected, QWidget* parent) : QDialog(parent), project_(p), list_(p->calibrations) {
    setWindowTitle(tx("Tarature"));
    resize(std::min(1400, screen()->availableGeometry().width() - 40), 560);
    which_ = new QComboBox;
    which_->setMinimumWidth(220);
    auto button = [this](const QString& t, auto f, bool needOne) {
        auto* b = new QPushButton(t);
        b->setAutoDefault(false);
        connect(b, &QPushButton::clicked, this, f);
        if (needOne) needOne_.push_back(b);
        return b;
    };
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tx("Taratura:")));
    top->addWidget(which_, 1);
    top->addWidget(button(tx("Nuova"), [this] {
        store();
        CalibrationSpec c;
        c.id = sing::newObjectId();
        c.name = freeName(tx("Taratura"));
        list_.push_back(c);
        fillList();
        showCalibration(static_cast<int>(list_.size()) - 1);
    }, false));
    top->addWidget(button(tx("Duplica"), [this] {
        store();
        CalibrationSpec c = list_[static_cast<size_t>(current_)];
        c.id = sing::newObjectId();
        c.name = freeName(c.name);
        list_.push_back(c);
        fillList();
        showCalibration(static_cast<int>(list_.size()) - 1);
    }, true));
    top->addWidget(button(tx("Rinomina…"), [this] {
        bool ok = false;
        const QString n = QInputDialog::getText(this, tx("Rinomina"), tx("Nome:"), QLineEdit::Normal, list_[static_cast<size_t>(current_)].name, &ok).trimmed();
        if (!ok || n.isEmpty()) return;
        store();
        list_[static_cast<size_t>(current_)].name = n;
        const int k = current_;
        fillList();
        showCalibration(k);
    }, true));
    top->addWidget(button(tx("Elimina"), [this] {
        if (QMessageBox::question(this, tx("Tarature"), QString(tx("Eliminare «%1»?")).arg(list_[static_cast<size_t>(current_)].name)) != QMessageBox::Yes) return;
        list_.erase(list_.begin() + current_);
        current_ = -1;
        fillList();
        showCalibration(list_.empty() ? -1 : 0);
    }, true));
    top->addSpacing(16);
    top->addWidget(button(tx("Da file…"), [this] {
        QSettings st;
        const QString path = QFileDialog::getOpenFileName(this, tx("Tarature"), st.value("exportDir").toString(), tx("Tarature di Singularity (*.sgcal)"));
        if (path.isEmpty()) return;
        QFile f(path);
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
        if (o["format"].toString() != "singularity-calibration") {
            QMessageBox::warning(this, tx("Tarature"), tx("Il file non contiene una taratura di Singularity."));
            return;
        }
        store();
        CalibrationSpec c = calibrationFromJson(o);
        c.id = sing::newObjectId();
        c.name = freeName(c.name.isEmpty() ? QFileInfo(path).completeBaseName() : c.name);
        list_.push_back(c);
        fillList();
        showCalibration(static_cast<int>(list_.size()) - 1);
    }, false));
    top->addWidget(button(tx("Su file…"), [this] {
        store();
        QSettings st;
        const CalibrationSpec& c = list_[static_cast<size_t>(current_)];
        QString path = QFileDialog::getSaveFileName(this, tx("Tarature"), st.value("exportDir").toString() + "/" + c.name + ".sgcal",
                                                    tx("Tarature di Singularity (*.sgcal)"));
        if (path.isEmpty()) return;
        QJsonObject o = toJson(c);
        o["format"] = "singularity-calibration";
        QFile f(path);
        const QByteArray data = QJsonDocument(o).toJson();
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) QMessageBox::warning(this, tx("Tarature"), tx("Impossibile scrivere ") + path);
    }, true));

    timeUnit_ = new QLineEdit;
    timeUnit_->setMaximumWidth(70);
    signal_ = new QComboBox;
    signal_->addItems({tx("Area del picco"), tx("Altezza del picco")});
    form_ = new QComboBox;
    form_->addItem("");
    form_->addItem("");
    auto* opts = new QHBoxLayout;
    opts->addWidget(new QLabel(tx("Unità del tempo:")));
    opts->addWidget(timeUnit_);
    opts->addSpacing(16);
    opts->addWidget(new QLabel(tx("Segnale tarato:")));
    opts->addWidget(signal_);
    opts->addSpacing(16);
    opts->addWidget(new QLabel(tx("Retta:")));
    opts->addWidget(form_);
    opts->addStretch(1);

    table_ = new QTableWidget(0, Columns);
    table_->horizontalHeader()->setSectionResizeMode(Line, QHeaderView::Stretch);
    table_->horizontalHeader()->moveSection(Standards, 1);  // beside the name, always in sight
    table_->verticalHeader()->setDefaultSectionSize(24);
    table_->installEventFilter(this);
    formula_ = new QLabel(tx("Basta scrivere composto, tempo di ritenzione, pendenza e unità: il resto è facoltativo. La pendenza si può calcolare dagli standard con il pulsante della riga. Si possono incollare righe da Excel."));
    formula_->setWordWrap(true);
    formula_->setStyleSheet("color:#555");
    auto* rowsLay = new QHBoxLayout;
    rowsLay->addWidget(button(tx("Aggiungi righe"), [this] { addRows(5); }, true));
    rowsLay->addWidget(button(tx("Elimina le righe selezionate"), [this] {
        std::set<int> rows;
        for (const QModelIndex& i : table_->selectionModel()->selectedIndexes()) rows.insert(i.row());
        for (auto it = rows.rbegin(); it != rows.rend(); ++it) table_->removeRow(*it);
        if (table_->rowCount() < 5) addRows(5 - table_->rowCount());
    }, true));
    rowsLay->addWidget(formula_, 1);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    for (QAbstractButton* b : bb->buttons())
        if (auto* pb = qobject_cast<QPushButton*>(b)) pb->setAutoDefault(false), pb->setDefault(false);  // Enter belongs to the table
    connect(bb, &QDialogButtonBox::accepted, this, &CalibrationDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addLayout(opts);
    lay->addWidget(table_, 1);
    lay->addLayout(rowsLay);
    lay->addWidget(bb);

    connect(which_, &QComboBox::activated, this, [this](int i) {
        store();
        showCalibration(i);
    });
    connect(table_, &QTableWidget::itemChanged, this, [this] {
        if (!loading_) refreshLines();
    });
    connect(timeUnit_, &QLineEdit::textChanged, this, [this] { refreshLines(); });
    connect(signal_, &QComboBox::currentIndexChanged, this, [this] { refreshLines(); });
    connect(form_, &QComboBox::currentIndexChanged, this, [this] {
        if (loading_) return;
        // the lines computed here follow the form chosen
        chrom::Calibration c;
        c.inverse = form_->currentIndex() == 1;
        for (int r = 0; r < table_->rowCount(); ++r) {
            chrom::Compound k = compoundAt(r, nullptr);
            if (k.standards.empty()) continue;
            try {
                chrom::fitLine(c, k);
                writeLine(r, k);
            } catch (const std::invalid_argument&) {  // the line stays, to be looked at
            }
        }
        refreshLines();
    });

    if (list_.empty()) {
        CalibrationSpec c;
        c.id = sing::newObjectId();
        c.name = freeName(tx("Taratura"));
        list_.push_back(c);
    }
    fillList();
    int k = 0;
    for (size_t i = 0; i < list_.size(); ++i)
        if (list_[i].id == selected) k = static_cast<int>(i);
    showCalibration(k);
}

quint64 CalibrationDialog::selected() const { return current_ >= 0 ? list_[static_cast<size_t>(current_)].id : 0; }

QString CalibrationDialog::freeName(const QString& base) const {
    auto used = [&](const QString& n) { return std::any_of(list_.begin(), list_.end(), [&](const auto& c) { return c.name == n; }); };
    if (!used(base)) return base;
    for (int k = 2;; ++k)
        if (const QString n = QString("%1 (%2)").arg(base).arg(k); !used(n)) return n;
}

void CalibrationDialog::fillList() {
    which_->clear();
    for (const auto& c : list_) which_->addItem(c.name);
}

void CalibrationDialog::addRows(int n) {
    loading_ = true;
    for (int i = 0; i < n; ++i) {
        const int r = table_->rowCount();
        table_->insertRow(r);
        for (int c = 0; c < Columns; ++c) table_->setItem(r, c, new QTableWidgetItem);
        table_->item(r, Line)->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table_->item(r, Standards)->setFlags(Qt::NoItemFlags);  // Tab goes past it
        auto* b = new QToolButton;
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        b->setToolTip(tx("La retta calcolata dagli standard, anche forzata per lo zero"));
        connect(b, &QToolButton::clicked, this, [this, b] {
            for (int row = 0; row < table_->rowCount(); ++row)
                if (table_->cellWidget(row, Standards) == b) return editLine(row);
        });
        table_->setCellWidget(r, Standards, b);
    }
    loading_ = false;
}

void CalibrationDialog::showCalibration(int index) {
    loading_ = true;
    current_ = index;
    for (QPushButton* b : needOne_) b->setEnabled(index >= 0);
    for (QWidget* w : std::initializer_list<QWidget*>{which_, table_, timeUnit_, signal_, form_}) w->setEnabled(index >= 0);
    table_->setRowCount(0);
    if (index >= 0) {
        const chrom::Calibration& c = list_[static_cast<size_t>(index)].data;
        which_->setCurrentIndex(index);
        timeUnit_->setText(qs(c.timeUnit));
        signal_->setCurrentIndex(c.height ? 1 : 0);
        form_->setCurrentIndex(c.inverse ? 1 : 0);
        addRows(std::max<int>(12, static_cast<int>(c.compounds.size()) + 3));
        loading_ = true;
        for (size_t r = 0; r < c.compounds.size(); ++r) {
            const chrom::Compound& k = c.compounds[r];
            const QString cells[] = {qs(k.name), cellNumber(k.time), cellNumber(k.window), cellNumber(k.slope),
                                     k.seSlope != 0 ? cellNumber(k.seSlope) : QString(), cellNumber(k.intercept),
                                     k.seIntercept != 0 ? cellNumber(k.seIntercept) : QString(), qs(k.signalUnit), qs(k.concUnit),
                                     cellNumber(k.cMin), cellNumber(k.cMax), cellNumber(k.molarMass)};
            for (int col = 0; col < Line; ++col) table_->item(static_cast<int>(r), col)->setText(cells[col]);
            setStandards(static_cast<int>(r), k);
        }
    }
    loading_ = false;
    refreshLines();
    table_->resizeColumnsToContents();
    table_->horizontalHeader()->setSectionResizeMode(Line, QHeaderView::Stretch);
    table_->setColumnWidth(Name, std::max(120, table_->columnWidth(Name)));
    table_->setColumnWidth(Standards, fontMetrics().horizontalAdvance(tx("Inserisci retta di taratura")) + 20);
}

bool CalibrationDialog::emptyRow(int row) const {
    for (int c = 0; c < Line; ++c)
        if (!table_->item(row, c)->text().trimmed().isEmpty()) return false;
    return true;
}

chrom::Compound CalibrationDialog::compoundAt(int row, QString* err) const {
    chrom::Compound k;
    auto text = [&](int c) { return table_->item(row, c)->text().trimmed(); };
    auto number = [&](int c, double none) {
        QString t = text(c);
        if (t.isEmpty()) return none;
        bool ok = false;
        const double v = t.replace(',', '.').replace(QChar(0x2212), '-').toDouble(&ok);
        if ((!ok || !std::isfinite(v)) && err && err->isEmpty())
            *err = QString(tx("«%1» non è un numero (%2)")).arg(text(c), table_->horizontalHeaderItem(c)->text().simplified());
        return ok ? v : none;
    };
    k.name = ss(text(Name));
    k.time = number(Time, NAN);
    k.window = number(Window, NAN);
    k.slope = number(Slope, NAN);
    k.seSlope = std::fabs(number(SlopeErr, 0));
    k.intercept = number(Intercept, 0);
    k.seIntercept = std::fabs(number(InterceptErr, 0));
    k.signalUnit = ss(text(SignalUnit));
    k.concUnit = ss(text(ConcUnit));
    k.cMin = number(Min, NAN);
    k.cMax = number(Max, NAN);
    k.molarMass = number(MolarMass, NAN);
    for (const QVariant& v : table_->item(row, Name)->data(kStandards).toList()) k.standards.push_back({v.toPointF().x(), v.toPointF().y()});
    k.throughZero = table_->item(row, Name)->data(kThroughZero).toBool();
    return k;
}

void CalibrationDialog::store() {
    if (current_ < 0) return;
    chrom::Calibration& c = list_[static_cast<size_t>(current_)].data;
    c.timeUnit = ss(timeUnit_->text().trimmed());
    c.height = signal_->currentIndex() == 1;
    c.inverse = form_->currentIndex() == 1;
    c.compounds.clear();
    for (int r = 0; r < table_->rowCount(); ++r)
        if (!emptyRow(r)) c.compounds.push_back(compoundAt(r, nullptr));
}

void CalibrationDialog::refreshLines() {
    if (loading_) return;
    loading_ = true;
    const bool height = signal_->currentIndex() == 1, inverse = form_->currentIndex() == 1;
    const QString s = height ? tx("Altezza") : tx("Area"), t = timeUnit_->text().trimmed();
    form_->setItemText(0, s + " = m · C + q");
    form_->setItemText(1, "C = m · " + s + " + q");
    const QString heads[] = {tx("Composto"), tx("t ritenzione") + "\n(" + t + ")", tx("Tolleranza ±") + "\n(" + t + ")", tx("Pendenza") + "\nm",
                             tx("Errore di m") + "\n±", tx("Intercetta") + "\nq", tx("Errore di q") + "\n±",
                             (height ? tx("Unità dell'altezza") : tx("Unità dell'area")), tx("Unità di C\n(conc. o volume)"),
                             tx("Da") + "\n" + tx("(tarato)"), tx("A") + "\n" + tx("(tarato)"), tx("Massa molare") + "\n(g/mol)", tx("Retta con le unità"), tx("Standard")};
    for (int c = 0; c < Columns; ++c) table_->setHorizontalHeaderItem(c, new QTableWidgetItem(heads[c]));
    table_->horizontalHeaderItem(Window)->setToolTip(tx("Quanto il picco può distare dal tempo di ritenzione. Vuota: 2 % del tempo."));
    table_->horizontalHeaderItem(SignalUnit)->setToolTip(tx("Per esempio mV·min o mV·s. Vuota: la stessa del cromatogramma."));
    table_->horizontalHeaderItem(ConcUnit)->setToolTip(tx("Per esempio ppm, %, mol/L, mg/L; µL (o uL) per le tarature in volume"));
    table_->horizontalHeaderItem(MolarMass)->setToolTip(tx("Serve solo per le frazioni molari da concentrazioni in massa"));
    chrom::Calibration c;
    c.timeUnit = ss(t);
    c.height = height;
    c.inverse = inverse;
    for (int r = 0; r < table_->rowCount(); ++r) {
        QTableWidgetItem* it = table_->item(r, Line);
        QString err, text;
        if (!emptyRow(r)) {
            const chrom::Compound k = compoundAt(r, &err);
            if (err.isEmpty()) err = qs(chrom::check(c, k));
            if (err.isEmpty()) text = prefs::inSheet(qs(chrom::lineText(c, k)));
        }
        it->setText(err.isEmpty() ? text : err);
        it->setForeground(err.isEmpty() ? QColor(60, 60, 60) : QColor(198, 40, 40));
        it->setToolTip(it->text());
        if (emptyRow(r)) setStandards(r, {});  // a row cleared is a new one
        const auto points = table_->item(r, Name)->data(kStandards).toList().size();
        if (auto* b = qobject_cast<QToolButton*>(table_->cellWidget(r, Standards)))
            b->setText(points ? QString(tx("Modifica retta (punti: %1)")).arg(points) : tx("Inserisci retta di taratura"));
    }
    loading_ = false;
}

void CalibrationDialog::setStandards(int row, const chrom::Compound& k) {
    QVariantList points;
    for (const chrom::Standard& s : k.standards) points << QPointF(s.conc, s.signal);
    table_->item(row, Name)->setData(kStandards, points);
    table_->item(row, Name)->setData(kThroughZero, k.throughZero);
}

void CalibrationDialog::writeLine(int row, const chrom::Compound& k) {
    const bool was = loading_;
    loading_ = true;
    auto put = [&](int c, double v, int digits = 7) {
        const bool none = digits < 7 && v == 0;  // no error
        table_->item(row, c)->setText(none || !std::isfinite(v) ? QString() : prefs::inSheet(QString::number(v, 'g', digits)));
    };
    put(Slope, k.slope);
    put(SlopeErr, k.seSlope, 3);
    put(Intercept, k.intercept);
    put(InterceptErr, k.seIntercept, 3);
    put(Min, k.cMin);
    put(Max, k.cMax);
    loading_ = was;
}

void CalibrationDialog::editLine(int row) {
    setFocus();  // ends the cell being written
    chrom::Calibration c;
    c.height = signal_->currentIndex() == 1;
    c.inverse = form_->currentIndex() == 1;
    CalibrationLineDialog d(c, compoundAt(row, nullptr), this);
    if (d.exec() != QDialog::Accepted) return;
    loading_ = true;
    if (!d.compound().standards.empty()) writeLine(row, d.compound());
    setStandards(row, d.compound());
    loading_ = false;
    refreshLines();
    for (int col : {Slope, SlopeErr, Intercept, InterceptErr, Min, Max}) table_->resizeColumnToContents(col);
}

void CalibrationDialog::setCell(int row, int column, const QString& text) { table_->item(row, column)->setText(text); }

bool CalibrationDialog::eventFilter(QObject* o, QEvent* e) {
    if (o == table_ && e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        if (k->matches(QKeySequence::Paste)) {
            paste();
            return true;
        }
        if (k->key() == Qt::Key_Delete || k->key() == Qt::Key_Backspace) {
            for (const QModelIndex& i : table_->selectionModel()->selectedIndexes())
                if (i.column() < Line) table_->item(i.row(), i.column())->setText("");
            return true;
        }
    }
    return QDialog::eventFilter(o, e);
}

void CalibrationDialog::paste() {
    QString t = QApplication::clipboard()->text();
    while (t.endsWith('\n') || t.endsWith('\r')) t.chop(1);
    if (t.isEmpty()) return;
    const int r0 = std::max(0, table_->currentRow()), c0 = std::max(0, table_->currentColumn());
    const QStringList lines = t.split('\n');
    if (const int need = r0 + static_cast<int>(lines.size()) - table_->rowCount(); need > 0) addRows(need);
    loading_ = true;
    for (int i = 0; i < lines.size(); ++i) {
        const QStringList cells = lines[i].split('\t');
        for (int j = 0; j < cells.size() && c0 + j < Line; ++j) table_->item(r0 + i, c0 + j)->setText(cells[j].trimmed());
    }
    loading_ = false;
    refreshLines();
}

void CalibrationDialog::accept() {
    setFocus();  // ends the cell being written
    store();
    if (current_ >= 0) {
        chrom::Calibration c = list_[static_cast<size_t>(current_)].data;
        QStringList names;
        for (int r = 0; r < table_->rowCount(); ++r) {
            if (emptyRow(r)) continue;
            QString err;
            const chrom::Compound k = compoundAt(r, &err);
            if (err.isEmpty()) err = qs(chrom::check(c, k));
            if (err.isEmpty() && names.contains(qs(k.name))) err = tx("il composto è già in un'altra riga");
            names << qs(k.name);
            if (err.isEmpty()) continue;
            table_->setCurrentCell(r, 0);
            QMessageBox::warning(this, tx("Tarature"), QString(tx("Riga %1: %2.")).arg(r + 1).arg(err));
            return;
        }
    }
    project_->setCalibrations(list_);
    QDialog::accept();
}
