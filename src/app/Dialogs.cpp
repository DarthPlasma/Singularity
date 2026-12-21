#include "app/Lang.h"
#include "app/Dialogs.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <cmath>

#include "app/Project.h"
#include "core/expr.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;

// ============================================================ ColumnDialog

namespace {
const ColumnRole kRoles[] = {ColumnRole::X,    ColumnRole::Y,     ColumnRole::Z,   ColumnRole::YErr,
                             ColumnRole::XErr, ColumnRole::Label, ColumnRole::None};
}

ColumnDialog::ColumnDialog(const sing::Worksheet& ws, int col, QWidget* parent, bool focusFormula)
    : QDialog(parent), ws_(ws), col_(col) {
    const Column& c = ws.columns[static_cast<size_t>(col)];
    setWindowTitle(QString(tx("Colonna %1 — %2")).arg(qs(c.name), qs(ws.name)));
    resize(620, 520);

    name_ = new QLineEdit(qs(c.name));
    longName_ = new QLineEdit(qs(c.longName));
    unit_ = new QLineEdit(qs(c.unit));
    unit_->setPlaceholderText(tx("es. mV, µA, kΩ, mA/cm^2, mAh/g, °C"));
    comment_ = new QLineEdit(qs(c.comment));
    role_ = new QComboBox;
    for (ColumnRole r : kRoles) role_->addItem(tx(sing::roleName(r)), static_cast<int>(r));
    role_->setCurrentIndex(role_->findData(static_cast<int>(c.role)));
    kind_ = new QComboBox;
    kind_->addItem(tx("Numeri"));
    kind_->addItem(tx("Testo"));
    kind_->setCurrentIndex(c.kind == ColumnKind::Text ? 1 : 0);
    unitInfo_ = new QLabel;
    unitInfo_->setWordWrap(true);

    auto* form = new QFormLayout;
    form->addRow(tx("Nome breve:"), name_);
    form->addRow(tx("Nome lungo:"), longName_);
    form->addRow(tx("Unità:"), unit_);
    form->addRow("", unitInfo_);
    form->addRow(tx("Commento:"), comment_);
    form->addRow(tx("Ruolo:"), role_);
    form->addRow(tx("Contenuto:"), kind_);

    auto* fbox = new QGroupBox(tx("Valori della colonna (formula)"));
    formula_ = new QPlainTextEdit(qs(c.formula));
    formula_->setPlaceholderText(tx("Vuoto = dati scritti a mano.\nEsempi:  A*1000   integ(B, A)   to(C, \"mA\")   (B - mean(B))/std(B)"));
    formula_->setTabChangesFocus(true);
    QFont mono(tx("Menlo"));
    mono.setStyleHint(QFont::Monospace);
    formula_->setFont(mono);
    funcs_ = new QComboBox;
    funcs_->addItem(tx("Inserisci funzione…"));
    for (const auto& f : sing::functionList())
        funcs_->addItem(QString("%1 — %2").arg(tx(f.signature), tx(f.description)), QString(f.name));
    for (const auto& k : sing::constantList())
        funcs_->addItem(QString("%1 — %2 %3").arg(k.name, tx(k.description), k.unit), QString(k.name));
    cols_ = new QComboBox;
    cols_->addItem(tx("Inserisci colonna…"));
    for (const Column& o : ws.columns)
        cols_->addItem(QString("%1 — %2").arg(qs(o.name), qs(o.axisLabel())), qs(o.name));
    connect(funcs_, &QComboBox::activated, this, [this](int i) {
        if (i <= 0) return;
        QString n = funcs_->itemData(i).toString();
        bool isConst = false;
        for (const auto& k : sing::constantList())
            if (n == k.name) isConst = true;
        formula_->insertPlainText(isConst || n == "i" ? n : n + "(");
        funcs_->setCurrentIndex(0);
        formula_->setFocus();
    });
    connect(cols_, &QComboBox::activated, this, [this](int i) {
        if (i <= 0) return;
        formula_->insertPlainText(cols_->itemData(i).toString());
        cols_->setCurrentIndex(0);
        formula_->setFocus();
    });
    formulaInfo_ = new QLabel;
    formulaInfo_->setWordWrap(true);
    auto* fl = new QVBoxLayout(fbox);
    auto* pick = new QHBoxLayout;
    pick->addWidget(cols_, 1);
    pick->addWidget(funcs_, 2);
    fl->addLayout(pick);
    fl->addWidget(formula_, 1);
    fl->addWidget(formulaInfo_);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(fbox, 1);
    lay->addWidget(bb);

    connect(unit_, &QLineEdit::textChanged, this, &ColumnDialog::updateUnitInfo);
    connect(formula_, &QPlainTextEdit::textChanged, this, &ColumnDialog::updateFormulaInfo);
    updateUnitInfo();
    updateFormulaInfo();
    if (focusFormula) formula_->setFocus();
}

