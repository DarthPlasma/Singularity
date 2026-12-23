#include "app/Lang.h"
#include "app/Analysis.h"
#include "app/Batch.h"
#include "app/Electro.h"
#include "app/Fits.h"
#include "app/Results.h"
#include "app/Signals.h"
#include "app/Statistics.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>
#include <set>

#include "app/EisWindow.h"
#include "app/GraphWindow.h"
#include "app/MainWindow.h"
#include "app/CalibrationDialog.h"
#include "app/ChromWindow.h"
#include "app/PeaksWindow.h"
#include "app/VoltWindow.h"
#include "app/WorksheetWindow.h"
#include "electro/kinetics.h"
#include "stats/stats.h"
#include "volt/volt.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;
namespace st = sing::stats;

namespace analysis {
namespace {

struct Sel {
    WorksheetWindow* win = nullptr;
    Worksheet* w = nullptr;
    QList<int> cols;  // numeric columns only
};

Sel selection(MainWindow& mw, int minCols = 1, const QString& what = tx("una colonna")) {
    Sel s;
    s.win = mw.lastSheetWindow();
    if (!s.win || !(s.w = s.win->sheet())) {
        QMessageBox::information(&mw, tx("Analisi"), tx("Apri un foglio e seleziona ") + what + ".");
        return {};
    }
    for (int c : s.win->selectedColumns())
        if (c >= 0 && c < static_cast<int>(s.w->columns.size()) && s.w->columns[static_cast<size_t>(c)].kind == ColumnKind::Number)
            s.cols << c;
    if (s.cols.size() < minCols) {
        QMessageBox::information(&mw, tx("Analisi"), tx("Seleziona ") + what + tx(" nel foglio «") + qs(s.w->name) + "».");
        return {};
    }
    return s;
}

const Column& col(const Sel& s, int c) { return s.w->columns[static_cast<size_t>(c)]; }

// paired finite (x, y) of a Y column with its X column
bool xyOf(const Worksheet& w, int yc, std::vector<double>& x, std::vector<double>& y, int* xcOut = nullptr) {
    int xc = w.xFor(yc);
    if (xcOut) *xcOut = xc;
    const Column& Y = w.columns[static_cast<size_t>(yc)];
    x.clear();
    y.clear();
    for (size_t i = 0; i < Y.data.size(); ++i) {
        double xv = xc >= 0 ? w.columns[static_cast<size_t>(xc)].value(i) : static_cast<double>(i + 1);
        if (Y.isOut(i) || (xc >= 0 && w.columns[static_cast<size_t>(xc)].isOut(i))) continue;
        if (std::isfinite(xv) && std::isfinite(Y.data[i])) {
            x.push_back(xv);
            y.push_back(Y.data[i]);
        }
    }
    return x.size() >= 2;
}

std::vector<double> finiteOf(const Column& c) {
    std::vector<double> v;
    for (double x : c.kept())
        if (std::isfinite(x)) v.push_back(x);
    return v;
}

// ================================================================ statistics

void descriptive(MainWindow& mw) {
    Sel s = selection(mw, 1, tx("una o più colonne"));
    if (!s.w) return;
    QStringList names{"N", tx("Mancanti"), tx("Media"), tx("Deviazione standard"), tx("Errore std della media"), tx("Varianza"), tx("Minimo"),
                      tx("1° quartile"), tx("Mediana"), tx("3° quartile"), tx("Massimo"), tx("Intervallo"), tx("Scarto interquartile"), tx("Somma"),
                      tx("Asimmetria"), tx("Curtosi (eccesso)"), tx("Coeff. di variazione (%)")};
    Worksheet* out = mw.project()->addSheet(tx("Statistica ") + qs(s.w->name));
    addText(out, tx("Statistica"), names);
    QList<QStringList> rows;
    QStringList head{""};
    for (int c : s.cols) head << "<b>" + qs(col(s, c).displayName()).toHtmlEscaped() + "</b>";
    rows << head;
    std::vector<st::Descriptive> ds;
    for (int c : s.cols) {
        st::Descriptive d = st::describe(col(s, c).kept());
        ds.push_back(d);
        addCol(out, ColumnRole::Y, qs(col(s, c).displayName()), col(s, c).unit,
               {double(d.n), double(d.missing), d.mean, d.sd, d.sem, d.variance, d.min, d.q1, d.median, d.q3, d.max, d.range,
                d.iqr, d.sum, d.skewness, d.kurtosis, d.cv});
    }
    for (int r : {0, 2, 3, 4, 6, 8, 10}) {
        QStringList row{names[r]};
        for (size_t k = 0; k < ds.size(); ++k) row << num(out->columns[k + 1].data[static_cast<size_t>(r)]);
        rows << row;
    }
    finish(mw, out);
    mw.log(tx("Statistica descrittiva — ") + qs(s.w->name), table(rows));
}

void histogramOf(MainWindow& mw) {
    Sel s = selection(mw);
    if (!s.w) return;
    bool ok = false;
    int bins = QInputDialog::getInt(&mw, tx("Istogramma"), tx("Numero di classi (0 = automatico, Freedman–Diaconis):"), 0, 0, 1000, 1, &ok);
    if (!ok) return;
    for (int c : s.cols) {
        const Column& C = col(s, c);
        st::Histogram h = st::histogram(finiteOf(C), bins);
        if (h.counts.empty()) continue;
        Worksheet* out = mw.project()->addSheet(tx("Istogramma ") + qs(C.displayName()));
        std::vector<double> lo(h.edges.begin(), h.edges.end() - 1), hi(h.edges.begin() + 1, h.edges.end());
        addCol(out, ColumnRole::X, tx("Centro classe"), C.unit, h.centers);
        addCol(out, ColumnRole::Y, tx("Conteggio"), "", h.counts);
        addCol(out, ColumnRole::None, tx("Da"), C.unit, lo);
        addCol(out, ColumnRole::None, "A", C.unit, hi);
        const std::string n = out->columns[1].name;  // B, unless a constant has that name
        out->addColumn(ColumnRole::Y, ss(tx("Frequenza relativa")), "%").formula = "100*" + n + "/sum(" + n + ")";
        out->addColumn(ColumnRole::Y, ss(tx("Cumulata")), "%").formula = "cumsum(" + out->columns[4].name + ")";
        finish(mw, out);
        graphOf(mw, out, tx("Istogramma di ") + qs(C.displayName()), {{0, 1, SeriesStyle::Columns}});
        mw.log(tx("Istogramma — ") + qs(C.displayName()),
               QString(tx("%1 classi di ampiezza %2 %3")).arg(h.counts.size()).arg(num(h.binWidth)).arg(qs(C.unit)));
    }
}

void correlation(MainWindow& mw) {
    Sel s = selection(mw, 2, tx("almeno due colonne"));
    if (!s.w) return;
    QList<QStringList> rows;
    rows << QStringList{"<b>Coppia</b>", tx("<b>Pearson r</b>"), "<b>p</b>", tx("<b>Spearman ρ</b>"), "<b>p</b>", "<b>N</b>"};
    for (int a = 0; a < s.cols.size(); ++a)
        for (int b = a + 1; b < s.cols.size(); ++b) {
            const Column &A = col(s, s.cols[a]), &B = col(s, s.cols[b]);
            st::Correlation p = st::pearson(A.kept(), B.kept()), r = st::spearman(A.kept(), B.kept());
            rows << QStringList{qs(A.displayName()) + " – " + qs(B.displayName()), num(p.r, 4), num(p.p, 3), num(r.r, 4),
                                num(r.p, 3), QString::number(p.n)};
        }
    mw.log(tx("Correlazione — ") + qs(s.w->name), table(rows));
}

void tTest(MainWindow& mw) {
    Sel s = selection(mw, 1, tx("una colonna (o due da confrontare)"));
    if (!s.w) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("Test t di Student"));
    auto* kind = new QComboBox;
    kind->addItems({tx("Un campione (media = valore)"), tx("Due campioni, varianze uguali"), tx("Due campioni, Welch"), tx("Appaiato")});
    kind->setCurrentIndex(s.cols.size() >= 2 ? 2 : 0);
    auto* mu = new QDoubleSpinBox;
    mu->setRange(-1e12, 1e12);
    mu->setDecimals(6);
    auto* f = new QFormLayout(&d);
    f->addRow(tx("Test:"), kind);
    f->addRow(tx("Valore atteso (un campione):"), mu);
    f->addRow(new QLabel(QString(tx("Colonne: %1")).arg(qs(col(s, s.cols[0]).displayName()) +
                                                    (s.cols.size() > 1 ? ", " + qs(col(s, s.cols[1]).displayName()) : ""))));
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    int k = kind->currentIndex();
    if (k > 0 && s.cols.size() < 2) {
        QMessageBox::information(&mw, tx("Test t"), tx("Per questo test seleziona due colonne."));
        return;
    }
    const auto x = col(s, s.cols[0]).kept();
    st::TTest t = k == 0 ? st::tTestOneSample(x, mu->value())
                 : k == 3 ? st::tTestPaired(x, col(s, s.cols[1]).kept())
                          : st::tTestTwoSample(x, col(s, s.cols[1]).kept(), k == 1);
    QString verdict = t.p < 0.05 ? tx("differenza significativa al 5%") : tx("differenza non significativa al 5%");
    mw.log(tx("Test t — ") + kind->currentText(),
           table({{"t", num(t.t, 5)},
                  {tx("gradi di libertà"), num(t.dof, 4)},
                  {tx("p (due code)"), num(t.p, 4)},
                  {tx("medie"), num(t.mean1) + (k == 0 ? QString(tx(" (atteso %1)")).arg(num(mu->value())) : " / " + num(t.mean2))},
                  {tx("differenza"), num(t.diff)},
                  {tx("IC 95% della differenza"), num(t.ciLow) + " … " + num(t.ciHigh)}}) +
               "<b>" + verdict + "</b>");
}

// ================================================================== fits

void fitResult(MainWindow& mw, const Sel& s, int yc, const QString& title, const std::vector<double>& x,
               const std::vector<double>& y, const std::function<double(double)>& model, const QString& htmlParams, const Spread& spread = {}) {
    int xc = s.w->xFor(yc);
    const Column& Y = col(s, yc);
    std::string xu = xc >= 0 ? s.w->columns[static_cast<size_t>(xc)].unit : "";
    QString xn = xc >= 0 ? qs(s.w->columns[static_cast<size_t>(xc)].displayName()) : tx("Riga");
    Worksheet* out = mw.project()->addSheet(title + " " + qs(Y.displayName()));
    std::vector<double> fy, res;
    for (size_t i = 0; i < x.size(); ++i) {
        fy.push_back(model(x[i]));
        res.push_back(y[i] - fy.back());
    }
    // smooth curve on 400 points
    double a = *std::min_element(x.begin(), x.end()), b = *std::max_element(x.begin(), x.end());
    std::vector<double> cx, cy;
    for (int i = 0; i <= 400; ++i) {
        cx.push_back(a + (b - a) * i / 400.0);
        cy.push_back(model(cx.back()));
    }
    addCol(out, ColumnRole::X, xn, xu, x);
    addCol(out, ColumnRole::Y, qs(Y.displayName()), Y.unit, y);
    addCol(out, ColumnRole::Y, tx("Modello"), Y.unit, fy);
    addCol(out, ColumnRole::Y, tx("Residuo"), Y.unit, res);
    addCol(out, ColumnRole::X, xn + tx(" (curva)"), xu, cx);
    addCol(out, ColumnRole::Y, tx("Curva del modello"), Y.unit, cy);
    const int band = addBands(out, cx, cy, spread, Y.unit);
    finish(mw, out);
    GraphWindow* g = graphOf(mw, out, title, {{0, 1, SeriesStyle::Scatter}, {4, 5, SeriesStyle::Line}});
    if (g && g->graph()) {
        redrawn(mw, g, [&](LayerSpec& L) {
            L.series[1].color = QColor(214, 39, 40);
            drawBands(L, *out, 4, band);
        });
    }
    std::set<size_t> left = Y.masked;
    if (xc >= 0) left.insert(s.w->columns[static_cast<size_t>(xc)].masked.begin(), s.w->columns[static_cast<size_t>(xc)].masked.end());
    for (size_t r = 0; r < Y.data.size(); ++r)
        if (Y.isFiltered(r)) left.insert(r);
    mw.log(title + " — " + qs(Y.displayName()),
           htmlParams + (left.empty() ? QString() : "<br>" + QString(tx("Punti esclusi: %1")).arg(left.size())));
}

std::function<std::vector<double>(const std::vector<double>&)> each(const std::function<double(double)>& f) {
    return [f](const std::vector<double>& x) {
        std::vector<double> y;
        for (double v : x) y.push_back(f(v));
        return y;
    };
}

void linearFit(MainWindow& mw) {
    Sel s = selection(mw, 1, tx("una colonna Y"));
    if (!s.w) return;
    for (int yc : s.cols) {
        if (col(s, yc).role == ColumnRole::X) continue;
        std::vector<double> x, y;
        if (!xyOf(*s.w, yc, x, y)) continue;
        lastFit() = {{}, "lineare", {}, {}};
        st::LinearFit f = st::linearRegression(x, y);
        int xc = s.w->xFor(yc);
        sing::Unit uy = col(s, yc).parsedUnit().unit, ux = xc >= 0 ? s.w->columns[static_cast<size_t>(xc)].parsedUnit().unit : sing::Unit{};
        QString su = qs((uy / ux).pretty()), iu = qs(uy.pretty());
        QString html = table({{tx("pendenza"), num(f.slope, 6) + " ± " + num(f.seSlope, 3) + " " + su},
                              {tx("intercetta"), num(f.intercept, 6) + " ± " + num(f.seIntercept, 3) + " " + iu},
                              {"R²", num(f.r2, 6)},
                              {tx("R² corretto"), num(f.adjR2, 6)},
                              {tx("p (pendenza)"), num(f.pSlope, 3)},
                              {"N", QString::number(f.n)}});
        fitResult(mw, s, yc, tx("Regressione lineare"), x, y, [f](double v) { return f.intercept + f.slope * v; }, html, {each([f](double v) { return f.seMean(v); }), f.sigma, f.dof});
    }
}

void polyFit(MainWindow& mw) {
    Sel s = selection(mw, 1, tx("una colonna Y"));
    if (!s.w) return;
    bool ok = false;
    int order = QInputDialog::getInt(&mw, tx("Regressione polinomiale"), tx("Grado del polinomio:"), 2, 1, 12, 1, &ok);
    if (!ok) return;
    for (int yc : s.cols) {
        if (col(s, yc).role == ColumnRole::X) continue;
        std::vector<double> x, y;
        if (!xyOf(*s.w, yc, x, y)) continue;
        st::PolyFit f = st::polynomialRegression(x, y, order);
        if (f.coeffs.empty()) continue;
        lastFit() = {{}, QString("polinomio %1").arg(order), {}, {}};
        QList<QStringList> rows;
        for (size_t k = 0; k < f.coeffs.size(); ++k)
            rows << QStringList{QString(tx("c%1 (x<sup>%1</sup>)")).arg(k), num(f.coeffs[k], 6) + " ± " + num(f.se[k], 3)};
        rows << QStringList{"R²", num(f.r2, 6)} << QStringList{tx("R² corretto"), num(f.adjR2, 6)};
        fitResult(mw, s, yc, QString(tx("Polinomio di grado %1")).arg(order), x, y, [f](double v) { return f.eval(v); }, table(rows), {each([f](double v) { return f.seMean(v); }), std::sqrt(f.rss / f.dof), f.dof});
    }
}

class NonlinearDialog : public QDialog {
public:
    NonlinearDialog(const std::vector<double>& x, const std::vector<double>& y, QWidget* parent) : QDialog(parent), x_(x), y_(y) {
        setWindowTitle(tx("Fit non lineare"));
        resize(560, 460);
        preset_ = new QComboBox;
        preset_->addItem(tx("Funzione personalizzata"));
        for (const auto& p : st::fitPresets()) preset_->addItem(QString("%1:  %2").arg(tx(p.name), p.formula));
        formula_ = new QLineEdit(tx("a*exp(-x/t) + y0"));
        info_ = new QLabel;
        info_->setWordWrap(true);
        table_ = new QTableWidget(0, 3);
        table_->setHorizontalHeaderLabels({tx("Parametro"), tx("Valore iniziale"), tx("Fisso")});
        table_->horizontalHeader()->setStretchLastSection(true);
        auto* guess = new QPushButton(tx("Stima i valori iniziali dai dati"));
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        bb->button(QDialogButtonBox::Ok)->setText(tx("Esegui il fit"));
        auto* f = new QFormLayout(this);
        f->addRow(tx("Modello:"), preset_);
        f->addRow("y =", formula_);
        f->addRow(new QLabel(tx("<i>Scrivi la funzione di x; ogni altro nome è un parametro (funzioni e costanti come nelle formule).</i>")));
        f->addRow(table_);
        f->addRow(guess);
        f->addRow(info_);
        f->addRow(bb);
        connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(preset_, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (i <= 0) return;
            formula_->setText(st::fitPresets()[static_cast<size_t>(i - 1)].formula);
            refresh();
            doGuess();
        });
        connect(formula_, &QLineEdit::editingFinished, this, [this] { refresh(); });
        connect(guess, &QPushButton::clicked, this, [this] { doGuess(); });
        refresh();
    }
    QString formula() const { return formula_->text().trimmed(); }
    std::vector<std::string> names;
    std::vector<double> init() const {
        std::vector<double> v;
        for (int r = 0; r < table_->rowCount(); ++r) v.push_back(table_->item(r, 1)->text().replace(',', '.').toDouble());
        return v;
    }
    std::vector<bool> fixed() const {
        std::vector<bool> v;
        for (int r = 0; r < table_->rowCount(); ++r) v.push_back(table_->item(r, 2)->checkState() == Qt::Checked);
        return v;
    }

private:
    const std::vector<double>&x_, &y_;
    QComboBox* preset_;
    QLineEdit* formula_;
    QLabel* info_;
    QTableWidget* table_;

