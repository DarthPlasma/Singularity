#include "app/ImpedanceGraph.h"

#include <QComboBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <set>

#include "app/CircuitEditor.h"
#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Project.h"
#include "eis/circuit.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;
using cd = std::complex<double>;

namespace impedance {

namespace {
constexpr double kDegrees = 57.295779513082320876;

std::vector<double> logSpaced(double a, double b, int n) {
    std::vector<double> v;
    for (int i = 0; i <= n; ++i) v.push_back(std::pow(10.0, std::log10(a) + (std::log10(b) - std::log10(a)) * i / n));
    return v;
}
}  // namespace

Data read(const Worksheet& w, int fCol, int reCol, int imCol, int sign) {
    Data d;
    auto fail = [&](const QString& why) {
        d.f.clear();
        d.z.clear();
        d.error = why;
        return d;
    };
    const int n = static_cast<int>(w.columns.size());
    if (n < 3 || fCol >= n || reCol >= n || imCol >= n) return fail(tx("Servono tre colonne: frequenza, Z' e Z''."));
    const Column &cf = w.columns[static_cast<size_t>(std::max(0, fCol))], &cr = w.columns[static_cast<size_t>(std::max(0, reCol))],
                 &ci = w.columns[static_cast<size_t>(std::max(0, imCol))];
    auto factor = [&d](const Column& c, const char* to, double& k) {
        k = 1;
        if (c.unit.empty()) return true;
        auto from = c.parsedUnit(), t = sing::parseUnit(to);
        if (!from.ok) return true;
        if (!from.unit.compatible(t.unit)) return false;
        k = from.unit.factor / t.unit.factor;
        if (k != 1) d.converted += QString(" %1 → %2;").arg(qs(from.unit.pretty()), to);
        return true;
    };
    double kf, kr, ki;
    if (!factor(cf, "Hz", kf)) return fail(tx("La colonna della frequenza non è una frequenza (") + qs(cf.unit) + ").");
    if (!factor(cr, "Ω", kr) || !factor(ci, "Ω", ki)) return fail(tx("Z' e Z'' devono essere impedenze (Ω, kΩ…)."));
    std::vector<double> im;
    for (size_t i = 0; i < std::min({cf.data.size(), cr.data.size(), ci.data.size()}); ++i) {
        if (cf.isMasked(i) || cr.isMasked(i) || ci.isMasked(i)) continue;
        const double f = cf.data[i] * kf, a = cr.data[i] * kr, b = ci.data[i] * ki;
        if (!std::isfinite(f) || !std::isfinite(a) || !std::isfinite(b) || f <= 0) continue;
        d.f.push_back(f);
        d.z.push_back({a, b});
        im.push_back(b);
    }
    if (d.f.size() < 3) return fail(tx("Troppi pochi punti validi."));
    d.negated = sign == 2;
    if (sign == 0) {
        std::nth_element(im.begin(), im.begin() + static_cast<long>(im.size() / 2), im.end());
        d.negated = im[im.size() / 2] > 0;  // capacitive data stored as -Z''
    }
    if (d.negated)
        for (cd& z : d.z) z = std::conj(z);
    return d;
}

QString key(const Data& d) {
    QCryptographicHash h(QCryptographicHash::Md5);
    h.addData(QByteArray(reinterpret_cast<const char*>(d.f.data()), static_cast<qsizetype>(d.f.size() * sizeof(double))));
    h.addData(QByteArray(reinterpret_cast<const char*>(d.z.data()), static_cast<qsizetype>(d.z.size() * sizeof(cd))));
    return QString::fromLatin1(h.result().toHex());
}

QVector<Spectrum> spectra(const Project& p) {
    emit p.aboutToWrite();  // the open windows put their state in the project
    QVector<Spectrum> out;
    std::set<std::pair<quint64, quint64>> used;  // sheet and column of Z'
    for (const auto& a : p.analyses) {
        if (a->kind != "eis") continue;
        const QJsonObject& o = a->state;
        Spectrum s;
        s.analysis = true;
        s.name = a->name;
        s.circuit = o["circuit"].toString();
        if (const Worksheet* w = p.sheet(o["sheet"].toString().toULongLong())) {
            auto column = [&](const char* k) { return w->indexOf(o[k].toString().toULongLong()); };
            const int f = column("f"), re = column("re"), im = column("im");
            if (f >= 0 && re >= 0 && im >= 0) {
                s.data = read(*w, f, re, im, o["sign"].toInt());
                used.insert({w->id, w->columns[static_cast<size_t>(re)].id});
                s.from = qs(w->name);
            }
        }
        const bool fitted = !s.data.f.empty() && o.contains("stderr") && o["data"].toString() == key(s.data);
        const bool simulated = s.data.f.empty() && o["simulated"].toBool();
        if (!s.circuit.isEmpty() && (fitted || simulated)) {
            try {
                sing::eis::Circuit c(ss(s.circuit));
                std::vector<double> v;
                for (const auto& q : c.parameters) {
                    double value = q.value;
                    for (const auto& e : o["parameters"].toArray())
                        if (e.toObject()["name"].toString() == qs(q.name)) value = e.toObject()["value"].toDouble(value);
                    v.push_back(value);
                }
                double lo, hi;
                if (fitted) {
                    const auto range = std::minmax_element(s.data.f.begin(), s.data.f.end());
                    lo = *range.first;
                    hi = *range.second;
                } else {
                    lo = o["simFrom"].toString().replace(',', '.').toDouble();
                    hi = o["simTo"].toString().replace(',', '.').toDouble();
                }
                if (lo > 0 && hi > lo) {
                    s.fitF = logSpaced(lo, hi, 300);
                    s.fitZ = c.impedance(s.fitF, v);
                }
            } catch (const std::exception&) {
                s.circuit.clear();
            }
        }
        if (s.data.f.empty() && s.fitF.empty()) continue;
        out << s;
    }
    const sing::Dim hz = sing::parseUnit("Hz").unit.dim, ohm = sing::parseUnit("Ω").unit.dim;
    for (const auto& w : p.sheets) {
        // after each frequency, the columns in Ω two by two: Z' and Z''
        int f = -1, re = -1;
        QVector<Spectrum> here;
        for (int k = 0; k < static_cast<int>(w->columns.size()); ++k) {
            const Column& c = w->columns[static_cast<size_t>(k)];
            const auto u = c.parsedUnit();
            if (c.kind != ColumnKind::Number || c.unit.empty() || !u.ok) continue;
            if (u.unit.dim == hz) f = k, re = -1;
            if (u.unit.dim != ohm || f < 0 || qs(c.displayName()).contains('|')) continue;
            if (re < 0) {
                re = k;
                continue;
            }
            const Column& r = w->columns[static_cast<size_t>(re)];
            Spectrum s;
            s.data = read(*w, f, re, k, 0);
            s.from = qs(w->name) + ": " + qs(r.name) + ", " + qs(c.name);
            s.name = qs(r.comment).simplified();
            if (s.name.isEmpty()) s.name = qs(w->name);
            if (!used.count({w->id, r.id}) && !s.data.f.empty()) here << s;
            re = -1;
        }
        // the same name twice says nothing in a legend
        for (int i = 0; i < here.size(); ++i) {
            int same = 0;
            for (const Spectrum& s : here) same += s.name == here[i].name;
            if (same > 1) here[i].from.prepend(' ');
        }
        for (int i = 0, n = 0; i < here.size(); ++i)
            if (here[i].from.startsWith(' ')) {
                here[i].from.remove(0, 1);
                here[i].name += " " + QString::number(++n);
            }
        out << here;
    }
    return out;
}

GraphWindow* draw(MainWindow& mw, const QVector<Spectrum>& spectra, Kind kind, bool fits, const QString& circuit) {
    Project* p = mw.project();
    if (spectra.isEmpty()) return nullptr;
    Worksheet* w = p->addSheet(tx("Spettri di impedenza"));
    struct Columns {
        int f, z, x;  // frequency (then |Z| and phase), Z' (then -Z'')
        int series;
        bool curve, alone;
    };
    QVector<Columns> made;
    auto put = [&](const QString& name, const std::vector<double>& f, const std::vector<cd>& z, int series, bool curve, bool alone) {
        std::vector<double> mag, phase, re, im;
        for (const cd& v : z) {
            mag.push_back(std::abs(v));
            phase.push_back(-std::arg(v) * kDegrees);
            re.push_back(v.real());
            im.push_back(-v.imag());
        }
        const int first = static_cast<int>(w->columns.size());
        auto add = [&](ColumnRole role, const QString& longName, const char* unit, const std::vector<double>& v) {
            Column& c = w->addColumn(role, ss(longName), unit);
            c.unitAuto = false;
            c.comment = ss(name);  // in the legend
            c.data = v;
        };
        add(ColumnRole::X, tx("Frequenza"), "Hz", f);
        add(ColumnRole::Y, "|Z|", "Ω", mag);
        add(ColumnRole::Y, tx("−fase"), "°", phase);
        add(ColumnRole::X, "Z'", "Ω", re);
        add(ColumnRole::Y, "−Z''", "Ω", im);
        made.append({first, first + 1, first + 3, series, curve, alone});
    };
    for (int k = 0; k < spectra.size(); ++k) {
        const Spectrum& s = spectra[k];
        const bool data = !s.data.f.empty();
        if (data) put(s.name, s.data.f, s.data.z, k, false, true);
        if ((fits || !data) && !s.fitF.empty()) put(data ? s.name + " (fit)" : s.name, s.fitF, s.fitZ, k, true, !data);
    }
    w->recalc();
    emit p->sheetChanged(w->id);
    mw.openSheet(w->id);

    GraphSpec* g = p->addGraph(kind == Kind::Nyquist ? tx("Nyquist") : kind == Kind::Bode ? tx("Bode") : tx("Nyquist e Bode"));
    auto fill = [&](LayerSpec& L, auto xOf, auto yOf) {
        for (const Columns& c : made) {
            SeriesSpec s;
            s.sheet = w->id;
            s.xCol = w->columns[static_cast<size_t>(xOf(c))].id;
            s.yCol = w->columns[static_cast<size_t>(yOf(c))].id;
            s.style = c.curve ? SeriesStyle::Line : SeriesStyle::Scatter;
            s.color = seriesColor(c.series);
            s.symbol = static_cast<SymbolShape>(c.series % 4);
            s.symbolSize = 5;
            s.inLegend = c.alone;
            L.series.append(s);
        }
    };
    g->layers.resize(kind == Kind::Nyquist ? 1 : kind == Kind::Bode ? 2 : 3);
    if (kind != Kind::Bode) {
        LayerSpec& N = g->layers[0];
        fill(N, [](const Columns& c) { return c.x; }, [](const Columns& c) { return c.x + 1; });
        N.equalAspect = true;
        if (kind == Kind::Both) N.rect = {0, 0, 0.5, 1};
    }
    if (kind != Kind::Nyquist) {
        const int at = kind == Kind::Both ? 1 : 0;
        const double x = kind == Kind::Both ? 0.5 : 0;
        for (int k : {0, 1}) {
            LayerSpec& B = g->layers[at + k];
            fill(B, [](const Columns& c) { return c.f; }, [k](const Columns& c) { return c.z + k; });
            B.rect = {x, 0.5 * k, 1 - x, 0.5};
            B.x.log = true;
            B.y.log = k == 0;
            B.legend = k == 0 && kind == Kind::Bode;
        }
    }
    if (kind == Kind::Both) g->size = {940, 460};
    if (kind == Kind::Bode) g->size = {680, 560};
    if (!circuit.isEmpty()) {
        LayerSpec& L = g->layers[0];
        L.circuit = circuit;
        // free places: above the arcs on the left; above |Z| where it goes down, beside the legend
        L.circuitAt = kind == Kind::Bode ? QPointF(0.76, 0.04) : QPointF(0.03, 0.04);
        L.circuitWidth = kind == Kind::Both ? 0.45 : kind == Kind::Bode ? 0.28 : 0.36;
    }
    p->notifyGraph(g->id);
    return mw.openGraph(g->id);
}

// ============================================================ SpectraDialog

SpectraDialog::SpectraDialog(const Project& p, QWidget* parent) : QDialog(parent), all_(spectra(p)) {
    setWindowTitle(tx("Grafico di impedenza"));
    list_ = new QTreeWidget;
    list_->setRootIsDecorated(false);
    list_->setHeaderLabels({tx("Nome nella legenda"), tx("Da"), tx("Punti"), tx("Fit")});
    // checked: the analyses, or every sheet when there is none
    const bool some = std::any_of(all_.begin(), all_.end(), [](const Spectrum& s) { return s.analysis; });
    for (const Spectrum& s : all_) {
        auto* it = new QTreeWidgetItem(list_, {s.name, s.from, s.data.f.empty() ? tx("simulazione") : QString::number(s.data.f.size()),
                                               s.data.f.empty() || s.fitF.empty() ? QString("—") : tx("sì")});
        it->setFlags(it->flags() | Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
        it->setCheckState(0, !some || s.analysis ? Qt::Checked : Qt::Unchecked);
        if (!s.circuit.isEmpty()) it->setToolTip(0, s.circuit);
    }
    list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(list_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it) { list_->editItem(it, 0); });
    list_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c : {1, 2, 3}) list_->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    list_->header()->setStretchLastSection(false);
    kind_ = new QComboBox;
    kind_->addItems({tx("Nyquist"), tx("Bode"), tx("Nyquist e Bode")});
    fits_ = new QCheckBox(tx("Curve dei fit"));
    fits_->setChecked(true);
    fits_->setEnabled(std::any_of(all_.begin(), all_.end(), [](const Spectrum& s) { return !s.data.f.empty() && !s.fitF.empty(); }));
    circuit_ = new QComboBox;
    circuit_->addItem(tx("Nessuno"));
    for (const Spectrum& s : all_)
        if (!s.circuit.isEmpty() && !s.fitF.empty()) circuit_->addItem(s.name + ":  " + s.circuit, s.circuit);
    if (circuit_->count() > 1) circuit_->setCurrentIndex(1);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tx("Grafico:"), kind_);
    form->addRow("", fits_);
    form->addRow(tx("Circuito nel riquadro:"), circuit_);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto check = [this, ok = bb->button(QDialogButtonBox::Ok)] { ok->setEnabled(!chosen().isEmpty()); };
    connect(list_, &QTreeWidget::itemChanged, this, check);
    auto* lay = new QVBoxLayout(this);
    auto* help = new QLabel(all_.isEmpty() ? tx("Nel progetto non ci sono spettri: serve un foglio con una colonna in Hz e due in Ω (Z' e Z''), o un'analisi di impedenza.")
                                           : tx("Spunta gli spettri da sovrapporre. Un doppio clic ne cambia il nome."));
    help->setWordWrap(true);
    lay->addWidget(help);
    lay->addWidget(list_);
    lay->addLayout(form);
    lay->addWidget(bb);
    check();
    resize(620, 420);
}

