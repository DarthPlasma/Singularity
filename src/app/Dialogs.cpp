#include "app/Lang.h"
#include "app/Theme.h"
#include "app/Dialogs.h"
#include "app/Workbook.h"
#include "app/Settings.h"

#include <QApplication>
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
#include <algorithm>
#include <cmath>

#include "app/PlotWidget.h"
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
    comment_->setToolTip(tx("È il nome nella legenda dei grafici; se manca, il nome lungo.") + "\n" + tx("Pedice: H/d2/dO. Apice: cm/u-2/u. Grassetto /b…/b, corsivo /i…/i, lettere greche /g…/g."));
    role_ = new QComboBox;
    for (ColumnRole r : kRoles) role_->addItem(tx(sing::roleName(r)), static_cast<int>(r));
    role_->setCurrentIndex(role_->findData(static_cast<int>(c.role)));
    kind_ = new QComboBox;
    kind_->addItem(tx("Numeri"));
    kind_->addItem(tx("Testo"));
    kind_->setCurrentIndex(c.kind == ColumnKind::Text ? 1 : 0);
    type_ = new QComboBox;
    type_->addItem(tx("Virgola mobile (float)"), static_cast<int>(sing::NumberType::Float));
    type_->addItem(tx("Interi con segno (signed integer)"), static_cast<int>(sing::NumberType::Integer));
    type_->setCurrentIndex(type_->findData(static_cast<int>(c.type)));
    bits_ = new QComboBox;
    bits_->addItem("Draft (16 bit)", 16);
    bits_->addItem("Single (32 bit)", 32);
    bits_->addItem("Double (64 bit)", 64);
    bits_->addItem("Quad (128 bit)", 128);
    bits_->setCurrentIndex(bits_->findData(c.bits));
    numberInfo_ = new QLabel;
    numberInfo_->setWordWrap(true);
    numberInfo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    unitInfo_ = new QLabel;
    unitInfo_->setWordWrap(true);
    unitInfo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);  // macOS keeps them narrow
    form->addRow(tx("Nome breve:"), name_);
    form->addRow(tx("Nome lungo:"), longName_);
    form->addRow(tx("Unità:"), unit_);
    form->addRow("", unitInfo_);
    form->addRow(tx("Commento:"), comment_);
    form->addRow(tx("Ruolo:"), role_);
    form->addRow(tx("Contenuto:"), kind_);
    auto* numbers = new QHBoxLayout;
    numbers->addWidget(type_);
    numbers->addWidget(bits_);
    numbers->addStretch(1);
    form->addRow(tx("Precisione:"), numbers);
    form->addRow("", numberInfo_);

    auto* fbox = new QGroupBox(tx("Valori della colonna (formula)"));
    formula_ = new QPlainTextEdit(qs(c.formula));
    formula_->setPlaceholderText(tx("Vuoto = dati scritti a mano.\nEsempi:  A*1000   B/C(1)   integ(B, A)   to(C, \"mA\")   (B - mean(B))/std(B)"));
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
    consts_ = new QComboBox;
    consts_->addItem(tx("Inserisci costante…"));
    if (ws.constants)
        for (const sing::UserConstant& k : *ws.constants)
            if (!k.name.empty() && k.error.empty())
                consts_->addItem(QString("$%1 — %2 %3").arg(qs(k.name), prefs::inSheet(qs(k.text)), qs(k.unit)), "$" + qs(k.name));
    consts_->setEnabled(consts_->count() > 1);
    consts_->setToolTip(tx("Le costanti del foglio «Costanti», nel navigatore del progetto"));
    connect(consts_, &QComboBox::activated, this, [this](int i) {
        if (i <= 0) return;
        formula_->insertPlainText(consts_->itemData(i).toString());
        consts_->setCurrentIndex(0);
        formula_->setFocus();
    });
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
    pick->addWidget(consts_, 1);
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
    for (QComboBox* b : {type_, bits_, kind_}) connect(b, &QComboBox::currentIndexChanged, this, &ColumnDialog::updateFormulaInfo);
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
    updateNumberInfo();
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
    c.setFormat(static_cast<sing::NumberType>(type_->currentData().toInt()), bits_->currentData().toInt());
    if (c.name != ss(name_->text().trimmed()) && !name_->text().trimmed().isEmpty()) c.name = ss(name_->text().trimmed());
    tmp.recalc();
    if (!c.formulaError.empty()) {
        formulaInfo_->setText(tx("<span style='color:#b00'>") + qs(c.formulaError).toHtmlEscaped() + "</span>");
        return;
    }
    QString first;
    for (size_t i = 0; i < std::min<size_t>(c.data.size(), 3); ++i) first += prefs::inSheet(qs(c.numberText(i, false))) + "  ";
    sing::UnitParse up = sing::parseUnit(c.unit);
    QString s = QString(tx("Risultato: %1 valori")).arg(c.data.size());
    if (!c.unit.empty()) s += tx(" in <b>") + qs(up.ok ? up.unit.pretty() : c.unit).toHtmlEscaped() + "</b>";
    if (!first.isEmpty()) s += " · " + first + (c.data.size() > 3 ? "…" : "");
    for (const auto& w : c.formulaWarnings) s += tx("<br><span style='color:#a60'>") + qs(w).toHtmlEscaped() + "</span>";
    formulaInfo_->setText(s);
}

bool ColumnDialog::formatChanged() const {
    const Column& c = ws_.columns[static_cast<size_t>(col_)];
    return kind_->currentIndex() == 0 && c.kind == ColumnKind::Number &&
           (type_->currentData().toInt() != static_cast<int>(c.type) || bits_->currentData().toInt() != c.bits);
}