    void refresh() {
        std::string err;
        names = st::formulaParameters(ss(formula()), &err);
        info_->setText(err.empty() ? QString() : tx("<span style='color:#b00'>") + qs(err) + "</span>");
        std::map<QString, QString> old;
        for (int r = 0; r < table_->rowCount(); ++r) old[table_->item(r, 0)->text()] = table_->item(r, 1)->text();
        table_->setRowCount(static_cast<int>(names.size()));
        for (int r = 0; r < table_->rowCount(); ++r) {
            QString n = qs(names[static_cast<size_t>(r)]);
            auto* it = new QTableWidgetItem(n);
            it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            table_->setItem(r, 0, it);
            table_->setItem(r, 1, new QTableWidgetItem(old.count(n) ? old[n] : "1"));
            auto* fx = new QTableWidgetItem;
            fx->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
            fx->setCheckState(Qt::Unchecked);
            table_->setItem(r, 2, fx);
        }
    }
    void doGuess() {
        for (const auto& p : st::fitPresets())
            if (formula() == p.formula && p.guess) {
                std::vector<double> g = p.guess(x_, y_);
                for (int r = 0; r < table_->rowCount() && r < static_cast<int>(g.size()); ++r)
                    table_->item(r, 1)->setText(num(g[static_cast<size_t>(r)], 6));
                return;
            }
        info_->setText(tx("Stima automatica disponibile per i modelli pronti; per una funzione tua scrivi i valori a mano."));
    }
};