QVector<Spectrum> SpectraDialog::chosen() const {
    QVector<Spectrum> out;
    for (int k = 0; k < all_.size(); ++k) {
        const QTreeWidgetItem* it = list_->topLevelItem(k);
        if (it->checkState(0) != Qt::Checked) continue;
        out << all_[k];
        if (const QString n = it->text(0).trimmed(); !n.isEmpty()) out.last().name = n;
    }
    return out;
}
Kind SpectraDialog::kind() const { return static_cast<Kind>(kind_->currentIndex()); }
bool SpectraDialog::fits() const { return fits_->isChecked(); }
QString SpectraDialog::circuit() const { return circuit_->currentData().toString(); }

// ========================================================= CircuitBoxDialog

CircuitBoxDialog::CircuitBoxDialog(const LayerSpec& L, const Project& p, QWidget* parent) : QDialog(parent) {
    setWindowTitle(tx("Circuito equivalente"));
    show_ = new QCheckBox(tx("Mostra il circuito nel grafico"));
    show_->setChecked(true);
    text_ = new QLineEdit;
    editor_ = new CircuitEditor;
    frame_ = new QCheckBox(tx("Cornice"));
    frame_->setChecked(L.circuitFrame);
    width_ = new QDoubleSpinBox;
    width_->setRange(10, 100);
    width_->setDecimals(0);
    width_->setSingleStep(5);
    width_->setSuffix(" %");
    width_->setValue(100 * L.circuitWidth);
    auto put = [this](const QString& t) {
        text_->setText(t);
        editor_->setCircuit(t);
    };
    auto* from = new QComboBox;
    from->addItem(tx("Scegli…"));
    for (const auto& a : p.analyses)
        if (a->kind == "eis" && !a->state["circuit"].toString().isEmpty())
            from->addItem(a->name + ":  " + a->state["circuit"].toString(), a->state["circuit"].toString());
    for (const auto& q : sing::eis::presets()) from->addItem(tx(q.name), QString::fromUtf8(q.circuit));
    connect(from, &QComboBox::activated, this, [from, put](int i) {
        if (i > 0) put(from->itemData(i).toString());
    });
    connect(text_, &QLineEdit::editingFinished, this, [this] {
        if (text_->text() != editor_->text() && circuitSize(text_->text()).isValid()) editor_->setCircuit(text_->text());
    });
    connect(editor_, &CircuitEditor::circuitChanged, text_, &QLineEdit::setText);
    put(L.circuit.isEmpty() ? QString("R0-p(R1,CPE1)") : L.circuit);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(show_);
    form->addRow(tx("Prendi da:"), from);
    form->addRow(tx("Circuito:"), text_);
    form->addRow(editor_);
    form->addRow(tx("Larghezza, sul grafico:"), width_);
    form->addRow("", frame_);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &CircuitBoxDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(bb);
    resize(560, 480);
}

void CircuitBoxDialog::accept() {
    if (show_->isChecked() && !circuitSize(text_->text()).isValid()) {
        QMessageBox::warning(this, windowTitle(), tx("Il circuito non è scritto bene. Per esempio: R0-p(R1,CPE1)"));
        text_->setFocus();
        return;
    }
    QDialog::accept();
}

void CircuitBoxDialog::apply(LayerSpec& L) const {
    L.circuit = show_->isChecked() ? text_->text().trimmed() : QString();
    L.circuitWidth = width_->value() / 100;
    L.circuitFrame = frame_->isChecked();
}

}  // namespace impedance