void ColumnDialog::updateUnitInfo() {
    QString t = unit_->text().trimmed();
    if (t.isEmpty()) {
        unitInfo_->setText(formula_ && !formula_->toPlainText().trimmed().isEmpty()
                               ? tx("<i>Vuota: l'unità viene dal risultato della formula.</i>")
                               : tx("<i>Nessuna unità (numero puro).</i>"));
        return;
    }
    sing::UnitParse up = sing::parseUnit(ss(t));
    if (!up.ok) {
        unitInfo_->setText(tx("<span style='color:#b00'>Unità non riconosciuta: ") + qs(up.error).toHtmlEscaped() + "</span>");
        return;
    }
    QString q = qs(sing::quantityName(up.unit.dim)), si = qs(sing::siSymbol(up.unit.dim));
    QString s = "<b>" + qs(up.unit.pretty()).toHtmlEscaped() + "</b>";
    if (!q.isEmpty()) s += " · " + q;
    if (!si.isEmpty() && (up.unit.factor != 1.0 || up.unit.offset != 0.0))
        s += QString(" · 1 %1 = %2 %3").arg(qs(up.unit.pretty()).toHtmlEscaped()).arg(up.unit.factor, 0, 'g', 10).arg(si);
    unitInfo_->setText(s);
}

void ColumnDialog::updateFormulaInfo() {
    QString f = formula_->toPlainText().trimmed();
    updateUnitInfo();
    if (f.isEmpty()) {
        formulaInfo_->setText("");
        return;
    }
    // evaluate on a copy of the sheet to show errors and the resulting unit
    sing::Worksheet tmp = ws_;
    Column& c = tmp.columns[static_cast<size_t>(col_)];
    c.formula = ss(f);
    c.unit = ss(unit_->text().trimmed());
    c.unitAuto = c.unit.empty();
    if (c.name != ss(name_->text().trimmed()) && !name_->text().trimmed().isEmpty()) c.name = ss(name_->text().trimmed());
    tmp.recalc();
    if (!c.formulaError.empty()) {
        formulaInfo_->setText(tx("<span style='color:#b00'>") + qs(c.formulaError).toHtmlEscaped() + "</span>");
        return;
    }
    QString first;
    for (size_t i = 0; i < std::min<size_t>(c.data.size(), 3); ++i) first += QString::number(c.data[i], 'g', 6) + "  ";
    sing::UnitParse up = sing::parseUnit(c.unit);
    QString s = QString(tx("Risultato: %1 valori")).arg(c.data.size());
    if (!c.unit.empty()) s += tx(" in <b>") + qs(up.ok ? up.unit.pretty() : c.unit).toHtmlEscaped() + "</b>";
    if (!first.isEmpty()) s += " · " + first + (c.data.size() > 3 ? "…" : "");
    for (const auto& w : c.formulaWarnings) s += tx("<br><span style='color:#a60'>") + qs(w).toHtmlEscaped() + "</span>";
    formulaInfo_->setText(s);
}

void ColumnDialog::accept() {
    QString n = name_->text().trimmed();
    static const QRegularExpression re("^[A-Za-z_][A-Za-z0-9_]*$");
    if (!re.match(n).hasMatch() || n == "i") {
        QMessageBox::warning(this, tx("Colonna"), tx("Nome breve non valido: lettere, cifre e _ (non «i»)."));
        return;
    }
    for (size_t k = 0; k < ws_.columns.size(); ++k)
        if (static_cast<int>(k) != col_ && qs(ws_.columns[k].name) == n) {
            QMessageBox::warning(this, tx("Colonna"), tx("Il nome breve «") + n + tx("» è già usato."));
            return;
        }
    QString u = unit_->text().trimmed();
    if (!u.isEmpty() && !sing::parseUnit(ss(u)).ok &&
        QMessageBox::question(this, tx("Colonna"), tx("L'unità «") + u + tx("» non è riconosciuta: usarla lo stesso come etichetta?")) !=
            QMessageBox::Yes)
        return;
    QDialog::accept();
}

void ColumnDialog::apply(sing::Worksheet& ws) const {
    Column& c = ws.columns[static_cast<size_t>(col_)];
    std::string oldName = c.name, newName = ss(name_->text().trimmed());
    c.name = newName;
    c.longName = ss(longName_->text().trimmed());
    std::string unit = ss(unit_->text().trimmed());
    if (unit != c.unit) c.unitAuto = unit.empty();
    c.unit = unit;
    c.comment = ss(comment_->text());
    c.role = static_cast<ColumnRole>(role_->currentData().toInt());
    ColumnKind kind = kind_->currentIndex() == 1 ? ColumnKind::Text : ColumnKind::Number;
    if (kind != c.kind) {
        if (kind == ColumnKind::Text) {
            c.text.clear();
            for (double v : c.data) c.text.push_back(std::isnan(v) ? "" : ss(QString::number(v, 'g', 12)));
            c.data.clear();
        } else {
            c.data.clear();
            for (const auto& t : c.text) {
                bool ok = false;
                double v = qs(t).replace(',', '.').toDouble(&ok);
                c.data.push_back(ok ? v : sing::kNaN);
            }
            c.text.clear();
        }
        c.kind = kind;
    }
    c.formula = ss(formula_->toPlainText().trimmed());
    // keep formulas of the other columns pointing at a renamed column
    if (oldName != newName) {
        QRegularExpression word("\\b" + QRegularExpression::escape(qs(oldName)) + "\\b");
        for (Column& o : ws.columns)
            if (!o.formula.empty()) o.formula = ss(qs(o.formula).replace(word, qs(newName)));
    }
}