void nonlinearFit(MainWindow& mw) {
    Sel s = selection(mw, 1, tx("una colonna Y"));
    if (!s.w) return;
    int yc = s.cols.last();
    std::vector<double> x, y;
    if (!xyOf(*s.w, yc, x, y)) return;
    NonlinearDialog d(x, y, &mw);
    if (d.exec() != QDialog::Accepted) return;
    std::string formula = ss(d.formula());
    std::vector<bool> fixed = d.fixed();
    st::UserFitResult r;
    try {
        r = st::fitUserFunction(formula, d.names, d.init(), x, y, nullptr, &fixed);
    } catch (const std::exception& e) {
        QMessageBox::warning(&mw, tx("Fit non lineare"), QString::fromStdString(e.what()));
        return;
    }
    SeriesChoices& last = lastFit() = {{}, qs(formula), {}, {}};
    for (size_t k = 0; k < r.names.size(); ++k) {
        if (std::isfinite(r.values[k])) last.init[qs(r.names[k])] = r.values[k];
        if (fixed[k]) last.fixed << qs(r.names[k]);
    }
    QList<QStringList> rows;
    for (size_t k = 0; k < r.names.size(); ++k)
        rows << QStringList{qs(r.names[k]), num(r.values[k], 6) + (fixed[k] ? QString(tx(" (fisso)")) : " ± " + num(r.stderr_[k], 3))};
    rows << QStringList{tx("χ² ridotto"), num(r.chi2Reduced, 4)} << QStringList{"R²", num(r.r2, 6)};
    QString html = "y = " + qs(formula).toHtmlEscaped() + table(rows);
    if (!r.success) html += tx("<span style='color:#a60'>") + qs(r.message) + "</span>";
    auto names = r.names;
    auto vals = r.values;
    fitResult(mw, s, yc, tx("Fit non lineare"), x, y,
              [formula, names, vals](double v) {
                  try {
                      return st::evalUserFunction(formula, names, vals, {v})[0];
                  } catch (...) {
                      return std::nan("");
                  }
              },
              html, {[formula, r](const std::vector<double>& v) { return st::seMean(formula, r, v); }, std::sqrt(r.chi2Reduced), r.dof});
}

