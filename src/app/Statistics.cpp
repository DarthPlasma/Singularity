#include "app/Statistics.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QMap>
#include <QMessageBox>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Settings.h"
#include "app/WorksheetWindow.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;
namespace st = sing::stats;

namespace analysis {
namespace {

[[noreturn]] void refuse(const QString& why) { throw std::invalid_argument(ss(why)); }

const Column& columnAt(const Worksheet& w, int c) {
    if (c < 0 || c >= static_cast<int>(w.columns.size())) refuse(tx("Scegli una colonna."));
    return w.columns[static_cast<size_t>(c)];
}

const Worksheet& sheetOf(const Project& p, quint64 id) {
    const Worksheet* w = p.sheet(id);
    if (!w) refuse(tx("Il foglio non c'è più."));
    return *w;
}

const Column& numbers(const Worksheet& w, int c) {
    const Column& x = columnAt(w, c);
    if (x.kind != ColumnKind::Number) refuse(QString(tx("«%1» non contiene numeri.")).arg(qs(x.displayName())));
    return x;
}

// Its values in the unit of another column.
std::vector<double> inUnitOf(const Column& c, const Column& first) {
    std::vector<double> v = c.kept();
    const auto from = c.parsedUnit().unit, to = first.parsedUnit().unit;
    if (from.dim != to.dim) refuse(QString(tx("«%1» e «%2» sono grandezze diverse.")).arg(qs(first.displayName()), qs(c.displayName())));
    if (from.factor != to.factor || from.offset != to.offset)
        for (double& x : v) x = (x * from.factor + from.offset - to.offset) / to.factor;
    return v;
}

// The level of each row and the names of the levels: numbers in order, words as they come.
std::vector<int> levels(const Column& c, size_t rows, QStringList& names) {
    std::vector<QString> each(rows);
    std::vector<double> values;
    for (size_t k = 0; k < rows; ++k) {
        if (c.isOut(k)) continue;
        if (c.kind == ColumnKind::Text) {
            each[k] = qs(c.textAt(k)).trimmed();
        } else if (std::isfinite(c.value(k))) {
            each[k] = num(c.value(k), 10);
            values.push_back(c.value(k));
        }
    }
    std::sort(values.begin(), values.end());
    for (double v : values)
        if (names.isEmpty() || names.last() != num(v, 10)) names << num(v, 10);
    std::vector<int> out(rows, -1);
    for (size_t k = 0; k < rows; ++k) {
        if (each[k].isEmpty()) continue;
        int at = static_cast<int>(names.indexOf(each[k]));
        if (at < 0) at = static_cast<int>(names.size()), names << each[k];
        out[k] = at;
    }
    if (names.size() > 100) refuse(QString(tx("«%1» ha più di 100 livelli diversi: scegli la colonna che dice il gruppo.")).arg(qs(c.displayName())));
    return out;
}

QString p(double v) { return std::isnan(v) ? QString("—") : v < 1e-4 ? "< 0.0001" : num(v, 3); }
QString bold(const QString& s) { return "<b>" + s + "</b>"; }
QString gdl(double v) { return num(v, 4); }

Worksheet* newSheet(MainWindow& mw, const QString& name, Done& d) {
    Worksheet* w = mw.project()->addSheet(name);
    d.sheets.append(w->id);
    return w;
}

QStringList yesNo(const std::vector<double>& ps, double alpha) {
    QStringList o;
    for (double v : ps) o << (v < alpha ? tx("sì") : tx("no"));
    return o;
}

void note(LayerSpec& L, const QString& text, double x, double y) {
    AnnotationSpec a;
    a.text = text;
    a.at = {x, y};
    L.annotations.append(a);
}

// Bars with the deviation, the name of each under and its letters above.
void bars(MainWindow& mw, Worksheet* w, const QString& title, int mean, int sd, const QStringList& names, const QStringList& letters, Done& d) {
    GraphWindow* g = graphOf(mw, w, title, {{0, mean, SeriesStyle::Columns}});
    d.graphs.append(g->graphId());
    LayerSpec& L = g->graph()->layers[0];
    L.series[0].errCol = w->columns[static_cast<size_t>(sd)].id;
    L.legend = false;
    double lo = 0, hi = 0;
    const auto &m = w->columns[static_cast<size_t>(mean)].data, &s = w->columns[static_cast<size_t>(sd)].data;
    for (size_t k = 0; k < m.size(); ++k) {
        const double e = std::isfinite(s[k]) ? s[k] : 0;
        lo = std::min(lo, m[k] - e);
        hi = std::max(hi, m[k] + e);
    }
    const double tall = hi > lo ? hi - lo : 1;
    L.y.autoRange = L.x.autoRange = false;
    L.y.min = lo < 0 ? lo - 0.14 * tall : 0;
    L.y.max = hi + 0.16 * tall;
    L.x.min = 0.4;
    L.x.max = static_cast<double>(m.size()) + 0.6;
    L.x.step = 1;
    // few groups: their names on the graph; many: in the sheet, by number
    if (names.size() <= 12)
        for (int k = 0; k < names.size(); ++k) {
            const auto i = static_cast<size_t>(k);
            const double top = std::max(0.0, m[i]) + (std::isfinite(s[i]) && m[i] >= 0 ? s[i] : 0);
            note(L, names[k] + (letters.isEmpty() ? QString() : "\n/b" + letters[k] + "/b"), k + 1, top + (letters.isEmpty() ? 0.05 : 0.08) * tall);
        }
    mw.project()->notifyGraph(g->graphId());
}

}  // namespace

NamedGroups groupsOf(const Project& pr, const GroupsOf& g) {
    const Worksheet& w = sheetOf(pr, g.sheet);
    NamedGroups o;
    if (g.value >= 0) {
        const Column &v = numbers(w, g.value), &f = columnAt(w, g.factor);
        if (g.value == g.factor) refuse(tx("Valori e gruppi sono la stessa colonna."));
        const auto x = v.kept();
        const auto at = levels(f, x.size(), o.names);
        o.values.resize(static_cast<size_t>(o.names.size()));
        for (size_t k = 0; k < x.size(); ++k)
            if (at[k] >= 0 && std::isfinite(x[k])) o.values[static_cast<size_t>(at[k])].push_back(x[k]);
        for (int k = static_cast<int>(o.names.size()); k-- > 0;)
            if (o.values[static_cast<size_t>(k)].empty()) o.names.removeAt(k), o.values.erase(o.values.begin() + k);
        o.unit = qs(v.unit);
        o.quantity = qs(v.displayName());
    } else {
        if (g.columns.size() < 2) refuse(tx("Servono almeno due colonne, una per gruppo."));
        const Column& first = numbers(w, g.columns[0]);
        for (int c : g.columns) {
            const Column& x = numbers(w, c);
            // measures repeated under the same name are told apart by the comment
            o.names << qs(!x.comment.empty() ? x.comment : x.displayName());
            o.values.push_back({});
            for (double v : inUnitOf(x, first))
                if (std::isfinite(v)) o.values.back().push_back(v);
        }
        if (QSet<QString>(o.names.begin(), o.names.end()).size() < o.names.size())
            for (int k = 0; k < o.names.size(); ++k) o.names[k] = qs(w.columns[static_cast<size_t>(g.columns[k])].name) + " " + o.names[k];
        o.unit = qs(first.unit);
        o.quantity = tx("Media");
    }
    if (o.names.size() < 2) refuse(tx("Servono almeno due gruppi."));
    return o;
}

// ================================================================== groups

Done compareGroups(MainWindow& mw, const GroupsOf& from, const CompareGroups& c) {
    const NamedGroups g = groupsOf(*mw.project(), from);
    const QString of = qs(sheetOf(*mw.project(), from.sheet).name);
    const bool ranks = c.test == CompareGroups::Kruskal;
    Done d;
    // everything that may refuse comes before anything is made
    const st::Anova a = ranks ? st::Anova() : st::anovaOneWay(g.values);
    const st::Test t = c.test == CompareGroups::Welch ? st::welchAnova(g.values) : ranks ? st::kruskalWallis(g.values) : st::Test{a.F, double(a.dfBetween), double(a.dfWithin), a.p};
    const bool pairwise = c.pairs != CompareGroups::None;
    const st::PostHoc how = ranks ? st::PostHoc::Dunn : c.test == CompareGroups::Welch ? st::PostHoc::GamesHowell
                          : c.pairs == CompareGroups::Bonferroni ? st::PostHoc::Bonferroni : c.pairs == CompareGroups::Holm ? st::PostHoc::Holm : st::PostHoc::Tukey;
    if (pairwise && how == st::PostHoc::GamesHowell && g.names.size() > 30) refuse(tx("Con Welch i confronti a coppie arrivano a 30 gruppi: scegli «nessuno», o un altro test."));  // each pair has its own integral
    const auto pairs = pairwise ? st::compareAll(g.values, how, c.alpha) : std::vector<st::Pair>();
    std::vector<double> n, mean, sd, sem, median, index, centre;
    for (const auto& v : g.values) {
        const auto s = st::describe(v);
        index.push_back(static_cast<double>(index.size()) + 1);
        n.push_back(s.n), mean.push_back(s.mean), sd.push_back(s.sd), sem.push_back(s.sem), median.push_back(s.median);
    }
    centre = mean;
    if (ranks && pairwise) {
        // from the differences of the mean ranks, all against the first group
        centre.assign(mean.size(), 0.0);
        for (const st::Pair& x : pairs)
            if (x.a == 0) centre[static_cast<size_t>(x.b)] = -x.diff;
    }
    QStringList letters;
    if (pairwise)
        for (const auto& l : st::letters(centre, pairs, c.alpha)) letters << qs(l);

    const QString test = c.test == CompareGroups::Welch ? tx("ANOVA di Welch") : ranks ? tx("Kruskal-Wallis") : tx("ANOVA a una via");
    const QString method = how == st::PostHoc::Tukey ? "Tukey" : how == st::PostHoc::Bonferroni ? "Bonferroni" : how == st::PostHoc::Holm ? "Holm" : how == st::PostHoc::GamesHowell ? "Games-Howell" : tx("Dunn con correzione di Holm");
    const std::string unit = ss(g.unit);
    Worksheet* w = newSheet(mw, tx("Gruppi ") + of, d);
    addCol(w, ColumnRole::X, tx("Gruppo"), "", index);
    addText(w, tx("Nome"), g.names);
    addCol(w, ColumnRole::None, "N", "", n);
    addCol(w, ColumnRole::Y, g.quantity, unit, mean);
    addCol(w, ColumnRole::YErr, tx("Deviazione standard"), unit, sd);
    addCol(w, ColumnRole::None, tx("Errore std della media"), unit, sem);
    addCol(w, ColumnRole::None, tx("Mediana"), unit, median);
    if (pairwise) addText(w, tx("Lettere"), letters);
    finish(mw, w);
    const quint64 groupSheet = w->id;

    if (pairwise) {
        Worksheet* q = newSheet(mw, tx("Confronti ") + of, d);
        QStringList first, second;
        std::vector<double> diff, low, high, ps;
        for (const st::Pair& x : pairs) {
            first << g.names[x.a];
            second << g.names[x.b];
            diff.push_back(x.diff), low.push_back(x.low), high.push_back(x.high), ps.push_back(x.p);
        }
        addText(q, tx("Gruppo"), first);
        addText(q, tx("Con"), second);
        addCol(q, ColumnRole::Y, ranks ? tx("Differenza dei ranghi medi") : tx("Differenza"), ranks ? "" : unit, diff);
        if (std::isfinite(low[0])) {
            addCol(q, ColumnRole::None, QString(tx("Da (%1%)")).arg(num(100 * (1 - c.alpha), 4)), unit, low);
            addCol(q, ColumnRole::None, QString(tx("A (%1%)")).arg(num(100 * (1 - c.alpha), 4)), unit, high);
        }
        addCol(q, ColumnRole::None, tx("p corretto"), "", ps);
        addText(q, tx("Significativo"), yesNo(ps, c.alpha));
        finish(mw, q);
    }
    bars(mw, mw.project()->sheet(groupSheet), QString(tx("Confronto tra gruppi: %1")).arg(of), 3, 4, g.names, letters, d);

    // ---- what it says
    QString html;
    if (c.test == CompareGroups::Anova) {
        html = table({{bold(tx("Fonte")), bold("SS"), bold(tx("gdl")), bold("MS"), bold("F"), bold("p")},
                      {tx("Fra i gruppi"), num(a.ssBetween), QString::number(a.dfBetween), num(a.msBetween), num(a.F, 4), p(a.p)},
                      {tx("Nei gruppi"), num(a.ssWithin), QString::number(a.dfWithin), num(a.msWithin), "", ""}});
        d.add("η²", "", a.ssBetween / (a.ssBetween + a.ssWithin));
    }
    d.values.prepend({"p", "", t.p});
    d.values.prepend({ranks ? "H" : "F", "", t.statistic});
    html += QString("%1 = %2, %3 = %4%5, p = %6<br>").arg(ranks ? "H" : "F", num(t.statistic, 4), tx("gdl"), gdl(t.df1), ranks ? QString() : "; " + gdl(t.df2), p(t.p).toHtmlEscaped());
    if (!ranks) {
        const st::Test v = st::levene(g.values);
        d.add(tx("p di Levene"), "", v.p);
        html += QString(tx("Varianze (Levene): p = %1<br>")).arg(p(v.p).toHtmlEscaped());
        if (v.p < 0.05 && c.test == CompareGroups::Anova) d.notes << tx("Le varianze dei gruppi sono diverse: è più adatta l'ANOVA di Welch.");
    }
    if (std::any_of(n.begin(), n.end(), [](double x) { return x < 5; }) && ranks) d.notes << tx("Con meno di 5 valori per gruppo la p di Kruskal-Wallis è approssimata.");
    if (pairwise) {
        QStringList differ;
        for (const st::Pair& x : pairs)
            if (x.p < c.alpha) differ << g.names[x.a].toHtmlEscaped() + " – " + g.names[x.b].toHtmlEscaped() + " (p " + (x.p < 1e-4 ? "&lt; 0.0001" : "= " + num(x.p, 3)) + ")";
        html += QString(tx("Coppie diverse (%1): ")).arg(method) + (differ.isEmpty() ? tx("nessuna") : differ.size() > 15 ? QString(tx("%1 su %2, nel foglio")).arg(differ.size()).arg(pairs.size()) : differ.join(", ")) + "<br>";
        if (t.p >= c.alpha && !differ.isEmpty()) d.notes << tx("Il test complessivo non è significativo: prendi con cautela le singole coppie.");
    }
    html += bold(t.p < c.alpha ? QString(tx("Almeno un gruppo è diverso (p < %1)")).arg(num(c.alpha)).toHtmlEscaped() : tx("Nessuna differenza significativa"));
    for (const QString& s : d.notes) html += "<br><span style='color:#a60'>" + s.toHtmlEscaped() + "</span>";
    mw.log(test + " — " + of, html);
    return d;
}

// ============================================================= two factors

Done twoFactors(MainWindow& mw, const TwoFactors& c) {
    const Worksheet& w = sheetOf(*mw.project(), c.sheet);
    const Column &y = numbers(w, c.value), &fa = columnAt(w, c.a), &fb = columnAt(w, c.b);
    if (c.a == c.b || c.value == c.a || c.value == c.b) refuse(tx("Valori e fattori devono essere tre colonne diverse."));
    const auto v = y.kept();
    QStringList na, nb;
    auto la = levels(fa, v.size(), na), lb = levels(fb, v.size(), nb);
    // a level seen only where the value is missing is no level
    auto prune = [&](std::vector<int>& mine, const std::vector<int>& other, QStringList& names) {
        std::vector<int> seen(static_cast<size_t>(names.size()), 0);
        for (size_t k = 0; k < v.size(); ++k)
            if (mine[k] >= 0 && other[k] >= 0 && std::isfinite(v[k])) seen[static_cast<size_t>(mine[k])] = 1;
        QStringList left;
        for (size_t k = 0; k < seen.size(); ++k)
            if (seen[k]) left << names[static_cast<int>(k)];
        for (int& k : mine) k = k >= 0 ? static_cast<int>(left.indexOf(names[k])) : -1;
        names = left;
    };
    prune(la, lb, na);
    prune(lb, la, nb);
    const st::TwoWay t = st::anovaTwoWay(v, la, lb, c.interaction);
    const QString of = qs(w.name), A = qs(fa.displayName()), B = qs(fb.displayName()), Y = qs(y.displayName());
    const std::string unit = y.unit;
    Done d;
    QStringList source{A, B};
    std::vector<st::Effect> e{t.a, t.b};
    if (t.interaction) source << A + " × " + B, e.push_back(t.ab);
    source << tx("Errore"), e.push_back(t.error);
    std::vector<double> ss, df, ms, F, ps, eta;
    for (size_t k = 0; k < e.size(); ++k) {
        const bool last = k + 1 == e.size();
        ss.push_back(e[k].ss), df.push_back(e[k].df), ms.push_back(e[k].ms);
        F.push_back(last ? NAN : e[k].F), ps.push_back(last ? NAN : e[k].p), eta.push_back(last ? NAN : e[k].eta2);
    }
    Worksheet* o = newSheet(mw, tx("ANOVA due vie ") + of, d);
    addText(o, tx("Fonte"), source);
    addCol(o, ColumnRole::None, "SS", "", ss);
    addCol(o, ColumnRole::None, tx("Gradi di libertà"), "", df);
    addCol(o, ColumnRole::None, "MS", "", ms);
    addCol(o, ColumnRole::Y, "F", "", F);
    addCol(o, ColumnRole::None, "p", "", ps);
    addCol(o, ColumnRole::None, tx("η² parziale"), "", eta);
    finish(mw, o);

    // the means: parallel lines when the factors do not interact
    Worksheet* m = newSheet(mw, tx("Medie ") + of, d);
    std::vector<double> x;
    bool numeric = fa.kind == ColumnKind::Number;
    for (int k = 0; k < na.size(); ++k) x.push_back(numeric ? na[k].toDouble() : k + 1);
    addCol(m, ColumnRole::X, A, numeric ? fa.unit : "", x);
    addText(m, tx("Livello"), na);
    QList<std::tuple<int, int, SeriesStyle>> lines;
    for (int j = 0; j < nb.size(); ++j) {
        std::vector<double> mean, sd;
        for (int i = 0; i < na.size(); ++i) mean.push_back(t.mean[static_cast<size_t>(i)][static_cast<size_t>(j)]), sd.push_back(t.sd[static_cast<size_t>(i)][static_cast<size_t>(j)]);
        lines.append({0, static_cast<int>(m->columns.size()), SeriesStyle::LineSymbol});
        addCol(m, ColumnRole::Y, Y, unit, mean).comment = ::ss(B + " " + nb[j]);
        addCol(m, ColumnRole::YErr, tx("Deviazione standard"), unit, sd);
    }
    finish(mw, m);
    GraphWindow* g = graphOf(mw, m, QString(tx("Medie di %1")).arg(Y), lines);
    d.graphs.append(g->graphId());
    redrawn(mw, g, [&](LayerSpec& L) {
        for (int j = 0; j < L.series.size(); ++j) {
            L.series[j].errCol = m->columns[static_cast<size_t>(std::get<1>(lines[j]) + 1)].id;
            L.series[j].color = seriesColor(j);
            L.series[j].width = 1.5;
        }
        L.legend = true;
        if (numeric) return;
        L.x.autoRange = false;
        L.x.min = 0.5, L.x.max = na.size() + 0.5, L.x.step = 1;
        if (na.size() <= 12) {
            // the names over the axis
            double lo = HUGE_VAL, hi = -HUGE_VAL;
            for (size_t i = 0; i < t.mean.size(); ++i)
                for (size_t j = 0; j < t.mean[i].size(); ++j)
                    if (std::isfinite(t.mean[i][j])) {
                        const double s = std::isfinite(t.sd[i][j]) ? t.sd[i][j] : 0;
                        lo = std::min(lo, t.mean[i][j] - s), hi = std::max(hi, t.mean[i][j] + s);
                    }
            const double tall = hi > lo ? hi - lo : 1;
            L.y.autoRange = false;
            L.y.min = lo - 0.16 * tall, L.y.max = hi + 0.12 * tall;
            for (int k = 0; k < na.size(); ++k) note(L, na[k], k + 1, lo - 0.1 * tall);
        }
    });

    QList<QStringList> rows{{bold(tx("Fonte")), bold("SS"), bold(tx("gdl")), bold("MS"), bold("F"), bold("p"), bold(tx("η² parziale"))}};
    for (size_t k = 0; k < e.size(); ++k) {
        const bool last = k + 1 == e.size();
        rows << QStringList{source[static_cast<int>(k)].toHtmlEscaped(), num(e[k].ss), QString::number(e[k].df), num(e[k].ms), last ? "" : num(e[k].F, 4), last ? "" : p(e[k].p).toHtmlEscaped(), last ? "" : num(e[k].eta2, 3)};
        if (!last) d.add("F " + source[static_cast<int>(k)], "", e[k].F).add("p " + source[static_cast<int>(k)], "", e[k].p);
    }
    QString html = table(rows);
    QStringList say;
    for (size_t k = 0; k + 1 < e.size(); ++k) say << source[static_cast<int>(k)].toHtmlEscaped() + ": " + (e[k].p < c.alpha ? tx("effetto significativo") : tx("effetto non significativo"));
    html += bold(say.join("; "));
    if (t.interaction && t.ab.p < c.alpha) d.notes << tx("I due fattori interagiscono: l'effetto di uno dipende dal livello dell'altro. Guarda il grafico delle medie.");
    if (!t.balanced) d.notes << tx("I gruppi hanno numerosità diverse: somme dei quadrati di tipo III.");
    for (const QString& s : d.notes) html += "<br><span style='color:#a60'>" + s.toHtmlEscaped() + "</span>";
    mw.log(tx("ANOVA a due vie — ") + of, html);
    return d;
}

// =================================================================== ranks

Done rankTest(MainWindow& mw, quint64 sheet, const QList<int>& columns, RankKind kind, double alpha) {
    const Worksheet& w = sheetOf(*mw.project(), sheet);
    if (kind == RankKind::Friedman ? columns.size() < 3 : columns.size() != 2) refuse(kind == RankKind::Friedman ? tx("Il test di Friedman richiede almeno tre colonne.") : tx("Per questo test servono due colonne."));
    const Column& first = numbers(w, columns[0]);
    st::Groups g;
    QStringList names;
    for (int c : columns) {
        g.push_back(inUnitOf(numbers(w, c), first));
        names << qs(numbers(w, c).displayName());
    }
    Done d;
    QList<QStringList> rows;
    double prob;
    QString title;
    if (kind == RankKind::Friedman) {
        const st::Test t = st::friedman(g);
        title = tx("Friedman");
        prob = t.p;
        d.add("χ²", "", t.statistic);
        rows = {{"χ²", num(t.statistic, 5)}, {tx("gradi di libertà"), gdl(t.df1)}, {tx("righe complete"), gdl(t.df2)}};
    } else {
        const bool pairs = kind == RankKind::Wilcoxon;
        const st::RankTest t = pairs ? st::wilcoxonPaired(g[0], g[1]) : st::mannWhitney(g[0], g[1]);
        title = pairs ? tx("Wilcoxon per dati appaiati") : tx("Mann-Whitney");
        prob = t.p;
        d.add(pairs ? "W" : "U", "", t.statistic).add(tx("Differenza tipica"), qs(first.unit), t.shift);
        rows = {{pairs ? "W" : "U", num(t.statistic, 6)},
                {"N", pairs ? QString::number(t.n1) + (t.n2 < t.n1 ? QString(tx(" (%1 uguali)")).arg(t.n1 - t.n2) : QString()) : QString("%1 / %2").arg(t.n1).arg(t.n2)},
                {tx("differenza tipica (Hodges-Lehmann)"), num(t.shift) + " " + qs(first.parsedUnit().unit.pretty())},
                {tx("calcolo di p"), t.exact ? tx("esatto") : tx("approssimazione normale")}};
    }
    d.add("p", "", prob);
    rows << QStringList{tx("p (due code)"), p(prob).toHtmlEscaped()};
    mw.log(title + " — " + names.join(", "), table(rows) + bold(prob < alpha ? QString(tx("differenza significativa (p < %1)")).arg(num(alpha)).toHtmlEscaped() : tx("Nessuna differenza significativa")));
    return d;
}

// =============================================================== normality

Done normality(MainWindow& mw, quint64 sheet, const QList<int>& columns, double alpha) {
    const Worksheet& w = sheetOf(*mw.project(), sheet);
    if (columns.isEmpty()) refuse(tx("Scegli una colonna."));
    struct Each {
        QString name;
        std::string unit;
        st::Test s, a;
        st::QQ q;
        st::Descriptive d;
    };
    std::vector<Each> all;
    for (int c : columns) {
        const Column& x = numbers(w, c);
        try {
            const auto v = x.kept();
            all.push_back({qs(x.displayName()), x.unit, st::shapiroWilk(v), st::andersonDarling(v), st::qqNormal(v), st::describe(v)});
        } catch (const std::exception& e) {
            refuse("«" + qs(x.displayName()) + "»: " + QString::fromUtf8(e.what()));
        }
    }
    Done d;
    QList<QStringList> rows{{"", bold("N"), bold("Shapiro-Wilk W"), bold("p"), bold("Anderson-Darling A²"), bold("p"), bold(tx("Asimmetria")), bold(tx("Curtosi (eccesso)"))}};
    QStringList not_;
    for (const Each& e : all) {
        rows << QStringList{e.name.toHtmlEscaped(), QString::number(e.d.n), num(e.s.statistic, 4), p(e.s.p).toHtmlEscaped(), num(e.a.statistic, 4), p(e.a.p).toHtmlEscaped(), num(e.d.skewness, 3), num(e.d.kurtosis, 3)};
        const double shown = std::isnan(e.s.p) ? e.a.p : e.s.p;
        d.add("p " + e.name, "", shown);
        if (shown < alpha) not_ << e.name;
        if (e.d.n > 5000) d.notes << QString(tx("%1: oltre 5000 valori conta Anderson-Darling, e anche scarti minimi risultano significativi.")).arg(e.name);
        else if (e.d.n < 8) d.notes << QString(tx("%1: con così pochi valori il test riconosce solo scarti molto grandi.")).arg(e.name);
        Worksheet* q = newSheet(mw, tx("Q-Q ") + e.name, d);
        addCol(q, ColumnRole::X, tx("Quantile normale"), "", e.q.expected);
        addCol(q, ColumnRole::Y, e.name, e.unit, e.q.value);
        const std::vector<double> ends{e.q.expected.front(), e.q.expected.back()};
        addCol(q, ColumnRole::X, tx("Quantile normale"), "", ends);
        addCol(q, ColumnRole::Y, tx("Normale"), e.unit, {e.q.mean + e.q.sd * ends[0], e.q.mean + e.q.sd * ends[1]});
        finish(mw, q);
        GraphWindow* g = graphOf(mw, q, QString(tx("Q-Q di %1")).arg(e.name), {{0, 1, SeriesStyle::Scatter}, {2, 3, SeriesStyle::Line}});
        d.graphs.append(g->graphId());
        redrawn(mw, g, [](LayerSpec& L) { L.series[1].width = 1.5; });
    }
    QString html = table(rows) + bold(not_.isEmpty() ? tx("Nessuno scarto significativo dalla distribuzione normale") : QString(tx("Non normali (p < %1): %2")).arg(num(alpha), not_.join(", ")).toHtmlEscaped());
    for (const QString& s : d.notes) html += "<br><span style='color:#a60'>" + s.toHtmlEscaped() + "</span>";
    mw.log(tx("Test di normalità — ") + qs(w.name), html);
    return d;
}

// ==================================================== principal components

Done components(MainWindow& mw, const Components& c) {
    const Worksheet& w = sheetOf(*mw.project(), c.sheet);
    if (c.columns.size() < 2) refuse(tx("Servono almeno due colonne."));
    std::vector<std::vector<double>> v;
    size_t n = 0;
    for (int k : c.columns) {
        v.push_back(numbers(w, k).kept());
        n = std::max(n, v.back().size());
    }
    if (!c.standard)
        for (int k : c.columns)
            if (numbers(w, k).parsedUnit().unit.dim != numbers(w, c.columns[0]).parsedUnit().unit.dim) refuse(tx("Le colonne sono grandezze diverse: dividile per la deviazione standard."));
    std::vector<size_t> rows;
    for (size_t i = 0; i < n; ++i)
        if (std::all_of(v.begin(), v.end(), [i](const auto& x) { return i < x.size() && std::isfinite(x[i]); })) rows.push_back(i);
    if (rows.size() > 20000 || std::min(rows.size(), v.size()) > 400) refuse(tx("Troppi dati: al massimo 20000 righe, e 400 fra righe e colonne sul lato più corto."));
    sing::Mat X(static_cast<int>(rows.size()), static_cast<int>(v.size()));
    for (int i = 0; i < X.rows; ++i)
        for (int j = 0; j < X.cols; ++j) X(i, j) = v[static_cast<size_t>(j)][rows[static_cast<size_t>(i)]];
    const st::Pca r = st::pca(X, c.standard, c.keep > 0 ? c.keep : -1);
    const int all = static_cast<int>(r.share.size()), keep = std::min(r.scores.cols, 20);
    const QString of = qs(w.name);
    Done d;
    auto pc = [](int k) { return QString("PC%1").arg(k + 1); };
    auto axis = [&](int k) { return QString("PC%1 (%2%)").arg(k + 1).arg(prefs::inGraph(num(100 * r.share[static_cast<size_t>(k)], 3))); };

    // ---- the rows on the components
    Worksheet* s = newSheet(mw, tx("PCA punteggi ") + of, d);
    std::vector<double> index;
    QStringList label;
    for (size_t i : rows) {
        index.push_back(static_cast<double>(i) + 1);
        if (c.label >= 0) {
            const Column& l = columnAt(w, c.label);
            label << (l.kind == ColumnKind::Text ? qs(l.textAt(i)).trimmed() : num(l.value(i), 10));
        }
    }
    addCol(s, ColumnRole::None, tx("Riga"), "", index);
    if (c.label >= 0) addText(s, qs(columnAt(w, c.label).displayName()), label);
    const int firstScore = static_cast<int>(s->columns.size());
    for (int k = 0; k < keep; ++k) {
        std::vector<double> x;
        for (int i = 0; i < r.scores.rows; ++i) x.push_back(r.scores(i, k));
        addCol(s, k == 0 ? ColumnRole::X : ColumnRole::Y, pc(k), "", x);
    }
    // the same label on many rows is a group, with its colour: a column for each
    QStringList groups = label;
    groups.removeAll(QString());
    groups.removeDuplicates();
    const bool coloured = groups.size() >= 2 && groups.size() <= 10 && groups.size() * 2 <= label.size() && keep > 1;
    const int firstGroup = static_cast<int>(s->columns.size());
    if (coloured)
        for (const QString& g : groups) {
            std::vector<double> x;
            for (int i = 0; i < r.scores.rows; ++i) x.push_back(label[i] == g ? r.scores(i, 1) : NAN);
            addCol(s, ColumnRole::Y, pc(1), "", x).comment = ss(g);
        }
    finish(mw, s);

    // ---- the weight of each column
    Worksheet* q = newSheet(mw, tx("PCA pesi ") + of, d);
    QStringList variable;
    std::vector<double> at;
    bool numeric = true;  // spectra: the wavelengths are the names of the columns
    for (int k : c.columns) {
        const Column& x = numbers(w, k);
        variable << qs(x.displayName());
        const auto m = QRegularExpression(R"(^\s*(-?\d+(?:[.,]\d+)?)\s*[^\d\s]*\s*$)").match(qs(!x.comment.empty() ? x.comment : x.displayName()));
        numeric = numeric && m.hasMatch();
        at.push_back(m.hasMatch() ? m.captured(1).replace(',', '.').toDouble() : 0);
    }
    if (!numeric)
        for (size_t k = 0; k < at.size(); ++k) at[k] = static_cast<double>(k) + 1;
    addCol(q, ColumnRole::X, numeric ? tx("Variabile") : tx("Numero"), "", at);
    addText(q, tx("Colonna"), variable);
    for (int k = 0; k < keep; ++k) {
        std::vector<double> x;
        for (int j = 0; j < r.loadings.rows; ++j) x.push_back(r.loadings(j, k));
        addCol(q, ColumnRole::Y, tx("Peso su ") + pc(k), "", x);
    }
    finish(mw, q);

    Worksheet* e = newSheet(mw, tx("PCA varianza ") + of, d);
    std::vector<double> number, share, sum;
    for (int k = 0; k < all; ++k) {
        number.push_back(k + 1);
        share.push_back(100 * r.share[static_cast<size_t>(k)]);
        sum.push_back(share.back() + (k ? sum.back() : 0));
    }
    addCol(e, ColumnRole::X, tx("Componente"), "", number);
    addCol(e, ColumnRole::None, tx("Autovalore"), "", r.eigenvalue);
    addCol(e, ColumnRole::Y, tx("Varianza spiegata"), "%", share);
    addCol(e, ColumnRole::Y, tx("Cumulata"), "%", sum);
    finish(mw, e);

    // ---- graphs
    if (keep > 1) {
        QList<std::tuple<int, int, SeriesStyle>> series;
        if (coloured)
            for (int k = 0; k < groups.size(); ++k) series.append({firstScore, firstGroup + k, SeriesStyle::Scatter});
        else series.append({firstScore, firstScore + 1, SeriesStyle::Scatter});
        GraphWindow* g = graphOf(mw, s, tx("PCA: punteggi"), series);
        d.graphs.append(g->graphId());
        redrawn(mw, g, [&](LayerSpec& L) {
            L.x.title = axis(0);
            L.y.title = axis(1);
            for (int k = 0; k < L.series.size(); ++k) L.series[k].color = seriesColor(k), L.series[k].symbolSize = 7;
            L.legend = coloured;
            if (coloured || label.isEmpty() || label.size() > 30) return;
            double lo = HUGE_VAL, hi = -HUGE_VAL;
            for (int i = 0; i < r.scores.rows; ++i) lo = std::min(lo, r.scores(i, 1)), hi = std::max(hi, r.scores(i, 1));
            for (int i = 0; i < r.scores.rows; ++i)
                if (!label[i].isEmpty()) note(L, label[i], r.scores(i, 0), r.scores(i, 1) + 0.045 * (hi - lo));
        });
    }
    {
        QList<std::tuple<int, int, SeriesStyle>> series;
        const bool lines = numeric && at.size() > 12;
        for (int k = 0; k < std::min(keep, 3); ++k) series.append({0, 2 + k, lines ? SeriesStyle::Line : SeriesStyle::LineSymbol});
        GraphWindow* g = graphOf(mw, q, tx("PCA: pesi"), series);
        d.graphs.append(g->graphId());
        redrawn(mw, g, [&](LayerSpec& L) {
            L.y.title = tx("Peso");
            if (!numeric) L.x.step = at.size() <= 20 ? 1 : 0, L.x.title = tx("Colonna, nell'ordine del foglio");
            for (int k = 0; k < L.series.size(); ++k) L.series[k].color = seriesColor(k), L.series[k].width = 1.5, L.series[k].name = pc(k);
            L.legend = true;
        });
    }
    QList<QStringList> say{{bold(tx("Componente")), bold(tx("Autovalore")), bold(tx("Varianza spiegata")), bold(tx("Cumulata"))}};
    for (int k = 0; k < keep; ++k) {
        const auto i = static_cast<size_t>(k);
        say << QStringList{pc(k), num(r.eigenvalue[i]), num(share[i], 4) + " %", num(sum[i], 4) + " %"};
        d.add(tx("Varianza spiegata ") + pc(k), "%", share[i]);
    }
    if (rows.size() < n) d.notes << QString(tx("%1 righe incomplete o escluse sono rimaste fuori.")).arg(n - rows.size());
    QString html = table(say) + QString(tx("%1 righe, %2 colonne, %3")).arg(rows.size()).arg(v.size()).arg(c.standard ? tx("divise per la deviazione standard") : tx("solo centrate sulla media"));
    for (const QString& t : d.notes) html += "<br><span style='color:#a60'>" + t.toHtmlEscaped() + "</span>";
    mw.log(tx("Componenti principali — ") + of, html);
    return d;
}

// ================================================================= windows

namespace {

struct Sheet {
    const Worksheet* w = nullptr;
    QList<int> chosen;  // selected columns
};
Sheet front(MainWindow& mw) {
    Sheet s;
    if (WorksheetWindow* win = mw.lastSheetWindow()) {
        s.w = win->sheet();
        s.chosen = win->selectedColumns();
    }
    if (!s.w) QMessageBox::information(&mw, tx("Statistica"), tx("Apri prima un foglio con i dati."));
    return s;
}

QString labelOf(const Column& c) { return qs(c.name) + " — " + qs(c.displayName()) + (c.comment.empty() ? QString() : " (" + qs(c.comment) + ")"); }

// The columns to tick: those selected, or else the likely ones.
QListWidget* columnList(const Sheet& s, bool allNumbers) {
    auto* l = new QListWidget;
    int some = 0;
    for (int c : s.chosen) some += c >= 0 && c < static_cast<int>(s.w->columns.size()) && s.w->columns[static_cast<size_t>(c)].kind == ColumnKind::Number;
    for (int k = 0; k < static_cast<int>(s.w->columns.size()); ++k) {
        const Column& c = s.w->columns[static_cast<size_t>(k)];
        if (c.kind != ColumnKind::Number) continue;
        auto* i = new QListWidgetItem(labelOf(c), l);
        i->setData(Qt::UserRole, k);
        i->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        const bool on = some > 1 || (some == 1 && !allNumbers) ? s.chosen.contains(k) : c.role == ColumnRole::Y && c.size() > 0;
        i->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    }
    l->setMinimumHeight(120);
    l->setMaximumHeight(190);
    return l;
}

QList<int> ticked(const QListWidget* l) {
    QList<int> o;
    for (int k = 0; k < l->count(); ++k)
        if (l->item(k)->checkState() == Qt::Checked) o << l->item(k)->data(Qt::UserRole).toInt();
    return o;
}

QComboBox* anyColumn(const Worksheet& w, int chosen, bool numbersOnly, bool none = false) {
    auto* b = new QComboBox;
    if (none) b->addItem(tx("nessuna"), -1);
    for (int k = 0; k < static_cast<int>(w.columns.size()); ++k)
        if (!numbersOnly || w.columns[static_cast<size_t>(k)].kind == ColumnKind::Number) b->addItem(labelOf(w.columns[static_cast<size_t>(k)]), k);
    b->setCurrentIndex(std::max(0, b->findData(chosen)));
    return b;
}

// Columns that tell groups: words, or numbers that come back many times.
QList<int> factors(const Worksheet& w) {
    QList<int> o;
    for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < static_cast<int>(w.columns.size()); ++k) {
            const Column& c = w.columns[static_cast<size_t>(k)];
            if ((c.kind == ColumnKind::Text) != (pass == 0) || c.size() < 4) continue;
            std::set<std::string> seen;
            for (size_t i = 0; i < c.size(); ++i)
                if (const auto t = c.kind == ColumnKind::Text ? c.text[i] : c.numberText(i, false); !t.empty()) seen.insert(t);
            if (seen.size() >= 2 && seen.size() * 2 <= c.size()) o << k;
        }
    return o;
}

int measured(const Worksheet& w, const QList<int>& not_) {
    for (ColumnRole r : {ColumnRole::Y, ColumnRole::None, ColumnRole::X})
        for (int k = 0; k < static_cast<int>(w.columns.size()); ++k) {
            const Column& c = w.columns[static_cast<size_t>(k)];
            if (c.kind == ColumnKind::Number && c.role == r && c.size() > 0 && !not_.contains(k)) return k;
        }
    return -1;
}

QComboBox* levelBox() {
    auto* a = new QComboBox;
    for (double v : {0.05, 0.01, 0.1}) a->addItem(prefs::inSheet(num(v)), v);
    return a;
}

QLabel* gray(const QString& s) {
    auto* l = new QLabel("<span style='color:gray'>" + s + "</span>");
    l->setWordWrap(true);
    return l;
}

}  // namespace