// ============================================================ ImportDialog

namespace {
// preview rows above the data
constexpr int kRowUse = 0, kRowRole = 1, kRowName = 2, kRowUnit = 3, kHead = 4;
const ColumnRole kImportRoles[] = {ColumnRole::X,    ColumnRole::Y,     ColumnRole::YErr, ColumnRole::XErr,
                                   ColumnRole::Z,    ColumnRole::Label, ColumnRole::None};
const QColor kHeadBg(236, 241, 248), kBadBg(253, 222, 222), kOffBg(242, 242, 242), kOffFg(170, 170, 170);
}  // namespace

ImportDialog::ImportDialog(const QString& path, QWidget* parent) : QDialog(parent), path_(path) {
    setWindowTitle(tx("Importa dati — ") + QFileInfo(path).fileName());
    resize(860, 600);
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) text_ = QString::fromUtf8(f.readAll());

    delim_ = new QComboBox;
    delim_->addItem(tx("Automatico"), "auto");
    delim_->addItem(tx("Tabulazione"), "\t");
    delim_->addItem(tx("Punto e virgola ( ; )"), ";");
    delim_->addItem(tx("Virgola ( , )"), ",");
    delim_->addItem(tx("Spazi"), "space");
    decimal_ = new QComboBox;
    decimal_->addItem(tx("Punto ( . )"), ".");
    decimal_->addItem(tx("Virgola ( , )"), ",");
    // guess the decimal comma: "1,5;" patterns
    static const QRegularExpression commaDec("\\d,\\d+\\s*[;\\t]");
    if (commaDec.match(text_).hasMatch()) decimal_->setCurrentIndex(1);
    skip_ = new QSpinBox;
    skip_->setRange(0, 100000);
    skip_->setToolTip(tx("Righe del file da ignorare prima di cercare la tabella"));
    from_ = new QSpinBox;
    to_ = new QSpinBox;
    from_->setToolTip(tx("Prima riga di dati da importare (1 = la prima della tabella)"));
    to_->setToolTip(tx("Ultima riga di dati da importare"));
    preview_ = new QTableWidget;
    preview_->setSelectionMode(QAbstractItemView::NoSelection);
    preview_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                              QAbstractItemView::AnyKeyPressed);
    info_ = new QLabel;
    info_->setWordWrap(true);

    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tx("Separatore:")));
    top->addWidget(delim_);
    top->addSpacing(12);
    top->addWidget(new QLabel(tx("Decimale:")));
    top->addWidget(decimal_);
    top->addSpacing(12);
    top->addWidget(new QLabel(tx("Salta righe del file:")));
    top->addWidget(skip_);
    top->addStretch(1);
    auto* rows = new QHBoxLayout;
    rows->addWidget(new QLabel(tx("Righe di dati da")));
    rows->addWidget(from_);
    rows->addWidget(new QLabel(tx("a")));
    rows->addWidget(to_);
    auto* allRows = new QPushButton(tx("Tutte"));
    rows->addWidget(allRows);
    rows->addSpacing(24);
    auto* allCols = new QPushButton(tx("Tutte le colonne"));
    auto* noCols = new QPushButton(tx("Nessuna colonna"));
    rows->addWidget(allCols);
    rows->addWidget(noCols);
    rows->addStretch(1);
    auto* hint = new QLabel(tx("<i>Spunta le colonne da importare e scegli il ruolo; nome e unità si possono correggere "
                            "con un doppio clic. Le righe fuori dall'intervallo sono in grigio.</i>"));
    hint->setWordWrap(true);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(tx("Importa"));
    connect(bb, &QDialogButtonBox::accepted, this, &ImportDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addLayout(rows);
    lay->addWidget(hint);
    lay->addWidget(preview_, 1);
    lay->addWidget(info_);
    lay->addWidget(bb);

    connect(delim_, &QComboBox::currentIndexChanged, this, &ImportDialog::reparse);
    connect(decimal_, &QComboBox::currentIndexChanged, this, &ImportDialog::reparse);
    connect(skip_, &QSpinBox::valueChanged, this, &ImportDialog::reparse);
    auto range = [this] {
        if (filling_) return;
        updateLook();
        updateInfo();
    };
    connect(from_, &QSpinBox::valueChanged, this, range);
    connect(to_, &QSpinBox::valueChanged, this, range);
    connect(allRows, &QPushButton::clicked, this, [this] {
        from_->setValue(from_->minimum());
        to_->setValue(to_->maximum());
    });
    auto setAll = [this](bool on) {
        filling_ = true;
        for (int c = 0; c < static_cast<int>(cols_.size()); ++c) {
            cols_[static_cast<size_t>(c)].use = on;
            if (auto* it = preview_->item(kRowUse, c)) it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        }
        filling_ = false;
        updateLook();
        updateInfo();
    };
    connect(allCols, &QPushButton::clicked, this, [setAll] { setAll(true); });
    connect(noCols, &QPushButton::clicked, this, [setAll] { setAll(false); });
    connect(preview_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* it) {
        if (filling_ || it->column() >= static_cast<int>(cols_.size())) return;
        ColState& c = cols_[static_cast<size_t>(it->column())];
        if (it->row() == kRowUse) c.use = it->checkState() == Qt::Checked;
        else if (it->row() == kRowName) c.name = it->text().trimmed();
        else if (it->row() == kRowUnit) c.unit = it->text().trimmed();
        else return;
        updateLook();
        updateInfo();
    });
    reparse();
}