// ================================================================ signals

void formulaColumn(MainWindow& mw, const QString& kind) {
    Sel s = selection(mw, 1, tx("una colonna Y"));
    if (!s.w) return;
    int n = 5;
    if (kind == "smooth") {
        bool ok = false;
        n = QInputDialog::getInt(&mw, tx("Media mobile"), tx("Punti della finestra:"), 5, 2, 1001, 1, &ok);
        if (!ok) return;
    }
    QList<int> cols = s.cols;
    mw.project()->beginEdit(s.w->id);
    int inserted = 0;
    for (int c0 : cols) {
        int c = c0 + inserted;
        const Column& Y = s.w->columns[static_cast<size_t>(c)];
        if (Y.role == ColumnRole::X) continue;
        int xc = s.w->xFor(c);
        QString yn = qs(Y.name), xn = xc >= 0 ? qs(s.w->columns[static_cast<size_t>(xc)].name) : "i";
        QString disp = qs(Y.displayName());
        QString f, ln;
        if (kind == "deriv") f = QString(tx("deriv(%1, %2)")).arg(yn, xn), ln = "d(" + disp + ")/d" + (xc >= 0 ? qs(s.w->columns[static_cast<size_t>(xc)].displayName()) : "i");
        else if (kind == "integ") f = QString(tx("integ(%1, %2)")).arg(yn, xn), ln = "∫ " + disp;
        else if (kind == "smooth") f = QString(tx("smooth(%1, %2)")).arg(yn).arg(n), ln = disp + QString(tx(" (media %1)")).arg(n);
        else if (kind == "norm") f = QString("norm(%1)").arg(yn), ln = disp + tx(" normalizzata");
        Column& nc = s.w->insertColumn(c + 1);
        nc.longName = ss(ln);
        nc.formula = ss(f);
        ++inserted;
    }
    mw.project()->endEdit(s.w->id);
    mw.status(tx("Aggiunte colonne calcolate con formula: si aggiornano quando cambiano i dati."));
}

void savgol(MainWindow& mw) {
    Sel s = selection(mw, 1, tx("una colonna Y"));
    if (!s.w) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("Savitzky-Golay"));
    auto* win = new QSpinBox;
    win->setRange(3, 1001);
    win->setSingleStep(2);
    win->setValue(11);
    auto* ord = new QSpinBox;
    ord->setRange(1, 10);
    ord->setValue(3);
    auto* der = new QComboBox;
    der->addItems({tx("Lisciatura"), tx("Derivata prima"), tx("Derivata seconda")});
    auto* f = new QFormLayout(&d);
    f->addRow(tx("Finestra (punti, dispari):"), win);
    f->addRow(tx("Grado:"), ord);
    f->addRow(tx("Risultato:"), der);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    int w = win->value() | 1;
    mw.project()->beginEdit(s.w->id);
    int inserted = 0;
    for (int c0 : s.cols) {
        int c = c0 + inserted;
        Column Y = s.w->columns[static_cast<size_t>(c)];
        if (Y.role == ColumnRole::X) continue;
        std::vector<double> out = st::savitzkyGolay(Y.data, w, ord->value(), der->currentIndex());
        int xc = s.w->xFor(c);
        std::string unit = Y.unit;
        if (der->currentIndex() > 0 && xc >= 0) {
            // derivative per sample: divide by the (uniform) step of x
            const Column& X = s.w->columns[static_cast<size_t>(xc)];
            if (X.data.size() > 1) {
                double h = (X.data.back() - X.data.front()) / (X.data.size() - 1);
                for (double& v : out) v /= std::pow(h, der->currentIndex());
                sing::Unit u = Y.parsedUnit().unit / X.parsedUnit().unit.pow(der->currentIndex());
                unit = u.symbol();
            }
        }
        Column& nc = s.w->insertColumn(c + 1);
        nc.longName = Y.displayName() + (der->currentIndex() == 0 ? " (S-G)" : der->currentIndex() == 1 ? ss(tx(" d/dx (S-G)")) : ss(tx(" d²/dx² (S-G)")));
        nc.unit = unit;
        nc.unitAuto = false;
        nc.data = out;
        ++inserted;
    }
    mw.project()->endEdit(s.w->id);
}