void compareGroupsAsking(MainWindow& mw) {
    const Sheet s = front(mw);
    if (!s.w) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("Confronto tra gruppi"));
    auto* f = new QFormLayout(&d);
    const QList<int> fs = factors(*s.w);
    auto* each = new QRadioButton(tx("una colonna per gruppo"));
    auto* one = new QRadioButton(tx("una colonna di valori e una che dice il gruppo"));
    auto* list = columnList(s, false);
    auto* value = anyColumn(*s.w, measured(*s.w, fs), true);
    auto* group = anyColumn(*s.w, fs.isEmpty() ? -1 : fs[0], false);
    f->addRow(tx("I dati sono:"), each);
    f->addRow(QString(), one);
    f->addRow(tx("Gruppi:"), list);
    f->addRow(tx("Valori:"), value);
    f->addRow(tx("Gruppo:"), group);
    auto* test = new QComboBox;
    test->addItems({tx("ANOVA (varianze simili)"), tx("ANOVA di Welch (varianze diverse)"), tx("Kruskal-Wallis (senza ipotesi sulla distribuzione)")});
    auto* pairs = new QComboBox;
    auto* level = levelBox();
    f->addRow(tx("Test:"), test);
    f->addRow(tx("Confronti a coppie:"), pairs);
    f->addRow(tx("Livello di significatività:"), level);
    f->addRow(gray(tx("Nel grafico, i gruppi con una lettera in comune non sono diversi in modo significativo.")));
    auto shape = [=] {
        f->setRowVisible(list, each->isChecked());
        f->setRowVisible(value, one->isChecked());
        f->setRowVisible(group, one->isChecked());
    };
    auto ways = [=] {
        pairs->clear();
        const int k = test->currentIndex();
        if (k == 0) pairs->addItem("Tukey", CompareGroups::Tukey), pairs->addItem("Bonferroni", CompareGroups::Bonferroni), pairs->addItem("Holm", CompareGroups::Holm);
        else pairs->addItem(k == 1 ? QString("Games-Howell") : tx("Dunn con correzione di Holm"), CompareGroups::Tukey);
        pairs->addItem(tx("nessuno"), CompareGroups::None);
    };
    QObject::connect(each, &QRadioButton::toggled, &d, shape);
    QObject::connect(test, &QComboBox::currentIndexChanged, &d, ways);
    (ticked(list).size() < 2 && !fs.isEmpty() ? one : each)->setChecked(true);
    ways();
    shape();
    finishForm(&d, f, [&] {
        GroupsOf g;
        g.sheet = s.w->id;
        if (each->isChecked()) g.columns = ticked(list);
        else g.value = value->currentData().toInt(), g.factor = group->currentData().toInt();
        CompareGroups c;
        c.test = static_cast<CompareGroups::Test>(test->currentIndex());
        c.pairs = static_cast<CompareGroups::Pairs>(pairs->currentData().toInt());
        c.alpha = level->currentData().toDouble();
        compareGroups(mw, g, c);
    });
    d.exec();
}