void ImportDialog::reparse() {
    sing::ImportOptions o;
    o.delimiter = ss(delim_->currentData().toString());
    o.decimal = decimal_->currentData().toString().at(0).toLatin1();
    o.skipRows = skip_->value();
    parsed_ = sing::parseTable(ss(text_), o);
    // keep the choices when the number of columns does not change
    if (!parsed_.ok || parsed_.columns.size() != cols_.size()) {
        cols_.clear();
        if (parsed_.ok)
            for (size_t k = 0; k < parsed_.columns.size(); ++k) {
                ColState c;
                c.role = k == 0 ? ColumnRole::X : ColumnRole::Y;
                cols_.push_back(c);
            }
    }
    if (parsed_.ok)
        for (size_t k = 0; k < cols_.size(); ++k) {
            cols_[k].name = qs(parsed_.columns[k].longName);
            cols_[k].unit = qs(parsed_.columns[k].unit);
        }
    int n = parsed_.ok ? static_cast<int>(parsed_.columns[0].data.size()) : 0;
    filling_ = true;
    from_->setRange(1, std::max(n, 1));
    to_->setRange(1, std::max(n, 1));
    from_->setValue(1);
    to_->setValue(std::max(n, 1));
    filling_ = false;
    fillPreview();
}

void ImportDialog::fillPreview() {
    filling_ = true;
    preview_->clear();
    if (!parsed_.ok) {
        preview_->setRowCount(0);
        preview_->setColumnCount(0);
        info_->setText(tx("<span style='color:#b00'>") + qs(parsed_.error) + "</span>");
        filling_ = false;
        return;
    }
    int nc = static_cast<int>(parsed_.columns.size());
    int nr = std::min<int>(static_cast<int>(parsed_.columns[0].data.size()), 200);
    preview_->setColumnCount(nc);
    preview_->setRowCount(nr + kHead);
    QStringList vh{tx("Importa"), tx("Ruolo"), tx("Nome lungo"), tx("Unità")};
    for (int r = 0; r < nr; ++r) vh << QString::number(r + 1);
    preview_->setVerticalHeaderLabels(vh);
    QStringList hh;
    for (int c = 0; c < nc; ++c) hh << QString::number(c + 1);
    preview_->setHorizontalHeaderLabels(hh);
    for (int c = 0; c < nc; ++c) {
        const ColState& st = cols_[static_cast<size_t>(c)];
        auto* use = new QTableWidgetItem;
        use->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        use->setCheckState(st.use ? Qt::Checked : Qt::Unchecked);
        preview_->setItem(kRowUse, c, use);
        auto* role = new QComboBox;
        for (ColumnRole r : kImportRoles) role->addItem(tx(sing::roleName(r)), static_cast<int>(r));
        role->setCurrentIndex(std::max(0, role->findData(static_cast<int>(st.role))));
        connect(role, &QComboBox::currentIndexChanged, this, [this, c, role] {
            cols_[static_cast<size_t>(c)].role = static_cast<ColumnRole>(role->currentData().toInt());
            updateInfo();
        });
        preview_->setCellWidget(kRowRole, c, role);
        preview_->setItem(kRowName, c, new QTableWidgetItem(st.name));
        preview_->setItem(kRowUnit, c, new QTableWidgetItem(st.unit));
        const auto& col = parsed_.columns[static_cast<size_t>(c)];
        for (int r = 0; r < nr; ++r) {
            auto* it = new QTableWidgetItem(QString::number(col.data[static_cast<size_t>(r)], 'g', 10));
            it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            preview_->setItem(r + kHead, c, it);
        }
    }
    preview_->resizeColumnsToContents();
    for (int c = 0; c < nc; ++c) preview_->setColumnWidth(c, std::max(preview_->columnWidth(c), 120));
    filling_ = false;
    updateLook();
    updateInfo();
}