// ========================================================= electrochemistry

void openEis(MainWindow& mw) {
    WorksheetWindow* sw = mw.lastSheetWindow();
    auto* w = qobject_cast<EisWindow*>(mw.newAnalysis("eis", sw ? sw->sheetId() : 0));
    QList<int> c = sw ? sw->selectedColumns() : QList<int>{};
    if (w && sw && c.size() == 3) w->setSource(sw->sheetId(), c[0], c[1], c[2]);
}

void openVolt(MainWindow& mw) {
    WorksheetWindow* sw = mw.lastSheetWindow();
    auto* w = qobject_cast<VoltWindow*>(mw.newAnalysis("volt", sw ? sw->sheetId() : 0));
    QList<int> c = sw ? sw->selectedColumns() : QList<int>{};
    if (w && sw && c.size() == 2) w->setSource(sw->sheetId(), c[0], c[1]);
}

void openChrom(MainWindow& mw) {
    ChromStartDialog start(&mw);
    if (start.exec() != QDialog::Accepted) return;
    WorksheetWindow* sw = mw.lastSheetWindow();
    auto* w = qobject_cast<ChromWindow*>(mw.newAnalysis("chrom", sw ? sw->sheetId() : 0));
    if (!w) return;
    w->setMode(start.technique(), start.output());
    QList<int> c = sw ? sw->selectedColumns() : QList<int>{};
    if (sw && c.size() == 2) w->setSource(sw->sheetId(), c[0], c[1]);
}

void openPeaks(MainWindow& mw) {
    WorksheetWindow* sw = mw.lastSheetWindow();
    auto* w = qobject_cast<PeaksWindow*>(mw.newAnalysis("peaks", sw ? sw->sheetId() : 0));
    const QList<int> c = sw ? sw->selectedColumns() : QList<int>{};
    if (!w || !sw) return;
    if (c.size() == 2) w->setSource(sw->sheetId(), c[0], c[1]);
    else if (const sing::Worksheet* s = mw.project()->sheet(sw->sheetId()); s && c.size() == 1 && s->xFor(c[0]) >= 0) w->setSource(sw->sheetId(), s->xFor(c[0]), c[0]);
}

void splitScans(MainWindow& mw) {
    Sel s = selection(mw, 1, tx("la colonna della corrente (o del potenziale)"));
    if (!s.w) return;
    int yc = s.cols.last();
    int xc = col(s, yc).role == ColumnRole::X ? -1 : s.w->xFor(yc);
    if (xc < 0) {
        QMessageBox::information(&mw, tx("Dividi in scansioni"), tx("Seleziona la colonna Y della corrente: il potenziale è la sua X."));
        return;
    }
    const Column &X = s.w->columns[static_cast<size_t>(xc)], &Y = col(s, yc);
    std::vector<double> x, y;
    xyOf(*s.w, yc, x, y);
    auto scans = sing::volt::detectScans(x);
    Worksheet* out = mw.project()->addSheet(tx("Scansioni ") + qs(s.w->name));
    for (const auto& sc : scans) {
        std::vector<double> a(x.begin() + sc.start, x.begin() + sc.end + 1), b(y.begin() + sc.start, y.begin() + sc.end + 1);
        addCol(out, ColumnRole::X, QString(tx("%1 scan %2")).arg(qs(X.displayName())).arg(sc.index), X.unit, a);
        addCol(out, ColumnRole::Y, QString(tx("%1 scan %2 %3")).arg(qs(Y.displayName())).arg(sc.index).arg(sc.up ? "↑" : "↓"), Y.unit, b);
    }
    finish(mw, out);
    mw.log(tx("Scansioni — ") + qs(s.w->name), QString(tx("%1 scansioni trovate.")).arg(scans.size()));
}

struct Polar {
    std::vector<double> E, I;  // V, current in the column unit
    QString iu, title, vs;  // vs: " vs RHE", the reference electrode
    int xc = -1, yc = -1;
};

bool polarisation(MainWindow& mw, Sel& s, Polar& p) {
    s = selection(mw, 1, tx("la colonna della corrente (la X è il potenziale)"));
    if (!s.w) return false;
    p.yc = s.cols.last();
    if (col(s, p.yc).role == ColumnRole::X) {
        QMessageBox::information(&mw, tx("Cinetica"), tx("Seleziona la colonna della corrente, non quella del potenziale."));
        return false;
    }
    std::vector<double> x;
    xyOf(*s.w, p.yc, x, p.I, &p.xc);
    if (p.xc < 0 || x.size() < 5) {
        QMessageBox::information(&mw, tx("Cinetica"), tx("Serve una colonna X con il potenziale e almeno 5 punti."));
        return false;
    }
    auto ux = s.w->columns[static_cast<size_t>(p.xc)].parsedUnit();
    double k = 1;
    if (ux.ok && !s.w->columns[static_cast<size_t>(p.xc)].unit.empty()) {
        auto V = sing::parseUnit("V");
        if (!ux.unit.compatible(V.unit)) {
            QMessageBox::information(&mw, tx("Cinetica"), tx("La colonna X deve essere un potenziale (V, mV…)."));
            return false;
        }
        k = ux.unit.factor;
    }
    for (double v : x) p.E.push_back(v * k);
    p.iu = qs(col(s, p.yc).parsedUnit().unit.pretty());
    if (p.iu.isEmpty()) p.iu = "A";
    p.title = qs(col(s, p.yc).displayName());
    if (const auto& r = s.w->columns[static_cast<size_t>(p.xc)].reference) p.vs = " vs " + qs(r->shown.name);
    return true;
}