// Range of the chosen format, and how many numbers of the column it rounds.
void ColumnDialog::updateNumberInfo() {
    const bool numbers = kind_->currentIndex() == 0;
    type_->setEnabled(numbers);
    bits_->setEnabled(numbers);
    loss_ = {};
    values_ = 0;
    if (!numbers) {
        numberInfo_->clear();
        return;
    }
    const auto type = static_cast<sing::NumberType>(type_->currentData().toInt());
    const int bits = bits_->currentData().toInt();
    QString s;
    if (type == sing::NumberType::Integer)
        s = bits == 16   ? tx("da −32768 a 32767")
            : bits == 32 ? tx("da −2147483648 a 2147483647")
            : bits == 64 ? tx("fino a circa ±9,2·10¹⁸, tutte le cifre esatte")
                         : tx("fino a circa ±8·10³¹, tutte le cifre esatte");
    else
        s = bits == 16   ? tx("circa 3 cifre, da 6·10⁻⁸ a 65504")
            : bits == 32 ? tx("circa 7 cifre, fino a 3,4·10³⁸")
            : bits == 64 ? tx("circa 16 cifre, fino a 1,8·10³⁰⁸")
                         : tx("circa 31 cifre, fino a 1,8·10³⁰⁸");
    if (formatChanged()) {
        // the numbers in the format of now, then in the new one
        sing::Worksheet tmp = ws_;
        Column& c = tmp.columns[static_cast<size_t>(col_)];
        const std::string f = ss(formula_->toPlainText().trimmed());
        if (f != c.formula) {
            c.formula = f;
            tmp.recalc();
        }
        if (c.formulaError.empty()) {
            for (double v : c.data) values_ += !std::isnan(v);
            loss_ = c.setFormat(type, bits);
        }
        if (loss_.changed) s += "<br><span style='color:#a60'>" + tx("Arrotonda %1 valori su %2.").arg(loss_.changed).arg(values_) + "</span>";
        if (loss_.lost)
            s += "<br><span style='color:#b00'>" + tx("%1 valori fuori dall'intervallo: celle vuote.").arg(loss_.lost) + "</span>";
        if (values_ && !loss_.changed && !loss_.lost) s += "<br>" + tx("Nessun valore cambia.");
    }
    numberInfo_->setText(s);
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
    if (ss(n) != ws_.columns[static_cast<size_t>(col_)].name) {
        // who had the name first keeps it
        QString owner;
        if (ws_.constants)
            for (const sing::UserConstant& k : *ws_.constants)
                if (k.name == ss(n)) owner = tx("una costante del progetto");
        for (const auto& k : sing::constantList())
            if (n == k.name) owner = tx("una costante fondamentale");
        if (sing::isFunctionName(ss(n))) owner = tx("una funzione");
        if (!owner.isEmpty()) {
            QMessageBox::warning(this, tx("Colonna"), tx("«%1» è già il nome di %2: scegline un altro.").arg(n, owner));
            return;
        }
    }
    QString u = unit_->text().trimmed();
    if (!u.isEmpty() && !sing::parseUnit(ss(u)).ok &&
        QMessageBox::question(this, tx("Colonna"), tx("L'unità «") + u + tx("» non è riconosciuta: usarla lo stesso come etichetta?")) !=
            QMessageBox::Yes)
        return;
    if (formatChanged() && (loss_.changed || loss_.lost)) {
        const Column& c = ws_.columns[static_cast<size_t>(col_)];
        QString t = tx("Da %1 a %2:").arg(qs(sing::formatName(c.type, c.bits)),
                                          qs(sing::formatName(static_cast<sing::NumberType>(type_->currentData().toInt()),
                                                              bits_->currentData().toInt())));
        if (loss_.changed) t += "\n• " + tx("Arrotonda %1 valori su %2.").arg(loss_.changed).arg(values_);
        if (loss_.lost) t += "\n• " + tx("%1 valori fuori dall'intervallo: celle vuote.").arg(loss_.lost);
        t += "\n\n" + (formula_->toPlainText().trimmed().isEmpty()
                           ? tx("Tornando poi a una precisione più alta le cifre perse non si recuperano; si può solo annullare la modifica.")
                           : tx("I valori vengono dalla formula: tornando a una precisione più alta si ricalcolano."));
        if (QMessageBox::warning(this, tx("Precisione"), t, QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Ok)
            return;
    }
    QDialog::accept();
}

void ColumnDialog::apply(sing::Worksheet& ws) const {
    Column& c = ws.columns[static_cast<size_t>(col_)];
    c.name = ss(name_->text().trimmed());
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
            for (size_t r = 0; r < c.data.size(); ++r) c.text.push_back(c.numberText(r, true));
            c.data.clear();
            c.lo.clear();
        } else {
            c.data.clear();
            c.kind = kind;
            c.setFormat(static_cast<sing::NumberType>(type_->currentData().toInt()), bits_->currentData().toInt());
            for (size_t r = 0; r < c.text.size(); ++r) {
                if (!c.setNumberText(r, ss(qs(c.text[r]).trimmed().replace(',', '.')))) c.setValue(r, sing::kNaN);
            }
            c.text.clear();
        }
        c.kind = kind;
    }
    if (kind == ColumnKind::Number)
        c.setFormat(static_cast<sing::NumberType>(type_->currentData().toInt()), bits_->currentData().toInt());
    c.formula = ss(formula_->toPlainText().trimmed());
    // the formulas that use a renamed column follow it in Project::endEdit
}

// ============================================================ ImportDialog

namespace {
// preview rows above the data
constexpr int kRowUse = 0, kRowRole = 1, kRowName = 2, kRowUnit = 3, kHead = 4;
const ColumnRole kImportRoles[] = {ColumnRole::X,    ColumnRole::Y,     ColumnRole::YErr, ColumnRole::XErr,
                                   ColumnRole::Z,    ColumnRole::Label, ColumnRole::None};
const QColor kHeadBg(236, 241, 248), kBadBg(253, 222, 222), kOffBg(242, 242, 242), kOffFg(170, 170, 170);
}  // namespace