void ImportDialog::updateLook() {
    if (!parsed_.ok) return;
    filling_ = true;
    int nc = preview_->columnCount(), nr = preview_->rowCount() - kHead;
    int r0 = from_->value() - 1, r1 = to_->value() - 1;
    for (int c = 0; c < nc; ++c) {
        const ColState& st = cols_[static_cast<size_t>(c)];
        if (auto* w = preview_->cellWidget(kRowRole, c)) w->setEnabled(st.use);
        for (int row : {kRowName, kRowUnit}) {
            QTableWidgetItem* it = preview_->item(row, c);
            if (!it) continue;
            bool bad = row == kRowUnit && st.use && !sing::parseUnit(ss(st.unit)).ok;
            it->setBackground(!st.use ? kOffBg : bad ? kBadBg : kHeadBg);
            it->setForeground(st.use ? QColor(Qt::black) : kOffFg);
            it->setToolTip(bad ? tx("Unità non riconosciuta: verrà tenuta come etichetta") : QString());
        }
        for (int r = 0; r < nr; ++r) {
            QTableWidgetItem* it = preview_->item(r + kHead, c);
            if (!it) continue;
            bool on = st.use && r >= r0 && r <= r1;
            it->setForeground(on ? QColor(Qt::black) : kOffFg);
            it->setBackground(st.use ? QColor(Qt::white) : kOffBg);
        }
    }
    filling_ = false;
}

void ImportDialog::updateInfo() {
    if (!parsed_.ok) return;
    int nc = static_cast<int>(parsed_.columns.size());
    int total = static_cast<int>(parsed_.columns[0].data.size());
    int used = 0, xs = 0;
    for (const ColState& c : cols_)
        if (c.use) {
            ++used;
            if (c.role == ColumnRole::X) ++xs;
        }
    int r0 = from_->value(), r1 = to_->value();
    QString s = QString(tx("Nel file: %1 colonne, %2 righe di dati")).arg(nc).arg(total);
    if (parsed_.skippedRows) s += QString(tx(" (%1 righe con un numero diverso di colonne scartate)")).arg(parsed_.skippedRows);
    if (!parsed_.header.empty()) s += QString(tx(", %1 righe di intestazione")).arg(parsed_.header.size());
    s += QString(tx(".<br><b>Si importano %1 colonne, righe %2–%3 (%4 righe).</b>")).arg(used).arg(r0).arg(r1).arg(std::max(0, r1 - r0 + 1));
    if (total > 200) s += tx(" L'anteprima mostra le prime 200 righe.");
    if (r0 > r1) s += tx("<br><span style='color:#b00'>La prima riga è dopo l'ultima.</span>");
    if (used == 0) s += tx("<br><span style='color:#b00'>Nessuna colonna scelta.</span>");
    else if (xs == 0) s += tx("<br><span style='color:#a60'>Nessuna colonna X: i grafici useranno il numero di riga.</span>");
    info_->setText(s);
}

void ImportDialog::accept() {
    if (!parsed_.ok) return;
    if (from_->value() > to_->value()) {
        QMessageBox::warning(this, tx("Importa"), tx("La prima riga dell'intervallo è dopo l'ultima."));
        return;
    }
    if (std::none_of(cols_.begin(), cols_.end(), [](const ColState& c) { return c.use; })) {
        QMessageBox::warning(this, tx("Importa"), tx("Spunta almeno una colonna da importare."));
        return;
    }
    QDialog::accept();
}

sing::ImportResult ImportDialog::result() const {
    sing::ImportResult r;
    r.ok = parsed_.ok;
    r.error = parsed_.error;
    r.header = parsed_.header;
    r.skippedRows = parsed_.skippedRows;
    if (!parsed_.ok) return r;
    size_t r0 = static_cast<size_t>(from_->value() - 1), r1 = static_cast<size_t>(to_->value());
    for (size_t k = 0; k < cols_.size(); ++k) {
        if (!cols_[k].use) continue;
        sing::ImportedColumn c;
        c.longName = ss(cols_[k].name);
        c.unit = ss(cols_[k].unit);
        const auto& d = parsed_.columns[k].data;
        size_t e = std::min(r1, d.size());
        if (r0 < e) c.data.assign(d.begin() + static_cast<long>(r0), d.begin() + static_cast<long>(e));
        r.columns.push_back(std::move(c));
    }
    return r;
}

std::vector<ColumnRole> ImportDialog::roles() const {
    std::vector<ColumnRole> out;
    for (const ColState& c : cols_)
        if (c.use) out.push_back(c.role);
    return out;
}

// ===================================================== GraphPropertiesDialog

namespace {
QString numText(double v) { return QString::number(v, 'g', 8); }
}