QDoubleSpinBox* spin(double lo, double hi, double v, int dec, const QString& suffix) {
    auto* b = new QDoubleSpinBox;
    b->setRange(lo, hi);
    b->setDecimals(dec);
    b->setValue(v);
    b->setSuffix(suffix);
    return b;
}

void tafelAnalysis(MainWindow& mw) {
    Sel s;
    Polar p;
    if (!polarisation(mw, s, p)) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("Analisi di Tafel"));
    const TafelChoices last = lastTafel();
    auto* a0 = spin(0, 2000, last.a0, 1, " mV");
    auto* a1 = spin(0, 2000, last.a1, 1, " mV");
    auto* c0 = spin(0, 2000, last.c0, 1, " mV");
    auto* c1 = spin(0, 2000, last.c1, 1, " mV");
    auto* n = new QSpinBox;
    n->setRange(1, 10);
    n->setValue(last.n);
    auto* T = spin(-200, 2000, last.celsius, 2, " °C");
    auto* f = new QFormLayout(&d);
    f->addRow(new QLabel(tx("Le finestre sono sovratensioni dal potenziale di corrente minima (circa E<sub>corr</sub>).")));
    auto* ar = new QHBoxLayout;
    ar->addWidget(a0);
    ar->addWidget(new QLabel("…"));
    ar->addWidget(a1);
    auto* cr = new QHBoxLayout;
    cr->addWidget(c0);
    cr->addWidget(new QLabel("…"));
    cr->addWidget(c1);
    f->addRow(tx("Ramo anodico (+):"), ar);
    f->addRow(tx("Ramo catodico (−):"), cr);
    f->addRow(tx("Elettroni scambiati n:"), n);
    f->addRow(tx("Temperatura:"), T);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    lastTafel() = {a0->value(), a1->value(), c0->value(), c1->value(), n->value(), T->value()};
    double TK = T->value() + 273.15;
    auto r = sing::kin::tafel(p.E, p.I, a0->value() / 1e3, a1->value() / 1e3, c0->value() / 1e3, c1->value() / 1e3, n->value(), TK);
    if (!r.anodic.ok && !r.cathodic.ok) {
        QMessageBox::warning(&mw, tx("Tafel"), qs(r.message));
        return;
    }
    // sheet: E, |i|, tafel lines over each window extended to Ecorr
    Worksheet* out = mw.project()->addSheet(tx("Tafel ") + p.title);
    std::vector<double> absI;
    for (double v : p.I) absI.push_back(std::fabs(v));
    addCol(out, ColumnRole::X, tx("Potenziale") + p.vs, "V", p.E);
    addCol(out, ColumnRole::Y, "|" + p.title + "|", ss(p.iu), absI);
    auto lineOf = [&](const sing::kin::TafelBranch& b, bool anodic, QString name) {
        std::vector<double> ex, iy;
        if (!b.ok) return;
        double e0 = r.eCorr, e1 = anodic ? b.eHi : b.eLo;
        for (int k = 0; k <= 50; ++k) {
            double e = e0 + (e1 - e0) * k / 50.0;
            ex.push_back(e);
            iy.push_back(std::pow(10.0, b.intercept + b.slope * e));
        }
        addCol(out, ColumnRole::X, "E " + name, "V", ex);
        addCol(out, ColumnRole::Y, name, ss(p.iu), iy);
    };
    lineOf(r.anodic, true, tx("Retta anodica"));
    lineOf(r.cathodic, false, tx("Retta catodica"));
    finish(mw, out);
    QList<std::tuple<int, int, SeriesStyle>> ser{{0, 1, SeriesStyle::Scatter}};
    for (int k = 3; k < static_cast<int>(out->columns.size()); k += 2) ser.append({k - 1, k, SeriesStyle::Line});
    if (GraphWindow* g = graphOf(mw, out, tx("Tafel — ") + p.title, ser, true)) {
        auto& L = g->graph()->layers[0];
        L.series[0].symbolSize = 4;
        for (int k = 1; k < L.series.size(); ++k) L.series[k].color = k == 1 ? QColor(214, 39, 40) : QColor(44, 160, 44);
        mw.project()->notifyGraph(g->graph()->id);
    }
    QList<QStringList> rows{{"", "<b>" + tx("anodico") + "</b>", "<b>" + tx("catodico") + "</b>"}};
    auto bstr = [](const sing::kin::TafelBranch& b) { return b.ok ? num(1e3 * b.bVdec, 4) + " ± " + num(1e3 * b.seB, 2) : QString("—"); };
    rows << QStringList{tx("pendenza b (mV/decade)"), bstr(r.anodic), bstr(r.cathodic)};
    rows << QStringList{"R²", r.anodic.ok ? num(r.anodic.r2, 5) : "—", r.cathodic.ok ? num(r.cathodic.r2, 5) : "—"};
    rows << QStringList{tx("α (con n = ") + QString::number(n->value()) + ")", r.anodic.ok ? num(r.anodic.alpha, 3) : "—",
                        r.cathodic.ok ? num(r.cathodic.alpha, 3) : "—"};
    rows << QStringList{tx("punti"), QString::number(r.anodic.n), QString::number(r.cathodic.n)};
    QString html = table(rows) + QString(tx("<b>E<sub>corr</sub> = %1 V &nbsp; i<sub>corr</sub> = %2 %3</b>"))
                                     .arg(num(r.eCorr, 5), num(r.iCorr, 4), p.iu);
    if (r.anodic.ok && r.cathodic.ok) {
        double B = r.anodic.bVdec * r.cathodic.bVdec / (std::log(10.0) * (r.anodic.bVdec + r.cathodic.bVdec));
        html += QString(tx("<br>Coefficiente di Stern-Geary B = %1 mV")).arg(num(1e3 * B, 4));
    }
    if (!r.message.empty()) html += tx("<br><span style='color:#a60'>") + qs(r.message) + "</span>";
    mw.log(tx("Analisi di Tafel — ") + p.title, html);
}