void twoFactorsAsking(MainWindow& mw) {
    const Sheet s = front(mw);
    if (!s.w) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("ANOVA a due vie"));
    auto* f = new QFormLayout(&d);
    QList<int> fs = factors(*s.w);
    // a number (a temperature) is best along the axis of the graph
    if (fs.size() == 2 && s.w->columns[static_cast<size_t>(fs[0])].kind == ColumnKind::Text) std::swap(fs[0], fs[1]);
    auto* value = anyColumn(*s.w, measured(*s.w, fs), true);
    auto* a = anyColumn(*s.w, fs.value(0, 0), false);
    auto* b = anyColumn(*s.w, fs.value(1, 1), false);
    auto* both = new QCheckBox(tx("Interazione fra i due fattori"));
    both->setChecked(true);
    auto* level = levelBox();
    f->addRow(tx("Valori:"), value);
    f->addRow(tx("Primo fattore:"), a);
    f->addRow(tx("Secondo fattore:"), b);
    f->addRow(QString(), both);
    f->addRow(tx("Livello di significatività:"), level);
    f->addRow(gray(tx("Una riga per misura: il valore e, nelle altre due colonne, il livello di ciascun fattore. I fattori possono essere parole o numeri. L'interazione richiede almeno due misure in qualche combinazione.")));
    finishForm(&d, f, [&] {
        twoFactors(mw, {s.w->id, value->currentData().toInt(), a->currentData().toInt(), b->currentData().toInt(), both->isChecked(), level->currentData().toDouble()});
    });
    d.exec();
}