GraphPropertiesDialog::GraphPropertiesDialog(const GraphSpec& g, int layer, QWidget* parent)
    : QDialog(parent), g_(g), layer_(std::clamp(layer, 0, static_cast<int>(g.layers.size()) - 1)) {
    setWindowTitle(tx("Proprietà del grafico — ") + g.name);
    resize(720, 560);
    layerBox_ = new QComboBox;
    for (int i = 0; i < g_.layers.size(); ++i)
        layerBox_->addItem(QString(tx("Strato %1%2")).arg(i + 1).arg(g_.layers[i].title.isEmpty() ? "" : " — " + g_.layers[i].title));
    layerBox_->setCurrentIndex(layer_);
    title_ = new QLineEdit;

    auto* axes = new QGroupBox(tx("Assi"));
    auto* grid = new QGridLayout(axes);
    const QString names[] = {"X", "Y", tx("Y destra")};
    grid->addWidget(new QLabel(tx("Titolo (vuoto = automatico)")), 0, 1);
    grid->addWidget(new QLabel(tx("Auto")), 0, 2);
    grid->addWidget(new QLabel(tx("Min")), 0, 3);
    grid->addWidget(new QLabel(tx("Max")), 0, 4);
    grid->addWidget(new QLabel(tx("Log")), 0, 5);
    grid->addWidget(new QLabel(tx("Inverso")), 0, 6);
    for (int k = 0; k < 3; ++k) {
        AxisW& a = ax_[k];
        a.title = new QLineEdit;
        a.autoR = new QCheckBox;
        a.min = new QLineEdit;
        a.max = new QLineEdit;
        a.log = new QCheckBox;
        a.rev = new QCheckBox;
        a.min->setMaximumWidth(110);
        a.max->setMaximumWidth(110);
        grid->addWidget(new QLabel(names[k]), k + 1, 0);
        grid->addWidget(a.title, k + 1, 1);
        grid->addWidget(a.autoR, k + 1, 2);
        grid->addWidget(a.min, k + 1, 3);
        grid->addWidget(a.max, k + 1, 4);
        grid->addWidget(a.log, k + 1, 5);
        grid->addWidget(a.rev, k + 1, 6);
        connect(a.autoR, &QCheckBox::toggled, this, [a](bool on) {
            a.min->setEnabled(!on);
            a.max->setEnabled(!on);
        });
    }
    equal_ = new QCheckBox(tx("Stessa scala su X e Y (Nyquist)"));
    legend_ = new QCheckBox(tx("Legenda"));
    grid_ = new QCheckBox(tx("Griglia"));
    auto* opts = new QHBoxLayout;
    opts->addWidget(equal_);
    opts->addWidget(legend_);
    opts->addWidget(grid_);
    opts->addStretch(1);

    auto* sbox = new QGroupBox(tx("Serie"));
    seriesList_ = new QListWidget;
    seriesList_->setMaximumWidth(220);
    sName_ = new QLineEdit;
    sName_->setPlaceholderText(tx("dal nome della colonna"));
    sStyle_ = new QComboBox;
    sStyle_->addItems({tx("Linea"), tx("Dispersione"), tx("Linea + simboli"), tx("Colonne")});
    sSymbol_ = new QComboBox;
    sSymbol_->addItems({tx("Cerchio"), tx("Quadrato"), tx("Triangolo"), tx("Rombo"), tx("Croce"), tx("Più")});
    sPen_ = new QComboBox;
    sPen_->addItems({tx("Continua"), tx("Tratteggiata"), tx("Punteggiata"), tx("Tratto-punto")});
    sWidth_ = new QDoubleSpinBox;
    sWidth_->setRange(0.1, 10);
    sWidth_->setSingleStep(0.5);
    sSize_ = new QDoubleSpinBox;
    sSize_->setRange(1, 30);
    sY2_ = new QCheckBox(tx("Asse Y destro"));
    sNeg_ = new QCheckBox(tx("Disegna −Y"));
    sLegend_ = new QCheckBox(tx("In legenda"));
    sColor_ = new QPushButton(tx("Colore…"));
    connect(sColor_, &QPushButton::clicked, this, [this] {
        if (series_ < 0) return;
        QColor c = QColorDialog::getColor(g_.layers[layer_].series[series_].color, this, tx("Colore della serie"));
        if (c.isValid()) {
            g_.layers[layer_].series[series_].color = c;
            loadSeries();
        }
    });
    auto* sf = new QFormLayout;
    sf->addRow(tx("Nome:"), sName_);
    sf->addRow(tx("Stile:"), sStyle_);
    sf->addRow(tx("Colore:"), sColor_);
    sf->addRow(tx("Spessore linea:"), sWidth_);
    sf->addRow(tx("Tratto:"), sPen_);
    sf->addRow(tx("Simbolo:"), sSymbol_);
    sf->addRow(tx("Dimensione simbolo:"), sSize_);
    sf->addRow("", sY2_);
    sf->addRow("", sNeg_);
    sf->addRow("", sLegend_);
    auto* remove = new QPushButton(tx("Rimuovi serie"));
    sf->addRow("", remove);
    auto* sl = new QHBoxLayout(sbox);
    sl->addWidget(seriesList_);
    sl->addLayout(sf, 1);
    connect(remove, &QPushButton::clicked, this, [this] {
        if (series_ < 0) return;
        g_.layers[layer_].series.removeAt(series_);
        series_ = -1;
        loadLayer();
    });

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, [this] {
        storeSeries();
        storeLayer();
        accept();
    });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* top = new QFormLayout;
    top->addRow(tx("Strato:"), layerBox_);
    top->addRow(tx("Titolo:"), title_);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addWidget(axes);
    lay->addLayout(opts);
    lay->addWidget(sbox, 1);
    lay->addWidget(bb);

    connect(layerBox_, &QComboBox::currentIndexChanged, this, [this](int i) {
        storeSeries();
        storeLayer();
        layer_ = i;
        series_ = -1;
        loadLayer();
    });
    connect(seriesList_, &QListWidget::currentRowChanged, this, [this](int r) {
        if (loading_) return;
        storeSeries();
        series_ = r;
        loadSeries();
    });
    loadLayer();
}