void butlerVolmerFit(MainWindow& mw) {
    Sel s;
    Polar p;
    if (!polarisation(mw, s, p)) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("Fit di Butler-Volmer"));
    auto* n = new QSpinBox;
    n->setRange(1, 10);
    const ButlerChoices last = lastButler();
    n->setValue(last.n);
    auto* T = spin(-200, 2000, last.celsius, 2, " °C");
    auto* fitE = new QCheckBox(tx("Ricava anche E_eq dal fit"));
    fitE->setChecked(last.fitEeq);
    size_t k0 = 0;
    for (size_t k = 1; k < p.I.size(); ++k)
        if (std::fabs(p.I[k]) < std::fabs(p.I[k0])) k0 = k;
    auto* eq = spin(-100, 100, p.E[k0], 5, " V");
    auto* win = spin(0, 5000, last.window, 1, " mV");
    win->setSpecialValueText(tx("tutti i punti"));
    auto* aa = spin(0.01, 3, last.alphaA, 3, "");
    auto* ac = spin(0.01, 3, last.alphaC, 3, "");
    auto* f = new QFormLayout(&d);
    f->addRow(new QLabel(tx("i = i₀ [exp(αa·n·F·η/RT) − exp(−αc·n·F·η/RT)],  η = E − E_eq<br>"
                         "<i>Residui relativi: i punti vicini all'equilibrio pesano quanto quelli lontani.</i>")));
    f->addRow(tx("Elettroni scambiati n:"), n);
    f->addRow(tx("Temperatura:"), T);
    f->addRow(tx("E_eq (iniziale o fisso):"), eq);
    f->addRow("", fitE);
    f->addRow(tx("Usa solo |η| ≤"), win);
    f->addRow(tx("αa iniziale:"), aa);
    f->addRow(tx("αc iniziale:"), ac);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    lastButler() = {n->value(), T->value(), fitE->isChecked(), eq->value(), win->value(), aa->value(), ac->value()};
    sing::kin::BVOptions o;
    o.nElectrons = n->value();
    o.temperatureK = T->value() + 273.15;
    o.fitEeq = fitE->isChecked();
    o.eEq = eq->value();
    o.window = win->value() / 1e3;
    o.alphaA = aa->value();
    o.alphaC = ac->value();
    sing::kin::BVResult r = sing::kin::fitButlerVolmer(p.E, p.I, o);
    if (r.n == 0 || (!r.ok && !std::isfinite(r.i0))) {
        QMessageBox::warning(&mw, tx("Butler-Volmer"), qs(r.message));
        return;
    }
    Worksheet* out = mw.project()->addSheet(tx("Butler-Volmer ") + p.title);
    std::vector<double> fit, res, absI, absF;
    for (size_t k = 0; k < p.E.size(); ++k) {
        double m = sing::kin::butlerVolmer(p.E[k], r.i0, r.alphaA, r.alphaC, r.eEq, o.nElectrons, o.temperatureK);
        fit.push_back(m);
        res.push_back(p.I[k] - m);
        absI.push_back(std::fabs(p.I[k]));
        absF.push_back(std::fabs(m));
    }
    std::vector<double> eta;
    for (double e : p.E) eta.push_back(e - r.eEq);
    addCol(out, ColumnRole::X, tx("Potenziale") + p.vs, "V", p.E);
    addCol(out, ColumnRole::Y, p.title, ss(p.iu), p.I);
    addCol(out, ColumnRole::Y, tx("Butler-Volmer"), ss(p.iu), fit);
    addCol(out, ColumnRole::Y, tx("Residuo"), ss(p.iu), res);
    addCol(out, ColumnRole::Y, tx("|i| dati"), ss(p.iu), absI);
    addCol(out, ColumnRole::Y, tx("|i| modello"), ss(p.iu), absF);
    addCol(out, ColumnRole::None, tx("Sovratensione η"), "V", eta);
    finish(mw, out);
    GraphSpec* g = mw.project()->addGraph(tx("Butler-Volmer ") + p.title);
    g->layers.resize(2);
    auto ser = [&](int yc, SeriesStyle st, QColor c) {
        SeriesSpec x;
        x.sheet = out->id;
        x.xCol = out->columns[0].id;
        x.yCol = out->columns[static_cast<size_t>(yc)].id;
        x.style = st;
        x.color = c;
        x.width = 2;
        x.symbolSize = 4;
        return x;
    };
    g->layers[0].rect = QRectF(0, 0, 0.5, 1);
    g->layers[1].rect = QRectF(0.5, 0, 0.5, 1);
    g->layers[0].title = tx("Corrente");
    g->layers[1].title = tx("Tafel (|i|)");
    g->layers[0].series = {ser(1, SeriesStyle::Scatter, QColor(31, 119, 180)), ser(2, SeriesStyle::Line, QColor(214, 39, 40))};
    g->layers[1].series = {ser(4, SeriesStyle::Scatter, QColor(31, 119, 180)), ser(5, SeriesStyle::Line, QColor(214, 39, 40))};
    g->layers[1].y.log = true;
    g->layers[1].legend = false;
    mw.project()->notifyGraph(g->id);
    mw.openGraph(g->id);
    double ba = std::log(10.0) * sing::kin::kR * o.temperatureK / (r.alphaA * o.nElectrons * sing::kin::kF);
    double bc = std::log(10.0) * sing::kin::kR * o.temperatureK / (r.alphaC * o.nElectrons * sing::kin::kF);
    QString html = table({{"i₀", num(r.i0, 5) + " ± " + num(r.seI0, 2) + " " + p.iu},
                          {"αa", num(r.alphaA, 4) + " ± " + num(r.seAlphaA, 2)},
                          {"αc", num(r.alphaC, 4) + " ± " + num(r.seAlphaC, 2)},
                          {"E_eq", num(r.eEq, 6) + (o.fitEeq ? " ± " + num(r.seEEq, 2) : QString(tx(" (fisso)"))) + " V"},
                          {tx("pendenze di Tafel equivalenti"), QString(tx("%1 / %2 mV/decade")).arg(num(1e3 * ba, 4), num(1e3 * bc, 4))},
                          {tx("residuo relativo rms"), num(100 * r.rmsRel, 3) + " %"},
                          {tx("punti"), QString::number(r.n)}});
    if (!r.ok) html += tx("<span style='color:#a60'>") + qs(r.message) + "</span>";
    mw.log(tx("Fit di Butler-Volmer — ") + p.title, html);
}

}  // namespace