void rankTestAsking(MainWindow& mw) {
    const Sheet s = front(mw);
    if (!s.w) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("Test non parametrici"));
    auto* f = new QFormLayout(&d);
    auto* kind = new QComboBox;
    kind->addItems({tx("Mann-Whitney: due gruppi indipendenti"), tx("Wilcoxon: due misure degli stessi campioni"), tx("Friedman: tre o più misure degli stessi campioni")});
    auto* list = columnList(s, false);
    if (ticked(list).size() > 2) kind->setCurrentIndex(2);
    auto* level = levelBox();
    f->addRow(tx("Test:"), kind);
    f->addRow(tx("Colonne:"), list);
    f->addRow(tx("Livello di significatività:"), level);
    f->addRow(gray(tx("Usano l'ordine dei valori e non richiedono una distribuzione normale. Per tre o più gruppi indipendenti c'è Kruskal-Wallis in «Confronto tra gruppi».")));
    finishForm(&d, f, [&] { rankTest(mw, s.w->id, ticked(list), static_cast<RankKind>(kind->currentIndex()), level->currentData().toDouble()); });
    d.exec();
}

void normalityAsking(MainWindow& mw) {
    const Sheet s = front(mw);
    if (!s.w) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("Test di normalità"));
    auto* f = new QFormLayout(&d);
    auto* list = columnList(s, false);
    auto* level = levelBox();
    f->addRow(tx("Colonne:"), list);
    f->addRow(tx("Livello di significatività:"), level);
    f->addRow(gray(tx("Shapiro-Wilk e Anderson-Darling, con un grafico Q-Q per colonna: se i dati sono normali, i punti seguono la retta.")));
    finishForm(&d, f, [&] { normality(mw, s.w->id, ticked(list), level->currentData().toDouble()); });
    d.exec();
}