void GraphPropertiesDialog::loadLayer() {
    loading_ = true;
    const LayerSpec& L = g_.layers[layer_];
    title_->setText(L.title);
    const AxisSpec* specs[] = {&L.x, &L.y, &L.y2};
    for (int k = 0; k < 3; ++k) {
        ax_[k].title->setText(specs[k]->title);
        ax_[k].autoR->setChecked(specs[k]->autoRange);
        ax_[k].min->setText(numText(specs[k]->min));
        ax_[k].max->setText(numText(specs[k]->max));
        ax_[k].min->setEnabled(!specs[k]->autoRange);
        ax_[k].max->setEnabled(!specs[k]->autoRange);
        ax_[k].log->setChecked(specs[k]->log);
        ax_[k].rev->setChecked(specs[k]->reversed);
    }
    equal_->setChecked(L.equalAspect);
    legend_->setChecked(L.legend);
    grid_->setChecked(L.grid);
    seriesList_->clear();
    for (int i = 0; i < L.series.size(); ++i) {
        const SeriesSpec& s = L.series[i];
        QString n = s.name.isEmpty() ? QString(tx("Serie %1")).arg(i + 1) : s.name;
        auto* it = new QListWidgetItem(n);
        QPixmap pm(14, 14);
        pm.fill(s.color);
        it->setIcon(QIcon(pm));
        seriesList_->addItem(it);
    }
    loading_ = false;
    if (!L.series.isEmpty()) {
        series_ = std::clamp(series_, 0, static_cast<int>(L.series.size()) - 1);
        seriesList_->setCurrentRow(series_);
    }
    loadSeries();
}

void GraphPropertiesDialog::storeLayer() {
    LayerSpec& L = g_.layers[layer_];
    L.title = title_->text();
    AxisSpec* specs[] = {&L.x, &L.y, &L.y2};
    for (int k = 0; k < 3; ++k) {
        specs[k]->title = ax_[k].title->text();
        specs[k]->autoRange = ax_[k].autoR->isChecked();
        bool ok1, ok2;
        double a = ax_[k].min->text().replace(',', '.').toDouble(&ok1);
        double b = ax_[k].max->text().replace(',', '.').toDouble(&ok2);
        if (ok1) specs[k]->min = a;
        if (ok2) specs[k]->max = b;
        specs[k]->log = ax_[k].log->isChecked();
        specs[k]->reversed = ax_[k].rev->isChecked();
    }
    L.equalAspect = equal_->isChecked();
    L.legend = legend_->isChecked();
    L.grid = grid_->isChecked();
}

void GraphPropertiesDialog::loadSeries() {
    bool on = series_ >= 0 && series_ < g_.layers[layer_].series.size();
    for (QWidget* w : std::initializer_list<QWidget*>{sName_, sStyle_, sSymbol_, sPen_, sWidth_, sSize_, sY2_, sNeg_, sLegend_, sColor_})
        w->setEnabled(on);
    if (!on) return;
    const SeriesSpec& s = g_.layers[layer_].series[series_];
    sName_->setText(s.name);
    sStyle_->setCurrentIndex(static_cast<int>(s.style));
    sSymbol_->setCurrentIndex(static_cast<int>(s.symbol));
    sPen_->setCurrentIndex(std::clamp(static_cast<int>(s.pen) - 1, 0, 3));
    sWidth_->setValue(s.width);
    sSize_->setValue(s.symbolSize);
    sY2_->setChecked(s.y2);
    sNeg_->setChecked(s.negateY);
    sLegend_->setChecked(s.inLegend);
    sColor_->setStyleSheet(QString("background:%1; color:%2").arg(s.color.name(), s.color.lightness() > 140 ? "black" : "white"));
}

void GraphPropertiesDialog::storeSeries() {
    if (series_ < 0 || series_ >= g_.layers[layer_].series.size()) return;
    SeriesSpec& s = g_.layers[layer_].series[series_];
    s.name = sName_->text();
    s.style = static_cast<SeriesStyle>(sStyle_->currentIndex());
    s.symbol = static_cast<SymbolShape>(sSymbol_->currentIndex());
    s.pen = static_cast<Qt::PenStyle>(sPen_->currentIndex() + 1);
    s.width = sWidth_->value();
    s.symbolSize = sSize_->value();
    s.y2 = sY2_->isChecked();
    s.negateY = sNeg_->isChecked();
    s.inLegend = sLegend_->isChecked();
}