void buildMenus(MainWindow& mw, QMenuBar* bar) {
    MainWindow* m = &mw;
    QMenu* stat = bar->addMenu(tx("&Statistica"));
    stat->addAction(tx("Statistica descrittiva"), m, [m] { descriptive(*m); });
    stat->addAction(tx("Istogramma…"), m, [m] { histogramOf(*m); });
    stat->addAction(tx("Correlazione (Pearson, Spearman)"), m, [m] { correlation(*m); });
    stat->addSeparator();
    stat->addAction(tx("Test t…"), m, [m] { tTest(*m); });
    stat->addAction(tx("Confronto tra gruppi (ANOVA)…"), m, [m] { compareGroupsAsking(*m); });
    stat->addAction(tx("ANOVA a due vie…"), m, [m] { twoFactorsAsking(*m); });
    stat->addAction(tx("Test non parametrici…"), m, [m] { rankTestAsking(*m); });
    stat->addAction(tx("Test di normalità…"), m, [m] { normalityAsking(*m); });
    stat->addSeparator();
    stat->addAction(tx("Componenti principali (PCA)…"), m, [m] { componentsAsking(*m); });

    QMenu* an = bar->addMenu(tx("&Analisi"));
    QMenu* fit = an->addMenu(tx("Fit"));
    fit->addAction(tx("Regressione lineare"), m, [m] { linearFit(*m); });
    fit->addAction(tx("Regressione polinomiale…"), m, [m] { polyFit(*m); });
    fit->addAction(tx("Fit non lineare…"), m, [m] { nonlinearFit(*m); });
    fit->addSeparator();
    fit->addAction(tx("Confronto tra modelli…"), m, [m] { compareAsking(*m); });
    fit->addAction(tx("Lo stesso fit su più curve…"), m, [m] { seriesFitAsking(*m); });
    fit->addAction(tx("Fit globale su più curve…"), m, [m] { globalFitAsking(*m); });
    bandMenu(fit);
    QMenu* sig = an->addMenu(tx("Segnale"));
    sig->addAction(tx("Derivata"), m, [m] { formulaColumn(*m, "deriv"); });
    sig->addAction(tx("Integrale cumulativo"), m, [m] { formulaColumn(*m, "integ"); });
    sig->addAction(tx("Media mobile…"), m, [m] { formulaColumn(*m, "smooth"); });
    sig->addAction(tx("Savitzky-Golay…"), m, [m] { savgol(*m); });
    sig->addAction(tx("Normalizza al massimo"), m, [m] { formulaColumn(*m, "norm"); });
    sig->addSeparator();
    sig->addAction(tx("Spettro di frequenza (FFT)…"), m, [m] { spectrumAsking(*m); });
    sig->addAction(tx("Filtro: passa-basso, passa-alto, 50 Hz…"), m, [m] { filterAsking(*m); });
    an->addAction(tx("Picchi (XRD, Raman, UV-Vis)…"), m, [m] { openPeaks(*m); });
    an->addSeparator();
    QMenu* el = an->addMenu(tx("Elettrochimica"));
    el->addAction(tx("Impedenza (circuiti equivalenti, Kramers-Kronig)…"), m, [m] { openEis(*m); });
    el->addSeparator();
    el->addAction(tx("Integrazione picchi di voltammetria…"), m, [m] { openVolt(*m); });
    el->addAction(tx("Dividi in scansioni"), m, [m] { splitScans(*m); });
    el->addSeparator();
    el->addAction(tx("Analisi di Tafel…"), m, [m] { tafelAnalysis(*m); });
    el->addAction(tx("Fit di Butler-Volmer…"), m, [m] { butlerVolmerFit(*m); });
    el->addAction(tx("Tafel su più curve…"), m, [m] { seriesTafelAsking(*m); });
    el->addAction(tx("Butler-Volmer su più curve…"), m, [m] { seriesButlerAsking(*m); });
    el->addAction(tx("Correzione della caduta ohmica (iR)…"), m, [m] { ohmicDropAsking(*m); });
    el->addSeparator();
    el->addAction("Randles-Ševčík…", m, [m] { randlesAsking(*m); });
    el->addAction(tx("Capacità di doppio strato (ECSA)…"), m, [m] { doubleLayerAsking(*m); });
    el->addAction(tx("Koutecký-Levich…"), m, [m] { kouteckyAsking(*m); });
    el->addAction("Mott-Schottky…", m, [m] { mottSchottkyAsking(*m); });
    el->addSeparator();
    el->addAction(tx("Cicli di batteria…"), m, [m] { batteryAsking(*m); });
    QMenu* ch = an->addMenu(tx("Cromatografia"));
    ch->addAction(tx("Picchi e concentrazioni…"), m, [m] { openChrom(*m); });
    ch->addAction(tx("Modalità tabella (da aree già note)…"), m, [m] { m->newAnalysis("chromtable", 0); });
    ch->addAction(tx("Tarature…"), m, [m] { CalibrationDialog(m->project(), 0, m).exec(); });
    an->addSeparator();
    an->addAction(tx("Ripeti un'analisi su più fogli…"), m, [m] { batch::repeatAsking(*m); });
    an->addAction(tx("Tabella riassuntiva delle analisi…"), m, [m] { batch::summaryAsking(*m); });
    an->addSeparator();
    an->addAction(tx("Calcolatrice scientifica…"), m, [m] { m->openCalculator(); });
    an->addAction(tx("Tavola periodica…"), m, [m] { m->openPeriodicTable(); });
}

void run(MainWindow& mw, const char* action) {
    QString a = action;
    if (a == "tafel") tafelAnalysis(mw);
    else if (a == "bv") butlerVolmerFit(mw);
    else if (a == "describe") descriptive(mw);
    else if (a == "linear") linearFit(mw);
    else if (a == "battery") batteryAsking(mw);
    else if (a == "ohmic") ohmicDropAsking(mw);
    else if (a == "koutecky") kouteckyAsking(mw);
    else if (a == "mott") mottSchottkyAsking(mw);
    else if (a == "layer") doubleLayerAsking(mw);
    else if (a == "randles") randlesAsking(mw);
    else if (a == "compare") compareAsking(mw);
    else if (a == "global") globalFitAsking(mw);
    else if (a == "series") seriesFitAsking(mw);
    else if (a == "tafels") seriesTafelAsking(mw);
    else if (a == "bvs") seriesButlerAsking(mw);
    else if (a == "fft") spectrumAsking(mw);
    else if (a == "filter") filterAsking(mw);
    else if (a == "groups") compareGroupsAsking(mw);
    else if (a == "twoway") twoFactorsAsking(mw);
    else if (a == "ranks") rankTestAsking(mw);
    else if (a == "normal") normalityAsking(mw);
    else if (a == "pca") componentsAsking(mw);
}

}  // namespace analysis