namespace {
QString textOf(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
// the decimal comma: "1,5;" patterns
bool seemsComma(const QString& text) {
    static const QRegularExpression re("\\d,\\d+\\s*[;\\t]");
    return re.match(text).hasMatch();
}
bool comma(const QString& text, Workbook* book, int sheet) {
    return book ? sing::seemsDecimalComma(book->cells(sheet)) : seemsComma(text);
}
sing::ImportResult parse(const QString& text, Workbook* book, int sheet, const sing::ImportOptions& o) {
    return book ? sing::tableFromCells(book->cells(sheet), o.decimal, o.skipRows) : sing::parseTable(ss(text), o);
}
// The sheet in the name, when there are others.
QString sheetName(const Workbook* book, int sheet) { return book && book->sheets().size() > 1 ? book->sheets().value(sheet) : QString(); }
}  // namespace

ImportDialog::~ImportDialog() = default;

ImportDialog::ImportDialog(const QString& path, QWidget* parent, int others, const QString& why, int sheet) : QDialog(parent), path_(path) {
    setWindowTitle(tx("Importa dati — ") + QFileInfo(path).fileName());
    resize(860, 600);
    sheet_ = new QComboBox;
    allSheets_ = new QCheckBox(tx("Importa anche gli altri fogli del file, con le stesse scelte"));
    allSheets_->hide();
    const bool excel = Workbook::is(path);
    if (excel) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        book_ = Workbook::open(path, &bookError_);
        if (book_) {
            sheet_->addItems(book_->sheets());
            // the first with a table, if none is asked for
            for (int i = 0; sheet < 0 && i < sheet_->count(); ++i)
                if (sing::tableFromCells(book_->cells(i), '.', 0).ok) sheet = i;
            sheet_->setCurrentIndex(std::max(0, sheet));
            allSheets_->setVisible(sheet_->count() > 1 && others >= 0);
        }
        QApplication::restoreOverrideCursor();
    } else {
        text_ = textOf(path);
    }

    delim_ = new QComboBox;
    delim_->addItem(tx("Automatico"), "auto");
    delim_->addItem(tx("Tabulazione"), "\t");
    delim_->addItem(tx("Punto e virgola ( ; )"), ";");
    delim_->addItem(tx("Virgola ( , )"), ",");
    delim_->addItem(tx("Spazi"), "space");
    decimal_ = new QComboBox;
    decimal_->addItem(tx("Punto ( . )"), ".");
    decimal_->addItem(tx("Virgola ( , )"), ",");
    if (comma(text_, book_.get(), sheet_->currentIndex())) decimal_->setCurrentIndex(1);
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
    if (excel) {
        top->addWidget(new QLabel(tx("Foglio del file:")));
        top->addWidget(sheet_);
        delim_->hide();
    } else {
        top->addWidget(new QLabel(tx("Separatore:")));
        top->addWidget(delim_);
    }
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
    all_ = new QCheckBox(QString(tx("Usa queste scelte anche per gli altri file (%1)")).arg(others));
    all_->setToolTip(tx("Un file con altre colonne o altre unità verrà chiesto a parte."));
    all_->setChecked(true);
    all_->setVisible(others > 0);
    if (!why.isEmpty()) {
        auto* reason = new QLabel("<span style='color:#a60'>" + why.toHtmlEscaped() + "</span>");
        reason->setWordWrap(true);
        lay->insertWidget(0, reason);
    }
    lay->addWidget(allSheets_);
    lay->addWidget(all_);
    lay->addWidget(bb);