// ========================================================= ReferenceDialog

ReferenceDialog::ReferenceDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tx("Funzioni, costanti e unità"));
    resize(780, 600);
    auto* tabs = new QTabWidget;

    auto* ft = new QTableWidget(static_cast<int>(sing::functionList().size()), 3);
    ft->setHorizontalHeaderLabels({tx("Funzione"), tx("Categoria"), tx("Descrizione")});
    int r = 0;
    for (const auto& f : sing::functionList()) {
        ft->setItem(r, 0, new QTableWidgetItem(tx(f.signature)));
        ft->setItem(r, 1, new QTableWidgetItem(tx(f.category)));
        ft->setItem(r, 2, new QTableWidgetItem(tx(f.description)));
        ++r;
    }
    ft->horizontalHeader()->setStretchLastSection(true);
    ft->resizeColumnsToContents();
    ft->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabs->addTab(ft, tx("Funzioni"));

    auto* ct = new QTableWidget(static_cast<int>(sing::constantList().size()), 4);
    ct->setHorizontalHeaderLabels({tx("Nome"), tx("Valore"), tx("Unità"), tx("Descrizione")});
    r = 0;
    for (const auto& c : sing::constantList()) {
        ct->setItem(r, 0, new QTableWidgetItem(c.name));
        ct->setItem(r, 1, new QTableWidgetItem(QString::number(c.value, 'g', 12)));
        ct->setItem(r, 2, new QTableWidgetItem(c.unit));
        ct->setItem(r, 3, new QTableWidgetItem(tx(c.description)));
        ++r;
    }
    ct->horizontalHeader()->setStretchLastSection(true);
    ct->resizeColumnsToContents();
    ct->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabs->addTab(ct, tx("Costanti"));

    QString units = "<h3>Prefissi</h3><p>";
    for (const auto& [p, f] : sing::unitPrefixes()) units += QString(tx("<b>%1</b> = 10<sup>%2</sup> &nbsp; ")).arg(qs(p)).arg(std::lround(std::log10(f)));
    units += tx("</p><p><b>u</b> si può scrivere al posto di <b>µ</b> (uA = µA).</p><h3>Unità riconosciute</h3><p>");
    QStringList us;
    for (const auto& u : sing::knownUnitSymbols()) us << qs(u);
    units += us.join(", ").toHtmlEscaped() + "</p>";
    units += tx("<p>Ohm si può scrivere <b>Ω</b>, <b>Ohm</b> o <b>ohm</b>; M è la molarità (mol/L), mM = millimolare.</p>"
             "<h3>Combinazioni</h3><p>Prodotto con <b>·</b>, <b>*</b>, <b>.</b> o spazio; divisione con <b>/</b>; potenze con "
             "<b>^</b> (cm^-2, s^-1/2) o apici (cm⁻²); parentesi: J/(mol·K). Si accetta anche cm2.</p>"
             "<p>Le unità scritte a mano restano come le scrivi. I risultati dei calcoli con un nome proprio si semplificano da soli: A·h → Ah, mA·h → mAh, µA·s → µC, "
             "W·h → Wh, V·A → W, mAh·V → mWh, V·s → Wb, Ω·F → s, Ω·A → V.</p>");
    auto* ub = new QTextBrowser;
    ub->setHtml(units);
    tabs->addTab(ub, tx("Unità"));

    auto* sb = new QTextBrowser;
    sb->setHtml(
        tx("<h3>Formule delle colonne</h3>"
        "<p>Le colonne si richiamano col nome breve (<b>A</b>, <b>B</b>…), col nome lungo se è una parola sola, "
        "oppure con <b>col(\"nome lungo\")</b> e <b>col(3)</b>. <b>i</b> è il numero di riga.</p>"
        "<p>Operatori: + − * / ^, confronti &lt; &gt; &lt;= &gt;= == !=, logici &amp;&amp; || !.</p>"
        "<p>Numeri con unità: <b>5[mV]</b>, <b>298.15[K]</b>.</p>"
        "<h3>Regole delle unità</h3><ul>"
        "<li>* e / combinano le unità: una colonna in A per una in h dà Ah.</li>"
        "<li>+ e − convertono il secondo termine nell'unità del primo (mV + V funziona; mV + A è un errore).</li>"
        "<li>Un numero senza unità prende quella dell'altro termine: A + 5 con A in mV somma 5 mV.</li>"
        "<li>Rapporti fra grandezze uguali diventano numeri puri: mV/V = 0.001.</li>"
        "<li>Se la colonna ha un'unità scritta a mano, il risultato viene convertito in quella unità.</li>"
        "<li>Funzioni come ln, exp, sin vogliono numeri puri: con una grandezza usano il numero e danno un avviso.</li>"
        "<li>deriv(y, x) ha unità y/x, integ(y, x) e trapz(y, x) hanno unità y·x.</li></ul>"));
    tabs->addTab(sb, tx("Sintassi"));

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(tabs);
    lay->addWidget(bb);
}