void componentsAsking(MainWindow& mw) {
    const Sheet s = front(mw);
    if (!s.w) return;
    QDialog d(&mw);
    d.setWindowTitle(tx("Componenti principali (PCA)"));
    auto* f = new QFormLayout(&d);
    auto* list = columnList(s, true);
    int words = -1;
    for (int k = static_cast<int>(s.w->columns.size()); k-- > 0;)
        if (s.w->columns[static_cast<size_t>(k)].kind == ColumnKind::Text) words = k;
    auto* label = anyColumn(*s.w, words, false, true);
    auto* standard = new QCheckBox(tx("Dividi ogni colonna per la sua deviazione standard"));
    standard->setChecked(true);
    auto* keep = new QSpinBox;
    keep->setRange(0, 20);
    keep->setSpecialValueText(tx("quelle che spiegano il 95%"));
    f->addRow(tx("Variabili:"), list);
    f->addRow(tx("Nomi o gruppi delle righe:"), label);
    f->addRow(QString(), standard);
    f->addRow(tx("Componenti:"), keep);
    f->addRow(gray(tx("Una riga per campione, una colonna per variabile. Dividere per la deviazione standard serve quando le colonne hanno unità o ampiezze diverse; per gli spettri di solito si toglie.")));
    finishForm(&d, f, [&] { components(mw, {s.w->id, ticked(list), label->currentData().toInt(), standard->isChecked(), keep->value()}); });
    d.exec();
}

}  // namespace analysis