    connect(delim_, &QComboBox::currentIndexChanged, this, &ImportDialog::reparse);
    connect(sheet_, &QComboBox::currentIndexChanged, this, [this](int i) {
        cols_.clear();  // of another table
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const QSignalBlocker quiet(decimal_);
        decimal_->setCurrentIndex(comma(text_, book_.get(), i) ? 1 : 0);
        reparse();
        QApplication::restoreOverrideCursor();
    });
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

bool ImportDialog::choose(const QString& sheet, const QString& decimal, int skip, QString* err) {
    if (!sheet.isEmpty() && book_) {
        const int i = sheet_->findText(sheet, Qt::MatchFixedString);
        if (i < 0) {
            *err = QString(tx("Nel file non c'è il foglio «%1».")).arg(sheet);
            return false;
        }
        sheet_->setCurrentIndex(i);
    }
    if (!decimal.isEmpty()) decimal_->setCurrentIndex(decimal == "," ? 1 : 0);
    if (skip > 0) skip_->setValue(skip);
    *err = qs(parsed_.error);
    return parsed_.ok;
}

void ImportDialog::reparse() {
    sing::ImportOptions o;
    o.delimiter = ss(delim_->currentData().toString());
    o.decimal = decimal_->currentData().toString().at(0).toLatin1();
    o.skipRows = skip_->value();
    if (bookError_.isEmpty()) parsed_ = parse(text_, book_.get(), sheet_->currentIndex(), o);
    else parsed_.error = ss(bookError_);
    // keep the choices when the number of columns does not change
    if (!parsed_.ok || parsed_.columns.size() != cols_.size()) {
        cols_.clear();
        bool hasX = false;
        if (parsed_.ok)
            for (size_t k = 0; k < parsed_.columns.size(); ++k) {
                ColState c;
                const bool words = !parsed_.columns[k].text.empty();
                c.role = words ? ColumnRole::Label : hasX ? ColumnRole::Y : ColumnRole::X;
                hasX = hasX || !words;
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
            const double v = col.data[static_cast<size_t>(r)];
            const bool words = !col.text.empty();
            auto* it = new QTableWidgetItem(words ? qs(col.text[static_cast<size_t>(r)]) : std::isnan(v) ? QString() : QString::number(v, 'g', 10));
            it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            it->setTextAlignment((words ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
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
            it->setBackground(theme::tint(!st.use ? kOffBg : bad ? kBadBg : kHeadBg));
            it->setForeground(theme::tint(st.use ? QColor(Qt::black) : kOffFg));
            it->setToolTip(bad ? tx("Unità non riconosciuta: verrà tenuta come etichetta") : QString());
        }
        for (int r = 0; r < nr; ++r) {
            QTableWidgetItem* it = preview_->item(r + kHead, c);
            if (!it) continue;
            bool on = st.use && r >= r0 && r <= r1;
            it->setForeground(theme::tint(on ? QColor(Qt::black) : kOffFg));
            it->setBackground(theme::tint(st.use ? QColor(Qt::white) : kOffBg));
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
    if (parsed_.skippedRows) s += QString(book_ ? tx(" (%1 righe senza numeri scartate)") : tx(" (%1 righe con un numero diverso di colonne scartate)")).arg(parsed_.skippedRows);
    if (!parsed_.header.empty()) s += QString(tx(", %1 righe di intestazione")).arg(parsed_.header.size());
    s += QString(tx(".<br><b>Si importano %1 colonne, righe %2–%3 (%4 righe).</b>")).arg(used).arg(r0).arg(r1).arg(std::max(0, r1 - r0 + 1));
    if (total > 200) s += tx(" L'anteprima mostra le prime 200 righe.");
    for (const auto& c : parsed_.columns)
        if (!c.note.empty()) s += "<br>" + QString(tx("Le date diventano secondi, contati dalla prima: %1.")).arg(qs(c.note));
    if (book_ && book_->cells(sheet_->currentIndex()).formulasWithoutValue)
        s += tx("<br><span style='color:#a60'>Alcune formule non hanno il loro valore nel file: aprilo in Excel, salvalo e riprova.</span>");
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

bool ImportDialog::forAll() const { return all_->isVisibleTo(this) && all_->isChecked(); }

ImportChoices ImportDialog::choices() const {
    ImportChoices c;
    c.options.delimiter = ss(delim_->currentData().toString());
    c.options.decimal = decimal_->currentData().toString().at(0).toLatin1();
    c.options.skipRows = skip_->value();
    c.comma = comma(text_, book_.get(), sheet_->currentIndex());
    c.workbook = book_ != nullptr;
    c.sheet = sheet_->currentText();
    c.sheetIndex = std::max(0, sheet_->currentIndex());
    c.sheetCount = sheet_->count();
    c.allSheets = allSheets_->isVisibleTo(this) && allSheets_->isChecked();
    c.from = from_->value();
    c.to = to_->value() < to_->maximum() ? to_->value() : 0;
    for (size_t k = 0; k < cols_.size(); ++k) {
        ImportChoices::Col col;
        col.use = cols_[k].use;
        col.role = cols_[k].role;
        col.found = parsed_.columns[k].unit;
        if (cols_[k].name != qs(parsed_.columns[k].longName)) col.name = cols_[k].name;
        if (cols_[k].unit != qs(parsed_.columns[k].unit)) col.unit = cols_[k].unit;
        c.columns.push_back(col);
    }
    return c;
}

ImportedFile ImportDialog::imported() const { return {result(), roles(), sheetName(book_.get(), sheet_->currentIndex()), std::max(0, sheet_->currentIndex())}; }

bool ImportDialog::apply(const QString& path, const ImportChoices& c, ImportedFile& out, QString* why, int sheet) {
    sing::ImportResult& r = out.table;
    std::vector<ColumnRole>& roles = out.roles;
    auto no = [why](const QString& t) {
        *why = t;
        return false;
    };
    if (Workbook::is(path) != c.workbook) return no(tx("Questo file è di un altro tipo: controlla le scelte."));
    std::shared_ptr<Workbook> book;
    QString text;
    if (c.workbook) {
        book = Workbook::open(path, why);
        if (!book) return false;
        if (sheet < 0) sheet = static_cast<int>(book->sheets().indexOf(c.sheet));
        // some programs name the sheet after the file
        if (sheet < 0 && book->sheets().size() == c.sheetCount) sheet = c.sheetIndex;
        if (sheet < 0) return no(QString(tx("Questo file non ha il foglio «%1»: controlla le scelte.")).arg(c.sheet));
    } else {
        text = textOf(path);
    }
    out.sheet = sheetName(book.get(), sheet);
    out.sheetIndex = std::max(0, sheet);
    const sing::ImportResult all = parse(text, book.get(), sheet, c.options);
    if (!all.ok) return no(qs(all.error));
    if (all.columns.size() != c.columns.size())
        return no(QString(tx("Questo file ha %1 colonne e non %2: controlla le scelte.")).arg(all.columns.size()).arg(c.columns.size()));
    if (comma(text, book.get(), sheet) != c.comma) return no(tx("Questo file sembra avere un altro separatore decimale: controlla le scelte."));
    r = {};
    r.ok = true;
    r.header = all.header;
    r.skippedRows = all.skippedRows;
    roles.clear();
    for (size_t k = 0; k < c.columns.size(); ++k) {
        const ImportChoices::Col& w = c.columns[k];
        if (!w.use) continue;
        sing::ImportedColumn col = all.columns[k];
        const auto u = sing::parseUnit(col.unit), v = sing::parseUnit(w.found);
        // another prefix is read as it is; another quantity is another column
        if (col.unit != w.found && !(u.ok && v.ok && !col.unit.empty() && !w.found.empty() && u.unit.dim == v.unit.dim && !w.unit))
            return no(QString(tx("In questo file la colonna %1 ha un'altra unità: controlla le scelte.")).arg(k + 1));
        if (w.name) col.longName = ss(*w.name);
        if (w.unit) col.unit = ss(*w.unit);
        const size_t end = c.to > 0 ? std::min(col.data.size(), static_cast<size_t>(c.to)) : col.data.size();
        const size_t from = static_cast<size_t>(c.from - 1);
        if (!col.text.empty() && from < end) col.text = std::vector<std::string>(col.text.begin() + static_cast<long>(from), col.text.begin() + static_cast<long>(end));
        if (from >= end) return no(tx("Questo file ha meno righe di quelle scelte: controlla le scelte."));
        col.data = std::vector<double>(col.data.begin() + static_cast<long>(from), col.data.begin() + static_cast<long>(end));
        r.columns.push_back(std::move(col));
        roles.push_back(w.role);
    }
    return true;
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
        if (const auto& t = parsed_.columns[k].text; r0 < std::min(r1, t.size()))
            c.text.assign(t.begin() + static_cast<long>(r0), t.begin() + static_cast<long>(std::min(r1, t.size())));
        c.note = parsed_.columns[k].note;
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

GraphPropertiesDialog::GraphPropertiesDialog(const GraphSpec& g, int layer, const Project* project, const PlotWidget* plot,
                                             QWidget* parent)
    : QDialog(parent), g_(g), project_(project), plot_(plot), layer_(std::clamp(layer, 0, static_cast<int>(g.layers.size()) - 1)) {
    setWindowTitle(tx("Proprietà del grafico — ") + g.name);
    resize(760, 720);
    layerBox_ = new QComboBox;
    for (int i = 0; i < g_.layers.size(); ++i)
        layerBox_->addItem(QString(tx("Strato %1%2")).arg(i + 1).arg(g_.layers[i].title.isEmpty() ? "" : " — " + g_.layers[i].title));
    layerBox_->setCurrentIndex(layer_);
    title_ = new QLineEdit;

    auto* axes = new QGroupBox(tx("Assi"));
    auto* grid = new QGridLayout(axes);
    const bool solid = g_.layers[layer_].space.on;
    const QString names[] = {"X", "Y", solid ? QString("Z") : tx("Y destra")};
    grid->addWidget(new QLabel(tx("Titolo (vuoto = automatico)")), 0, 1);
    grid->addWidget(new QLabel(tx("Auto")), 0, 2);
    grid->addWidget(new QLabel(tx("Min")), 0, 3);
    grid->addWidget(new QLabel(tx("Max")), 0, 4);
    grid->addWidget(new QLabel(tx("Un numero ogni")), 0, 5);
    grid->addWidget(new QLabel(tx("Log")), 0, 6);
    grid->addWidget(new QLabel(tx("Inverso")), 0, 7);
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
        a.step = new QLineEdit;
        a.step->setMaximumWidth(110);
        a.step->setPlaceholderText(tx("automatico"));
        a.step->setToolTip(tx("La distanza fra un numero e il successivo, nell'unità dell'asse. Su un asse logaritmico: quante decadi. Vuoto: automatico."));
        grid->addWidget(a.step, k + 1, 5);
        grid->addWidget(new QLabel(names[k]), k + 1, 0);
        grid->addWidget(a.title, k + 1, 1);
        grid->addWidget(a.autoR, k + 1, 2);
        grid->addWidget(a.min, k + 1, 3);
        grid->addWidget(a.max, k + 1, 4);
        grid->addWidget(a.log, k + 1, 6);
        grid->addWidget(a.rev, k + 1, 7);
        // writing an interval is enough to use it
        for (QLineEdit* e : {a.min, a.max}) connect(e, &QLineEdit::textEdited, this, [a] { a.autoR->setChecked(false); });
    }
    equal_ = new QCheckBox(tx("Stessa scala su X e Y (Nyquist)"));
    legend_ = new QCheckBox(tx("Legenda"));
    grid_ = new QCheckBox(tx("Griglia"));
    grid_->setVisible(!solid);  // in space it is among the looks
    units_ = new QComboBox;
    for (UnitStyle s : {UnitStyle::Square, UnitStyle::Round, UnitStyle::Slash})
        units_->addItem(titleWithUnit(tx("Grandezza"), tx("unità"), s), static_cast<int>(s));
    units_->setToolTip(tx("Come i titoli automatici degli assi scrivono l'unità. Un titolo scritto a mano resta com'è."));
    auto* opts = new QHBoxLayout;
    opts->addWidget(equal_);
    opts->addWidget(legend_);
    opts->addWidget(grid_);
    opts->addStretch(1);
    opts->addWidget(new QLabel(tx("Unità negli assi:")));
    opts->addWidget(units_);

    auto* sbox = new QGroupBox(tx("Serie"));
    seriesList_ = new QListWidget;
    seriesList_->setMaximumWidth(220);
    sName_ = new QLineEdit;
    sName_->setPlaceholderText(tx("dal commento o dal nome lungo della colonna"));
    sName_->setToolTip(tx("Pedice: H/d2/dO. Apice: cm/u-2/u. Grassetto /b…/b, corsivo /i…/i, lettere greche /g…/g."));
    sStyle_ = new QComboBox;
    sStyle_->addItems({tx("Linea"), tx("Dispersione"), tx("Linea + simboli"), solid ? tx("Steli") : tx("Colonne"), solid ? tx("Superficie") : tx("Mappa di colore")});
    sSymbol_ = new QComboBox;
    sSymbol_->addItems({tx("Nessuno"), tx("Cerchio"), tx("Quadrato"), tx("Triangolo"), tx("Rombo"), tx("Croce"), tx("Più"),
                       tx("Cerchio vuoto"), tx("Quadrato vuoto"), tx("Triangolo vuoto"), tx("Rombo vuoto")});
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
    sSheet_ = new QComboBox;
    sX_ = new QComboBox;
    sY_ = new QComboBox;
    sErr_ = new QComboBox;
    sErrX_ = new QComboBox;
    sZ_ = new QComboBox;
    sZ_->setObjectName("zColumn");
    sZ_->setToolTip(tx("Il numero che dà il colore: di ogni simbolo, o della mappa. La scala dei colori si cambia con il tasto destro sul grafico."));
    for (QComboBox* c : {sSheet_, sX_, sY_, sErr_, sErrX_, sZ_}) c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    for (const auto& w : project_->sheets) sSheet_->addItem(qs(w->name), QVariant::fromValue(w->id));
    sFrom_ = new QSpinBox;
    sTo_ = new QSpinBox;
    for (QSpinBox* b : {sFrom_, sTo_}) {
        b->setRange(0, 100000000);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    sFrom_->setSpecialValueText(tx("prima"));
    sTo_->setSpecialValueText(tx("ultima"));
    auto* rowsLay = new QHBoxLayout;
    rowsLay->addWidget(sFrom_);
    rowsLay->addWidget(new QLabel("–"));
    rowsLay->addWidget(sTo_);
    connect(sSheet_, &QComboBox::activated, this, [this] {
        if (series_ < 0) return;
        SeriesSpec& s = g_.layers[layer_].series[series_];
        const quint64 id = sSheet_->currentData().toULongLong();
        if (id == s.sheet) return;
        s.sheet = id;
        s.xCol = s.yCol = s.errCol = s.errXCol = s.zCol = 0;
        s.zCols.clear();
        s.zAt.clear();
        if (const sing::Worksheet* w = project_->sheet(id))
            for (size_t c = 0; c < w->columns.size(); ++c)
                if (w->columns[c].kind == ColumnKind::Number && w->columns[c].role == ColumnRole::Y) {
                    s.yCol = w->columns[c].id;
                    const int x = w->xFor(static_cast<int>(c));
                    s.xCol = x >= 0 ? w->columns[static_cast<size_t>(x)].id : 0;
                    break;
                }
        loadSeries();
        storeSeries();
        showInList(series_);
    });
    for (QComboBox* c : {sX_, sY_, sErr_, sErrX_, sZ_})
        connect(c, &QComboBox::activated, this, [this] {
            storeSeries();
            showInList(series_);
        });
    auto* sf = new QFormLayout;
    sf->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    sf->addRow(tx("Foglio:"), sSheet_);
    sf->addRow("X:", sX_);
    sf->addRow("Y:", sY_);
    auto* errors = new QHBoxLayout;
    errors->addWidget(sErr_, 1);
    errors->addWidget(new QLabel(tx("su X:")));
    errors->addWidget(sErrX_, 1);
    sf->addRow(tx("Errore su Y:"), errors);
    sf->addRow(solid ? tx("Altezza (Z):") : tx("Colore da (Z):"), sZ_);
    if (solid) {
        sf->setRowVisible(errors, false);
        sY2_->hide();
    }
    sf->addRow(tx("Righe, da – a:"), rowsLay);
    sf->addRow(tx("Nome:"), sName_);
    sf->addRow(tx("Stile:"), sStyle_);
    sf->addRow(tx("Colore:"), sColor_);
    sf->addRow(tx("Spessore linea:"), sWidth_);
    sf->addRow(tx("Tratto:"), sPen_);
    sf->addRow(tx("Simbolo:"), sSymbol_);
    sf->addRow(tx("Dimensione simbolo:"), sSize_);
    sEvery_ = new QSpinBox;
    sEvery_->setObjectName("symbolEvery");
    sEvery_->setRange(0, 1000000);
    sEvery_->setSpecialValueText(tx("Auto"));
    sEvery_->setToolTip(tx("1 = un simbolo su ogni riga di dati, 10 = uno ogni dieci. Auto li distanzia da solo secondo lo spazio nel grafico."));
    sf->addRow(tx("Un simbolo ogni (righe):"), sEvery_);
    // a line with symbols is a style of its own: the two choices follow each other
    connect(sSymbol_, &QComboBox::activated, this, [this](int i) {
        const auto style = static_cast<SeriesStyle>(sStyle_->currentIndex());
        if (i == 0) sStyle_->setCurrentIndex(static_cast<int>(SeriesStyle::Line));
        else if (style == SeriesStyle::Line) {
            sStyle_->setCurrentIndex(static_cast<int>(SeriesStyle::LineSymbol));
            if (sEvery_->value() == 1) sEvery_->setValue(0);
        }
        symbolFields();
    });
    connect(sStyle_, &QComboBox::activated, this, [this](int i) {
        if (series_ < 0) return;
        const auto style = static_cast<SeriesStyle>(i);
        const bool none = sSymbol_->currentIndex() == 0;
        if (style == SeriesStyle::Map && sZ_->isEnabled() && sZ_->currentIndex() == 0) {
            // the column that is a Z, or else the first one not used yet
            const sing::Worksheet* w = project_->sheet(g_.layers[layer_].series[series_].sheet);
            int found = -1;
            for (int k = 1; w && k < sZ_->count(); ++k) {
                const quint64 id = sZ_->itemData(k).toULongLong();
                const Column* c = w->byId(id);
                if (c && c->role == ColumnRole::Z) {
                    found = k;
                    break;
                }
                if (found < 0 && id != sX_->currentData().toULongLong() && id != sY_->currentData().toULongLong()) found = k;
            }
            if (found > 0) sZ_->setCurrentIndex(found);
        }
        if (style == SeriesStyle::Line || style == SeriesStyle::Columns || style == SeriesStyle::Map) {
            storeSeries();  // the shape, for when the symbols come back
            sSymbol_->setCurrentIndex(0);
        } else if (none) {
            sSymbol_->setCurrentIndex(static_cast<int>(g_.layers[layer_].series[series_].symbol) + 1);
            if (style == SeriesStyle::LineSymbol && sEvery_->value() == 1) sEvery_->setValue(0);
        }
        symbolFields();
    });
    auto* checks = new QHBoxLayout;
    for (QCheckBox* b : {sY2_, sNeg_, sLegend_}) checks->addWidget(b);
    checks->addStretch(1);
    sf->addRow("", checks);
    auto* add = new QPushButton(tx("Aggiungi serie"));
    add->setEnabled(!project_->sheets.empty());
    connect(add, &QPushButton::clicked, this, &GraphPropertiesDialog::addSeries);
    auto* remove = new QPushButton(tx("Rimuovi serie"));
    auto* ll = new QVBoxLayout;
    ll->addWidget(seriesList_, 1);
    ll->addWidget(add);
    ll->addWidget(remove);
    auto* sl = new QHBoxLayout(sbox);
    sl->addLayout(ll);
    sl->addLayout(sf, 1);
    connect(remove, &QPushButton::clicked, this, [this] {
        if (series_ < 0) return;
        g_.layers[layer_].removeSeries(series_);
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
        double lo = specs[k]->min, hi = specs[k]->max;
        if (plot_ && specs[k]->autoRange) plot_->shownRange(layer_, k, lo, hi);
        ax_[k].min->setText(prefs::inGraph(numText(lo)));
        ax_[k].max->setText(prefs::inGraph(numText(hi)));
        ax_[k].step->setText(specs[k]->step > 0 ? prefs::inGraph(numText(specs[k]->step)) : QString());
        ax_[k].log->setChecked(specs[k]->log);
        ax_[k].rev->setChecked(specs[k]->reversed);
    }
    equal_->setChecked(L.equalAspect);
    legend_->setChecked(L.legend);
    grid_->setChecked(L.grid);
    units_->setCurrentIndex(units_->findData(static_cast<int>(L.unitStyle)));
    seriesList_->clear();
    for (int i = 0; i < L.series.size(); ++i) {
        seriesList_->addItem(new QListWidgetItem);
        showInList(i);
    }
    // still loading: the fields hold another series, not to be stored in this one
    series_ = L.series.isEmpty() ? -1 : std::clamp(series_, 0, static_cast<int>(L.series.size()) - 1);
    seriesList_->setCurrentRow(series_);
    loading_ = false;
    loadSeries();
}

QString GraphPropertiesDialog::seriesTitle(const SeriesSpec& s, int index) const {
    if (!s.name.isEmpty()) return s.name;
    if (const sing::Worksheet* w = s.sheet ? project_->sheet(s.sheet) : nullptr)
        if (const Column* c = w->byId(s.zCols.isEmpty() ? s.yCol : s.zCols.first())) return qs(w->name) + " · " + qs(c->displayName());
    return QString(tx("Serie %1")).arg(index + 1);
}

void GraphPropertiesDialog::showInList(int i) {
    const SeriesSpec& s = g_.layers[layer_].series[i];
    QPixmap pm(14, 14);
    pm.fill(s.color);
    seriesList_->item(i)->setText(seriesTitle(s, i));
    seriesList_->item(i)->setToolTip(seriesTitle(s, i));
    seriesList_->item(i)->setIcon(QIcon(pm));
}

void GraphPropertiesDialog::addSeries() {
    storeSeries();
    storeLayer();
    LayerSpec& L = g_.layers[layer_];
    SeriesSpec s;
    if (series_ >= 0 && series_ < L.series.size()) s = L.series[series_];
    const SeriesStyle style = s.style;
    const quint64 near = s.sheet;
    s = SeriesSpec{};
    s.style = style;
    // the first Y column not drawn yet, looking in the sheet of the current series first
    auto drawn = [&](quint64 sheet, quint64 col) {
        return std::any_of(L.series.begin(), L.series.end(), [&](const SeriesSpec& o) { return o.sheet == sheet && o.yCol == col; });
    };
    std::vector<const sing::Worksheet*> sheets;
    for (const auto& w : project_->sheets) sheets.insert(w->id == near ? sheets.begin() : sheets.end(), w.get());
    for (bool repeat : {false, true})
        for (const sing::Worksheet* w : sheets)
            for (size_t c = 0; c < w->columns.size() && !s.sheet; ++c) {
                const Column& col = w->columns[c];
                if (col.kind != ColumnKind::Number || col.role != ColumnRole::Y || col.data.empty()) continue;
                if (!repeat && drawn(w->id, col.id)) continue;
                s.sheet = w->id;
                s.yCol = col.id;
                const int x = w->xFor(static_cast<int>(c));
                s.xCol = x >= 0 ? w->columns[static_cast<size_t>(x)].id : 0;
            }
    if (!s.sheet) {
        QMessageBox::information(this, windowTitle(), tx("Nessun foglio ha una colonna Y con dei numeri da disegnare."));
        return;
    }
    const int n = static_cast<int>(L.series.size());
    s.color = seriesColor(n);
    s.symbol = static_cast<SymbolShape>(n % 6);
    L.series.append(s);
    if (n == 1) L.legend = true;
    series_ = n;
    loadLayer();
}

void GraphPropertiesDialog::fillColumns(quint64 sheet) {
    const sing::Worksheet* w = sheet ? project_->sheet(sheet) : nullptr;
    for (QComboBox* c : {sX_, sY_, sErr_, sErrX_, sZ_}) c->clear();
    sX_->addItem(tx("numero di riga"), QVariant::fromValue<quint64>(0));
    for (QComboBox* c : {sErr_, sErrX_, sZ_}) c->addItem(tx("nessuno"), QVariant::fromValue<quint64>(0));
    if (!w) return;
    for (const Column& c : w->columns) {
        if (c.kind != ColumnKind::Number) continue;
        const QString t = qs(c.name) + (c.longName.empty() ? QString() : " — " + qs(c.longName)) +
                          (c.unit.empty() ? QString() : " (" + qs(c.unit) + ")");
        for (QComboBox* b : {sX_, sY_, sErr_, sErrX_, sZ_}) b->addItem(t, QVariant::fromValue(c.id));
    }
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
        const QString every = ax_[k].step->text().trimmed().replace(',', '.');
        bool ok3 = false;
        const double step = every.toDouble(&ok3);
        if (every.isEmpty()) specs[k]->step = 0;
        else if (ok3 && std::isfinite(step) && step > 0) specs[k]->step = step;
        specs[k]->log = ax_[k].log->isChecked();
        specs[k]->reversed = ax_[k].rev->isChecked();
    }
    L.equalAspect = equal_->isChecked();
    L.legend = legend_->isChecked();
    L.grid = grid_->isChecked();
    L.unitStyle = static_cast<UnitStyle>(units_->currentData().toInt());
}

void GraphPropertiesDialog::symbolFields() {
    const bool on = series_ >= 0;
    const bool map = sStyle_->currentIndex() == static_cast<int>(SeriesStyle::Map);
    for (QWidget* w : std::initializer_list<QWidget*>{sColor_, sWidth_, sPen_, sLegend_}) w->setEnabled(on && (!map || (w == sColor_ && g_.layers[layer_].space.on)));
    sSymbol_->setEnabled(on && !map && sStyle_->currentIndex() != static_cast<int>(SeriesStyle::Columns));
    sSize_->setEnabled(on && sSymbol_->currentIndex() > 0);
    sEvery_->setEnabled(on && sSymbol_->currentIndex() > 0);
}

void GraphPropertiesDialog::loadSeries() {
    bool on = series_ >= 0 && series_ < g_.layers[layer_].series.size();
    for (QWidget* w : std::initializer_list<QWidget*>{sName_, sStyle_, sSymbol_, sPen_, sWidth_, sSize_, sEvery_, sY2_, sNeg_, sLegend_, sColor_, sFrom_, sTo_})
        w->setEnabled(on);
    // the series of an analysis carry their own numbers
    const bool own = !on || g_.layers[layer_].series[series_].sheet == 0;
    for (QWidget* w : std::initializer_list<QWidget*>{sSheet_, sX_, sY_, sErr_, sErrX_, sZ_}) w->setEnabled(!own);
    // a map from a table has its Y and Z in many columns
    const bool table = on && !g_.layers[layer_].series[series_].zCols.isEmpty();
    if (table)
        for (QWidget* w : std::initializer_list<QWidget*>{sY_, sErr_, sErrX_, sZ_, sStyle_}) w->setEnabled(w == sStyle_ && g_.layers[layer_].space.on);
    if (!on) {
        fillColumns(0);
        sSheet_->setCurrentIndex(-1);
        return;
    }
    const SeriesSpec& s = g_.layers[layer_].series[series_];
    fillColumns(s.sheet);
    sSheet_->setCurrentIndex(own ? -1 : sSheet_->findData(QVariant::fromValue(s.sheet)));
    sX_->setCurrentIndex(own ? -1 : sX_->findData(QVariant::fromValue(s.xCol)));
    sY_->setCurrentIndex(own ? -1 : sY_->findData(QVariant::fromValue(s.yCol)));
    sErr_->setCurrentIndex(own ? -1 : sErr_->findData(QVariant::fromValue(s.errCol)));
    sErrX_->setCurrentIndex(own ? -1 : sErrX_->findData(QVariant::fromValue(s.errXCol)));
    sZ_->setCurrentIndex(own || table ? -1 : sZ_->findData(QVariant::fromValue(s.zCol)));
    if (table) sY_->setCurrentIndex(-1);
    sFrom_->setValue(s.firstRow);
    sTo_->setValue(s.lastRow);
    sName_->setText(s.name);
    sStyle_->setCurrentIndex(static_cast<int>(s.style));
    const bool symbols = s.style == SeriesStyle::Scatter || s.style == SeriesStyle::LineSymbol;
    sSymbol_->setCurrentIndex(symbols ? static_cast<int>(s.symbol) + 1 : 0);
    sPen_->setCurrentIndex(std::clamp(static_cast<int>(s.pen) - 1, 0, 3));
    sWidth_->setValue(s.width);
    sSize_->setValue(s.symbolSize);
    sEvery_->setValue(s.symbolEvery);
    symbolFields();
    sY2_->setChecked(s.y2);
    sNeg_->setChecked(s.negateY);
    sLegend_->setChecked(s.inLegend);
    theme::keepColours(sColor_);
    sColor_->setStyleSheet(QString("background:%1; color:%2").arg(s.color.name(), s.color.lightness() > 140 ? "black" : "white"));
}

void GraphPropertiesDialog::storeSeries() {
    if (series_ < 0 || series_ >= g_.layers[layer_].series.size()) return;
    SeriesSpec& s = g_.layers[layer_].series[series_];
    // a column that is gone has no entry: the series keeps it
    if (s.sheet) {
        if (sX_->currentIndex() >= 0) s.xCol = sX_->currentData().toULongLong();
        if (sY_->currentIndex() >= 0) s.yCol = sY_->currentData().toULongLong();
        if (sErr_->currentIndex() >= 0) s.errCol = sErr_->currentData().toULongLong();
        if (sErrX_->currentIndex() >= 0) s.errXCol = sErrX_->currentData().toULongLong();
        if (sZ_->currentIndex() >= 0) s.zCol = sZ_->currentData().toULongLong();
    }
    s.firstRow = sFrom_->value();
    s.lastRow = sTo_->value();
    if (s.lastRow && s.firstRow > s.lastRow) std::swap(s.firstRow, s.lastRow);
    s.name = sName_->text();
    s.style = static_cast<SeriesStyle>(sStyle_->currentIndex());
    if (sSymbol_->currentIndex() > 0) s.symbol = static_cast<SymbolShape>(sSymbol_->currentIndex() - 1);
    s.pen = static_cast<Qt::PenStyle>(sPen_->currentIndex() + 1);
    s.width = sWidth_->value();
    s.symbolSize = sSize_->value();
    s.symbolEvery = sEvery_->value();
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
        "<li>C è tutta la colonna C, riga per riga; C(1) è la sola cella della riga 1: B/C(1) divide tutta B per quel valore.</li>"
        "<li>$area è la costante «area» del foglio Costanti, nel navigatore del progetto: vale in tutti i fogli, con la sua unità.</li>"
        "<li>Numeri complessi: 3+4i, 2i; l'unità immaginaria si scrive 1i, perché i da solo è il numero di riga. re, im, arg, abs e conj ne danno le parti.</li>"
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
