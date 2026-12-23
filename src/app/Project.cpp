#include "app/Lang.h"
#include "app/Project.h"

#include <QFile>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string ss(const QString& s) { return s.toStdString(); }

Project::Project(QObject* parent) : QObject(parent) { newConstants(); }

void Project::newConstants() {
    constants_ = std::make_shared<Worksheet>();
    constants_->name = ss(tx("Costanti"));
    constants_->addColumn(ColumnRole::Label, "Nome").kind = ColumnKind::Text;
    constants_->addColumn(ColumnRole::Y, "Valore").unitAuto = false;
    constants_->addColumn(ColumnRole::Label, "Unità").kind = ColumnKind::Text;
    table_->clear();
}

std::set<std::string> Project::columnNames() const {
    std::set<std::string> n;
    for (const auto& s : sheets)
        for (const Column& c : s->columns) n.insert(c.name);
    return n;
}

void Project::checkConstantNames(const Worksheet& before) {
    Worksheet trial = *constants_;
    const sing::ConstantTable t = sing::readConstants(trial, columnNames());
    QStringList refused;
    auto times = [](const Column& c, const std::string& n) { return std::count(c.text.begin(), c.text.end(), n); };
    for (size_t r = 0; r < t.size(); ++r) {
        const std::string was = before.columns[0].textAt(r), now = t[r].name;
        if (was == now || t[r].badColumn != 0 || now.empty()) continue;
        const auto old = times(before.columns[0], now);
        if (old && times(trial.columns[0], now) <= old) continue;  // a row that only moved
        // a constant in use never loses its name to a wrong one; a new one only if it collides
        const bool usable = r < table_->size() && !was.empty() && (*table_)[r].badColumn != 0;
        if (!t[r].conflict && !usable) continue;
        refused << "«" + qs(now) + "»: " + qs(t[r].error);
        constants_->columns[0].setText(r, was);
    }
    if (!refused.isEmpty()) emit conflict(tx("Nome della costante rifiutato.") + "\n" + refused.join("\n"));
}

void Project::followConstants(const sing::ConstantTable& before) {
    std::set<std::string> was, now;
    const Column& names = constants_->columns[0];
    for (const auto& k : before) was.insert(k.name);
    for (const auto& n : names.text) now.insert(n);
    std::map<std::string, std::string> renamed;
    for (size_t r = 0; r < before.size(); ++r) {
        const std::string &a = before[r].name, b = names.textAt(r);
        // same row, one name gone and one never seen: rows moved or deleted do not look like this
        if (!a.empty() && !b.empty() && !now.count(a) && !was.count(b)) renamed[a] = b;
    }
    if (renamed.empty()) return;
    int count = 0;
    for (std::string& f : constants_->columns[1].cellFormulas) {
        const std::string g = sing::followConstantNames(f, renamed);
        count += g != f;
        f = g;
    }
    auto follow = [&](Worksheet& w) {
        int n = 0;
        for (Column& c : w.columns) {
            const std::string g = sing::followConstantNames(c.formula, renamed);
            n += g != c.formula;
            c.formula = g;
        }
        return n;
    };
    for (const auto& s : sheets) count += follow(*s);
    // the steps to undo too: going back must not bring an old name
    for (auto* stacks : {&undo_, &redo_})
        for (auto& [id, st] : *stacks)
            if (!isConstants(id))
                for (Worksheet& w : st) follow(w);
    if (count) emit notice(tx("Formule aggiornate con i nuovi nomi: %1.").arg(count));
}

Project::Added Project::addConstant(const QString& name, double value, const QString& unit) {
    const std::string n = ss(name);
    for (const auto& k : *table_)
        if (k.name == n) return std::fabs(k.value - value) <= 1e-9 * std::fabs(value) && k.unit == ss(unit) ? Added::Same : Added::Other;
    Worksheet& w = *constants_;
    size_t row = w.rowCount();
    auto empty = [&w](size_t r) {
        return w.columns[0].textAt(r).empty() && w.columns[2].textAt(r).empty() && w.columns[1].cellFormula(r).empty() && w.columns[1].numberText(r, false).empty();
    };
    while (row > 0 && empty(row - 1)) --row;
    beginEdit(w.id);
    w.columns[0].setText(row, n);
    w.columns[1].setValue(row, value);
    w.columns[2].setText(row, ss(unit));
    endEdit(w.id);
    for (const auto& k : *table_)
        if (k.name == n && k.error.empty()) return Added::Yes;
    undo(w.id);  // the name was refused: no row without it
    redo_[w.id].clear();
    return Added::Refused;
}

void Project::constantsChanged() {
    *table_ = sing::readConstants(*constants_, columnNames());
    for (const auto& s : sheets) {
        bool uses = false;
        for (const Column& c : s->columns) uses = uses || c.formula.find('$') != std::string::npos;
        if (!uses) continue;
        s->recalc();
        emit sheetChanged(s->id);
    }
}

// A name freed or taken by a column may free or stop a constant.
void Project::columnsChanged() {
    if (table_->empty()) return;
    const std::set<std::string> n = columnNames();
    for (const auto& k : *table_)
        if (k.badColumn == 0 ? k.conflict : n.count(k.name) > 0) {
            constantsChanged();
            emit sheetChanged(constants_->id);
            return;
        }
}

Worksheet* Project::sheet(quint64 id) const {
    if (constants_->id == id) return constants_.get();
    for (const auto& s : sheets)
        if (s->id == id) return s.get();
    return nullptr;
}

GraphSpec* Project::graph(quint64 id) const {
    for (const auto& g : graphs)
        if (g->id == id) return g.get();
    return nullptr;
}

AnalysisSpec* Project::analysis(quint64 id) const {
    for (const auto& a : analyses)
        if (a->id == id) return a.get();
    return nullptr;
}

const CalibrationSpec* Project::calibration(quint64 id) const {
    for (const auto& c : calibrations)
        if (c.id == id) return &c;
    return nullptr;
}

void Project::setCalibrations(std::vector<CalibrationSpec> c) {
    calibrations = std::move(c);
    setModified();
    emit calibrationsChanged();
}

QJsonObject toJson(const CalibrationSpec& c) {
    auto number = [](double v) { return std::isfinite(v) ? QJsonValue(v) : QJsonValue(); };
    QJsonArray rows;
    for (const auto& k : c.data.compounds) {
        QJsonObject row{{"name", qs(k.name)}, {"time", number(k.time)}, {"window", number(k.window)},
                                {"slope", number(k.slope)}, {"intercept", number(k.intercept)}, {"seSlope", number(k.seSlope)},
                                {"seIntercept", number(k.seIntercept)}, {"signalUnit", qs(k.signalUnit)}, {"concUnit", qs(k.concUnit)},
                                {"min", number(k.cMin)}, {"max", number(k.cMax)}, {"molarMass", number(k.molarMass)}};
        if (std::isfinite(k.lod)) row["lod"] = k.lod;
        if (std::isfinite(k.loq)) row["loq"] = k.loq;
        if (!k.standards.empty()) {
            QJsonArray standards;
            for (const auto& s : k.standards)
                standards.append(std::isfinite(s.isSignal) || std::isfinite(s.isConc) ? QJsonArray{s.conc, s.signal, number(s.isSignal), number(s.isConc)}
                                                                                      : QJsonArray{s.conc, s.signal});
            row["standards"] = standards;
            row["throughZero"] = k.throughZero;
            row["weight"] = static_cast<int>(k.weight);
            row["noise"] = static_cast<int>(k.noise);
            row["blankSd"] = number(k.blankSd);
        }
        rows.append(row);
    }
    return {{"id", QString::number(c.id)}, {"name", c.name}, {"timeUnit", qs(c.data.timeUnit)},
            {"height", c.data.height}, {"inverse", c.data.inverse}, {"compounds", rows},
            {"internal", qs(c.data.internal)}, {"internalConc", number(c.data.internalConc)}};
}

CalibrationSpec calibrationFromJson(const QJsonObject& o) {
    CalibrationSpec c;
    c.id = o["id"].toString().toULongLong();
    c.name = o["name"].toString();
    c.data.timeUnit = ss(o["timeUnit"].toString("min"));
    c.data.height = o["height"].toBool();
    c.data.inverse = o["inverse"].toBool();
    c.data.internal = ss(o["internal"].toString());
    c.data.internalConc = o["internalConc"].toDouble(NAN);
    for (const auto& v : o["compounds"].toArray()) {
        const QJsonObject r = v.toObject();
        sing::chrom::Compound k;
        k.name = ss(r["name"].toString());
        k.time = r["time"].toDouble(NAN);
        k.window = r["window"].toDouble(NAN);
        k.slope = r["slope"].toDouble(NAN);
        k.intercept = r["intercept"].toDouble(0);
        k.seSlope = r["seSlope"].toDouble(0);
        k.seIntercept = r["seIntercept"].toDouble(0);
        k.signalUnit = ss(r["signalUnit"].toString());
        k.concUnit = ss(r["concUnit"].toString());
        k.cMin = r["min"].toDouble(NAN);
        k.cMax = r["max"].toDouble(NAN);
        k.molarMass = r["molarMass"].toDouble(NAN);
        for (const auto& s : r["standards"].toArray()) {
            const QJsonArray two = s.toArray();
            if (two.size() >= 2 && two[0].isDouble() && two[1].isDouble()) k.standards.push_back({two[0].toDouble(), two[1].toDouble(), two[2].toDouble(NAN), two[3].toDouble(NAN)});
        }
        k.throughZero = r["throughZero"].toBool();
        k.weight = static_cast<sing::chrom::Weight>(std::clamp(r["weight"].toInt(), 0, 4));
        k.noise = static_cast<sing::chrom::Noise>(std::clamp(r["noise"].toInt(), 0, 3));
        k.blankSd = r["blankSd"].toDouble(NAN);
        k.lod = r["lod"].toDouble(NAN);
        k.loq = r["loq"].toDouble(NAN);
        c.data.compounds.push_back(k);
    }
    return c;
}

QString Project::uniqueName(const QString& base) const {
    auto used = [&](const QString& n) {
        if (qs(constants_->name) == n) return true;
        for (const auto& s : sheets)
            if (qs(s->name) == n) return true;
        for (const auto& g : graphs)
            if (g->name == n) return true;
        for (const auto& a : analyses)
            if (a->name == n) return true;
        for (const auto& l : layouts)
            if (l->name == n) return true;
        for (const auto& s : presets)
            if (s->name == n) return true;
        for (const auto& s : notes)
            if (s->name == n) return true;
        for (const auto& s : scripts)
            if (s->name == n) return true;
        return false;
    };
    // the generic names numbered from 1 (Foglio1 / Sheet1), in the chosen language
    bool generic = base == "Foglio" || base == "Grafico" || base == "Layout" || base == "Nota" || base == "Script";
    QString b = generic ? tx(base.toUtf8().constData()) : base;
    if (!generic && !used(b)) return b;
    for (int k = generic ? 1 : 2;; ++k) {
        QString n = generic ? b + QString::number(k) : QString("%1 (%2)").arg(b).arg(k);
        if (!used(n)) return n;
    }
}

Worksheet* Project::addSheet(const QString& base) {
    auto ws = std::make_shared<Worksheet>();
    ws->constants = table_;
    ws->name = ss(uniqueName(base.isEmpty() ? "Foglio" : base));
    sheets.push_back(ws);
    setModified();
    emit structureChanged();
    return ws.get();
}

GraphSpec* Project::addGraph(const QString& base) {
    auto g = std::make_shared<GraphSpec>();
    g->id = sing::newObjectId();
    g->name = uniqueName(base);
    graphs.push_back(g);
    setModified();
    emit structureChanged();
    return g.get();
}

AnalysisSpec* Project::addAnalysis(const QString& kind, const QString& base) {
    auto a = std::make_shared<AnalysisSpec>();
    a->id = sing::newObjectId();
    a->kind = kind;
    a->name = uniqueName(base);
    analyses.push_back(a);
    setModified();
    emit structureChanged();
    return a.get();
}

void Project::removeAnalysis(quint64 id) {
    analyses.erase(std::remove_if(analyses.begin(), analyses.end(), [id](auto& a) { return a->id == id; }), analyses.end());
    setModified();
    emit structureChanged();
}

namespace {
template <class T>
T* findById(const std::vector<std::shared_ptr<T>>& v, quint64 id) {
    for (const auto& s : v)
        if (s->id == id) return s.get();
    return nullptr;
}
template <class T>
void eraseById(std::vector<std::shared_ptr<T>>& v, quint64 id) {
    v.erase(std::remove_if(v.begin(), v.end(), [id](const auto& s) { return s->id == id; }), v.end());
}
}  // namespace

LayoutSpec* Project::layout(quint64 id) const { return findById(layouts, id); }
PresetSpec* Project::preset(quint64 id) const { return findById(presets, id); }
NoteSpec* Project::note(quint64 id) const { return findById(notes, id); }
ScriptSpec* Project::script(quint64 id) const { return findById(scripts, id); }

LayoutSpec* Project::addLayout() {
    auto l = std::make_shared<LayoutSpec>();
    l->id = sing::newObjectId();
    l->name = uniqueName("Layout");
    layouts.push_back(l);
    setModified();
    emit structureChanged();
    return l.get();
}

PresetSpec* Project::addPreset(const QString& kind, const QString& name, const QJsonObject& data) {
    auto s = std::make_shared<PresetSpec>();
    s->id = sing::newObjectId();
    s->kind = kind;
    s->name = uniqueName(name);
    s->data = data;
    presets.push_back(s);
    setModified();
    emit structureChanged();
    return s.get();
}

NoteSpec* Project::addNote() {
    auto n = std::make_shared<NoteSpec>();
    n->id = sing::newObjectId();
    n->name = uniqueName("Nota");
    notes.push_back(n);
    setModified();
    emit structureChanged();
    return n.get();
}

ScriptSpec* Project::addScript(const QString& name, const QString& text) {
    auto s = std::make_shared<ScriptSpec>();
    s->id = sing::newObjectId();
    s->name = uniqueName(name.isEmpty() ? "Script" : name);
    s->text = text;
    s->trusted = true;
    scripts.push_back(s);
    setModified();
    emit structureChanged();
    return s.get();
}

void Project::removeScript(quint64 id) {
    eraseById(scripts, id);
    setModified();
    emit structureChanged();
}

void Project::removeLayout(quint64 id) {
    eraseById(layouts, id);
    setModified();
    emit structureChanged();
}

void Project::removePreset(quint64 id) {
    eraseById(presets, id);
    setModified();
    emit structureChanged();
}

void Project::removeNote(quint64 id) {
    eraseById(notes, id);
    setModified();
    emit structureChanged();
}

QVector<QRectF> Project::layoutPlaces(const LayoutSpec& l) const {
    return arrange(l, [this](quint64 id, int& columns) {
        const GraphSpec* g = graph(id);
        columns = !g || g->sizeMode == GraphSize::Custom ? 0 : g->sizeMode == GraphSize::DoubleColumn ? 2 : 1;
        return g ? g->pageSize() : QSizeF();
    });
}

void Project::placeAll(LayoutSpec& l) const {
    if (l.arrangement != LayoutSpec::Free) return;
    const QVector<QRectF> r = layoutPlaces(l);
    for (int k = 0; k < l.items.size(); ++k) l.items[k].rect = r[k];
}

void Project::removeSheet(quint64 id) {
    sheets.erase(std::remove_if(sheets.begin(), sheets.end(), [id](auto& s) { return s->id == id; }), sheets.end());
    undo_.erase(id);
    redo_.erase(id);
    columnsChanged();
    setModified();
    emit structureChanged();
}

void Project::removeGraph(quint64 id) {
    graphs.erase(std::remove_if(graphs.begin(), graphs.end(), [id](auto& g) { return g->id == id; }), graphs.end());
    graphHistory_.erase(id);
    for (const auto& l : layouts)
        if (l->items.removeIf([id](const LayoutItem& i) { return i.graph == id; })) emit layoutChanged(l->id);
    setModified();
    emit structureChanged();
}

bool Project::rename(quint64 id, const QString& name) {
    QString n = name.trimmed();
    if (n.isEmpty() || isConstants(id) || n == qs(constants_->name)) return false;
    for (const auto& s : sheets)
        if (qs(s->name) == n && s->id != id) return false;
    for (const auto& g : graphs)
        if (g->name == n && g->id != id) return false;
    for (const auto& a : analyses)
        if (a->name == n && a->id != id) return false;
    for (const auto& l : layouts)
        if (l->name == n && l->id != id) return false;
    for (const auto& s : presets)
        if (s->name == n && s->id != id) return false;
    for (const auto& s : notes)
        if (s->name == n && s->id != id) return false;
    for (const auto& s : scripts)
        if (s->name == n && s->id != id) return false;
    if (Worksheet* w = sheet(id)) w->name = ss(n);
    else if (GraphSpec* g = graph(id)) g->name = n;
    else if (AnalysisSpec* a = analysis(id)) a->name = n;
    else if (LayoutSpec* l = layout(id)) l->name = n;
    else if (PresetSpec* s = preset(id)) s->name = n;
    else if (NoteSpec* t = note(id)) t->name = n;
    else if (ScriptSpec* c = script(id)) c->name = n;
    else return false;
    setModified();
    emit structureChanged();
    return true;
}

void Project::beginEdit(quint64 id) {
    Worksheet* w = sheet(id);
    if (!w) return;
    auto& st = undo_[id];
    st.push_back(*w);
    if (st.size() > 50) st.erase(st.begin());
    redo_[id].clear();
}

void Project::endEdit(quint64 id) {
    Worksheet* w = sheet(id);
    if (w && isConstants(id)) {
        auto& st = undo_[id];
        if (!st.empty()) {
            const Worksheet& old = st.back();
            bool same = old.columns.size() == w->columns.size();
            for (size_t k = 0; same && k < w->columns.size(); ++k) {
                const Column &a = old.columns[k], &b = w->columns[k];
                same = a.id == b.id && a.kind == b.kind && a.role == b.role && a.name == b.name && a.longName == b.longName &&
                       a.unit == b.unit && a.formula == b.formula;
            }
            if (!same) {
                *w = Worksheet(old);
                st.pop_back();
                emit sheetChanged(id);
                emit notice(tx("Il foglio Costanti ha tre colonne fisse: nome, valore (un numero) e unità."));
                return;
            }
        }
        // "$raggio " typed as it is used: the name is raggio
        for (std::string& n : w->columns[0].text) {
            QString t = qs(n).trimmed();
            while (t.startsWith('$')) t.remove(0, 1);
            n = ss(t);
        }
        for (std::string& u : w->columns[2].text) u = ss(qs(u).trimmed());
        if (!st.empty()) {
            checkConstantNames(st.back());
            // all refused: no empty step to undo
            auto same = [&](size_t k) {
                const Column &a = st.back().columns[k], &b = w->columns[k];
                return a.text == b.text && a.cellFormulas == b.cellFormulas && a.data.size() == b.data.size() &&
                       std::equal(a.data.begin(), a.data.end(), b.data.begin(), [](double x, double y) {
                           return x == y || (std::isnan(x) && std::isnan(y) && sing::markOf(x) == sing::markOf(y));
                       }) && (a.cx.empty() && b.cx.empty());
            };
            w->columns[0].trim();
            if (same(0) && same(1) && same(2)) {
                st.pop_back();
                emit sheetChanged(id);
                return;
            }
        }
        followConstants(*table_);
        constantsChanged();
    } else if (w) {
        if (const auto& st = undo_[id]; !st.empty())
            if (const int n = sing::followColumnNames(st.back(), *w)) emit notice(tx("Formule aggiornate con i nuovi nomi: %1.").arg(n));
        for (Column& c : w->columns)
            if (c.formula.empty())
                if (const size_t lost = c.fit().lost)
                    emit notice(tx("Colonna %1: %2 valori fuori dall'intervallo di %3, celle vuote.")
                                    .arg(qs(c.name)).arg(lost).arg(qs(sing::formatName(c.type, c.bits))));
        w->recalc();
        columnsChanged();
    }
    setModified();
    emit sheetChanged(id);
}

bool Project::undo(quint64 id) {
    Worksheet* w = sheet(id);
    auto& st = undo_[id];
    if (!w || st.empty()) return false;
    redo_[id].push_back(*w);
    *w = st.back();
    st.pop_back();
    if (isConstants(id)) {
        followConstants(*table_);
        constantsChanged();
    } else {
        w->recalc();  // a constant may have changed since
        columnsChanged();
    }
    setModified();
    emit sheetChanged(id);
    return true;
}

bool Project::redo(quint64 id) {
    Worksheet* w = sheet(id);
    auto& st = redo_[id];
    if (!w || st.empty()) return false;
    undo_[id].push_back(*w);
    *w = st.back();
    st.pop_back();
    if (isConstants(id)) {
        followConstants(*table_);
        constantsChanged();
    } else {
        w->recalc();  // a constant may have changed since
        columnsChanged();
    }
    setModified();
    emit sheetChanged(id);
    return true;
}

bool Project::canUndo(quint64 id) const {
    auto it = undo_.find(id);
    return it != undo_.end() && !it->second.empty();
}
bool Project::canRedo(quint64 id) const {
    auto it = redo_.find(id);
    return it != redo_.end() && !it->second.empty();
}

void Project::notifyGraph(quint64 id) {
    setModified();
    recordGraph(id, false);
    emit graphChanged(id);
}

void Project::graphEdited(quint64 id) {
    setModified();
    recordGraph(id, true);
    emit graphDrawn(id);
}

namespace {
bool sameLook(GraphSpec a, const GraphSpec& b) {
    a.name = b.name;
    return toJson(a) == toJson(b);
}
}  // namespace

void Project::trackGraph(quint64 id, bool again) {
    const GraphSpec* g = graph(id);
    if (g && (again || !graphHistory_.count(id))) graphHistory_[id].now = *g;
}

void Project::recordGraph(quint64 id, bool byHand) {
    auto it = graphHistory_.find(id);
    const GraphSpec* g = graph(id);
    if (it == graphHistory_.end() || !g || it->second.held > 0) return;
    GraphHistory& h = it->second;
    if (sameLook(*g, h.now)) return;
    const bool same = byHand && h.merging && h.last.isValid() && h.last.elapsed() < 700;
    if (!same) {
        h.undo.push_back({h.now, {}});
        if (h.undo.size() > 100) h.undo.erase(h.undo.begin());
    }
    h.redo.clear();
    h.now = *g;
    h.merging = byHand;
    h.last.start();
}

void Project::holdGraph(quint64 id) {
    if (auto it = graphHistory_.find(id); it != graphHistory_.end()) ++it->second.held;
}

void Project::releaseGraph(quint64 id) {
    auto it = graphHistory_.find(id);
    if (it == graphHistory_.end() || it->second.held == 0) return;
    if (--it->second.held == 0) recordGraph(id, false);
}

bool Project::stepGraph(quint64 id, bool back) {
    auto it = graphHistory_.find(id);
    GraphSpec* g = graph(id);
    if (it == graphHistory_.end() || !g || it->second.held > 0) return false;
    GraphHistory& h = it->second;
    auto& from = back ? h.undo : h.redo;
    if (from.empty()) return false;
    const GraphHistory::Step step = from.back();
    from.pop_back();
    h.merging = false;
    if (!step.masks.empty()) {
        // the sheet may have changed since: then its rows are no longer those
        std::set<quint64> sheets;
        for (const auto& m : step.masks) {
            Worksheet* w = sheet(m.sheet);
            const Column* c = w ? w->byId(m.column) : nullptr;
            if (!c || c->masked != (back ? m.after : m.before)) {
                emit notice(tx("Il foglio è cambiato: i punti esclusi restano come sono. Annulla dal foglio."));
                return true;
            }
            sheets.insert(m.sheet);
        }
        (back ? h.redo : h.undo).push_back(step);
        for (quint64 s : sheets) {
            beginEdit(s);
            for (const auto& m : step.masks)
                if (m.sheet == s) sheet(s)->byId(m.column)->masked = back ? m.before : m.after;
            endEdit(s);
        }
        return true;
    }
    (back ? h.redo : h.undo).push_back({*g, {}});
    const QString name = g->name;
    *g = step.graph;
    g->name = name;
    h.now = *g;
    setModified();
    emit graphChanged(id);
    return true;
}

void Project::maskPoints(quint64 id, const QVector<PlotWidget::Pick>& points, bool on) {
    std::map<std::pair<quint64, quint64>, std::set<size_t>> now;  // by sheet and column
    auto put = [&](quint64 sheetId, quint64 column, size_t row) {
        Worksheet* w = sheet(sheetId);
        const Column* c = w && column ? w->byId(column) : nullptr;
        if (!c) return;
        auto& m = now.try_emplace({sheetId, column}, c->masked).first->second;
        if (on) m.insert(row);
        else m.erase(row);
    };
    for (const auto& p : points) {
        put(p.sheet, p.yCol, static_cast<size_t>(p.row));
        if (!on) put(p.sheet, p.xCol, static_cast<size_t>(p.row));  // left out from its X, in the sheet
    }
    GraphHistory::Step step;
    std::set<quint64> sheets;
    for (const auto& [where, m] : now) {
        const Column* c = sheet(where.first)->byId(where.second);
        if (c->masked == m) continue;
        step.masks.push_back({where.first, where.second, c->masked, m});
        sheets.insert(where.first);
    }
    if (step.masks.empty()) return;
    for (quint64 s : sheets) {
        beginEdit(s);
        for (const auto& m : step.masks)
            if (m.sheet == s) sheet(s)->byId(m.column)->masked = m.after;
        endEdit(s);
    }
    if (auto it = graphHistory_.find(id); it != graphHistory_.end()) {
        GraphHistory& h = it->second;
        h.undo.push_back(std::move(step));
        if (h.undo.size() > 100) h.undo.erase(h.undo.begin());
        h.redo.clear();
        h.merging = false;
    }
}

bool Project::undoGraph(quint64 id) { return stepGraph(id, true); }
bool Project::redoGraph(quint64 id) { return stepGraph(id, false); }

void Project::notifyLayout(quint64 id) {
    setModified();
    emit layoutChanged(id);
}

void Project::setModified(bool m) {
    ++revision_;
    if (modified_ == m) return;
    modified_ = m;
    emit modifiedChanged(m);
}

QStringList Project::mixedUnits(const GraphSpec& g) const {
    QStringList out;
    struct Seen {
        sing::UnitParse parsed;
        QString shown;  // empty: no unit
    };
    for (int li = 0; li < g.layers.size(); ++li) {
        const LayerSpec& L = g.layers[li];
        for (int axis = 0; axis < 3; ++axis) {  // X, Y, right Y
            QVector<Seen> seen;
            for (const SeriesSpec& s : L.series) {
                const Worksheet* w = s.sheet ? sheet(s.sheet) : nullptr;
                const bool table = !s.zCols.isEmpty();  // its Y are not in a column
                if (L.space.on && axis > 0) {  // Y and Z have a column each
                    const Column* c = !w ? nullptr : axis == 1 ? (table ? nullptr : w->byId(s.yCol)) : w->byId(table ? s.zCols.first() : s.zCol);
                    if (!c || c->kind != ColumnKind::Number) continue;
                }
                const Column* y = L.space.on && w ? w->byId(axis == 1 ? s.yCol : table ? s.zCols.first() : s.zCol) : w && !(table && axis > 0) ? w->byId(table ? s.zCols.first() : s.yCol) : nullptr;
                if (!y || y->kind != ColumnKind::Number || (axis > 0 && !L.space.on && s.y2 != (axis == 2))) continue;
                const Column* c = axis > 0 ? y : s.xCol ? w->byId(s.xCol) : nullptr;
                if (c && c->kind != ColumnKind::Number) c = nullptr;  // drawn against the row
                Seen now;
                now.parsed = c ? c->parsedUnit() : sing::parseUnit("");
                now.shown = !c ? QString() : now.parsed.ok ? qs(now.parsed.unit.pretty()) : qs(c->unit);
                bool known = false;
                for (const Seen& o : seen) {
                    if (o.parsed.ok != now.parsed.ok) continue;
                    if (!now.parsed.ok) known = known || o.shown == now.shown;
                    else {
                        // mAh/g and Ah/kg are the same numbers
                        const sing::Unit &a = o.parsed.unit, &b = now.parsed.unit;
                        known = known || (a.dim == b.dim && a.isPlain() == b.isPlain() && std::fabs(a.factor - b.factor) <= 1e-9 * std::fabs(a.factor) && a.offset == b.offset);
                    }
                }
                if (!known) seen.append(now);
            }
            if (seen.size() < 2) continue;
            bool quantities = false, missing = false;
            QStringList units;
            for (const Seen& u : seen) {
                const bool none = u.parsed.ok && u.parsed.unit.isPlain();
                missing = missing || none;
                units << (none ? tx("nessuna") : u.shown);
                for (const Seen& o : seen)
                    if (u.parsed.ok && o.parsed.ok && !none && !o.parsed.unit.isPlain() && u.parsed.unit.dim != o.parsed.unit.dim) quantities = true;
            }
            QString where = axis == 0 ? tx("Asse X") : axis == 1 ? tx("Asse Y") : L.space.on ? tx("Asse Z") : tx("Asse Y destro");
            if (g.layers.size() > 1) where = QString(tx("Strato %1, ")).arg(li + 1) + where;
            const QString what = quantities ? tx("grandezze diverse") : missing ? tx("unità mancante in una serie") : tx("unità diverse");
            out << where + ": " + what + " (" + units.join(", ") + ")";
        }
    }
    return out;
}

bool Project::seriesData(const SeriesSpec& s, PlotWidget::Data& d) const {
    Worksheet* w = sheet(s.sheet);
    if (!w) return false;
    // the unit as the label of the axis has it, in the brackets at its end
    auto unitOf = [](const Column& c, const QString& label) {
        const QString name = qs(c.displayName());
        return label.size() > name.size() + 3 ? label.mid(name.size() + 2).chopped(1) : QString();
    };
    if (!s.zCols.isEmpty()) {
        // a table: a point for each of its cells
        const Column* xc = s.xCol ? w->byId(s.xCol) : nullptr;
        if (xc && xc->kind != ColumnKind::Number) xc = nullptr;
        d.xLabel = xc ? qs(xc->axisLabel()) : tx("Riga");
        if (xc) d.xUnit = unitOf(*xc, d.xLabel);
        for (int k = 0; k < s.zCols.size() && k < s.zAt.size(); ++k) {
            const Column* c = w->byId(s.zCols[k]);
            if (!c || c->kind != ColumnKind::Number || !std::isfinite(s.zAt[k])) continue;
            if (d.zUnit.isEmpty()) {  // of the name of a column there is no use: it is one Y
                QString label = qs(c->axisLabel());
                d.zUnit = unitOf(*c, label);
            }
            const int n = static_cast<int>(xc ? std::min(c->data.size(), xc->data.size()) : c->data.size());
            for (int i = std::max(0, s.firstRow - 1); i < (s.lastRow > 0 ? std::min(n, s.lastRow) : n); ++i) {
                const size_t row = static_cast<size_t>(i);
                const bool out = c->isOut(row) || (xc && xc->isMasked(row));
                d.x << (xc ? xc->data[row] : i + 1);
                d.y << s.zAt[k];
                d.z << (out ? std::nan("") : c->data[row]);
            }
        }
        return !d.x.isEmpty();
    }
    const Column* yc = w->byId(s.yCol);
    if (!yc || yc->kind != ColumnKind::Number) return false;
    d.y = QVector<double>(yc->data.begin(), yc->data.end());
    d.yLabel = qs(yc->axisLabel());
    d.yUnit = unitOf(*yc, d.yLabel);
    d.name = qs(yc->comment).simplified();  // in the legend
    if (d.name.isEmpty()) d.name = qs(yc->displayName());
    const Column* xc = s.xCol ? w->byId(s.xCol) : nullptr;
    if (xc && xc->kind == ColumnKind::Number) {
        d.x = QVector<double>(xc->data.begin(), xc->data.end());
        d.xLabel = qs(xc->axisLabel());
        d.xUnit = unitOf(*xc, d.xLabel);
    } else {
        d.x.resize(d.y.size());
        for (int i = 0; i < d.y.size(); ++i) d.x[i] = i + 1;
        d.xLabel = tx("Riga");
    }
    if (const Column* ec = s.errCol ? w->byId(s.errCol) : nullptr)
        d.err = QVector<double>(ec->data.begin(), ec->data.end());
    if (const Column* ec = s.errXCol ? w->byId(s.errXCol) : nullptr) d.errX = QVector<double>(ec->data.begin(), ec->data.end());
    if (const Column* zc = s.zCol ? w->byId(s.zCol) : nullptr; zc && zc->kind == ColumnKind::Number) {
        d.z = QVector<double>(zc->data.begin(), zc->data.end());
        d.zLabel = qs(zc->axisLabel());
        d.zUnit = unitOf(*zc, d.zLabel);
    }
    d.masked = yc->masked;
    d.filtered = yc->filtered;
    if (xc && xc->kind == ColumnKind::Number) d.masked.insert(xc->masked.begin(), xc->masked.end());
    int n = std::min(d.x.size(), d.y.size());
    d.x.resize(n);
    d.y.resize(n);
    return true;
}

// ================================================================== files

namespace {

QJsonArray numbers(const std::vector<double>& v) {
    QJsonArray a;
    for (double x : v) a.append(std::isfinite(x) ? QJsonValue(x) : QJsonValue());
    return a;
}

QJsonObject sheetJson(const Worksheet& w) {
    QJsonArray cols;
    for (const Column& c : w.columns) {
        QJsonObject o{{"id", QString::number(c.id)},
                      {"name", qs(c.name)},
                      {"longName", qs(c.longName)},
                      {"unit", qs(c.unit)},
                      {"comment", qs(c.comment)},
                      {"formula", qs(c.formula)},
                      {"role", static_cast<int>(c.role)},
                      {"kind", static_cast<int>(c.kind)},
                      {"unitAuto", c.unitAuto}};
        if (c.filter) {
            QJsonArray n, t;
            for (double v : c.filter->numbers) n.append(v);
            for (const auto& s : c.filter->texts) t.append(qs(s));
            o["filter"] = QJsonObject{{"op", static_cast<int>(c.filter->op)}, {"a", c.filter->a}, {"b", c.filter->b}, {"numbers", n}, {"texts", t}};
        }
        if (c.kind == ColumnKind::Text) {
            QJsonArray t;
            for (const auto& s : c.text) t.append(qs(s));
            o["text"] = t;
        } else {
            o["data"] = numbers(c.data);
            if (std::any_of(c.cellFormulas.begin(), c.cellFormulas.end(), [](const auto& f) { return !f.empty(); })) {
                QJsonArray f;
                for (const auto& s : c.cellFormulas) f.append(qs(s));
                o["cellFormulas"] = f;
            }
            if (c.reference) {
                const sing::ReferenceState& r = *c.reference;
                auto electrode = [](const sing::Electrode& e) { return QJsonObject{{"id", qs(e.id)}, {"name", qs(e.name)}, {"e0", e.e0}}; };
                std::vector<double> hi, lo;
                for (const sing::Quad& q : r.original) hi.push_back(q.hi), lo.push_back(std::isfinite(q.hi) ? q.lo : 0.0);
                QJsonObject ref{{"measured", electrode(r.measured)}, {"shown", electrode(r.shown)}, {"pH", r.pH}, {"kelvin", r.kelvin}, {"original", numbers(hi)}};
                if (std::any_of(lo.begin(), lo.end(), [](double x) { return x != 0; })) ref["originalLo"] = numbers(lo);
                o["reference"] = ref;
            }
            o["integer"] = c.type == sing::NumberType::Integer;
            o["bits"] = c.bits;
            if (!c.masked.empty()) {
                QJsonArray m;
                for (size_t r : c.masked) m.append(static_cast<qint64>(r));
                o["masked"] = m;
            }
            if (c.wide()) o["lo"] = numbers(c.lo);
            QJsonObject special;  // JSON has no NaN: what is not a number is written apart
            for (size_t r = 0; r < c.data.size(); ++r) {
                const double v = c.data[r];
                const sing::Mark m = sing::markOf(v);
                if (std::isinf(v)) special[QString::number(r)] = v > 0 ? "inf" : "-inf";
                else if (m == sing::Mark::NotANumber) special[QString::number(r)] = "nan";
                else if (m == sing::Mark::DivZero) special[QString::number(r)] = "div0";
                else if (m == sing::Mark::Complex && r < c.cx.size())
                    special[QString::number(r)] = QJsonArray{c.cx[r].re.hi, c.cx[r].re.lo, c.cx[r].im.hi, c.cx[r].im.lo};
            }
            if (!special.isEmpty()) o["special"] = special;
        }
        cols.append(o);
    }
    return {{"id", QString::number(w.id)}, {"name", qs(w.name)}, {"columns", cols}};
}

Worksheet sheetFrom(const QJsonObject& o) {
    Worksheet w;
    w.id = o["id"].toString().toULongLong();
    sing::reserveObjectId(w.id);
    w.name = ss(o["name"].toString());
    for (const auto& cv : o["columns"].toArray()) {
        QJsonObject co = cv.toObject();
        Column c;
        c.id = co["id"].toString().toULongLong();
        sing::reserveObjectId(c.id);
        c.name = ss(co["name"].toString());
        c.longName = ss(co["longName"].toString());
        c.unit = ss(co["unit"].toString());
        c.comment = ss(co["comment"].toString());
        c.formula = ss(co["formula"].toString());
        c.role = static_cast<ColumnRole>(co["role"].toInt(2));
        c.kind = static_cast<ColumnKind>(co["kind"].toInt(0));
        c.unitAuto = co["unitAuto"].toBool(true);
        if (c.kind == ColumnKind::Text) {
            for (const auto& t : co["text"].toArray()) c.text.push_back(ss(t.toString()));
        } else {
            for (const auto& x : co["data"].toArray()) c.data.push_back(x.isNull() ? std::nan("") : x.toDouble());
            if (co["integer"].toBool()) c.type = sing::NumberType::Integer;
            if (const int b = co["bits"].toInt(64); b == 16 || b == 32 || b == 128) c.bits = b;
            if (c.wide())
                for (const auto& x : co["lo"].toArray()) c.lo.push_back(x.toDouble());
            for (const auto& f : co["cellFormulas"].toArray()) c.cellFormulas.push_back(ss(f.toString()));
            const QJsonObject special = co["special"].toObject();
            for (auto it = special.begin(); it != special.end(); ++it) {
                const size_t r = it.key().toULongLong();
                if (r >= c.data.size()) continue;
                const QString s = it.value().toString();
                if (it.value().isArray()) {
                    const QJsonArray z = it.value().toArray();
                    c.data[r] = sing::marked(sing::Mark::Complex);
                    c.cx.resize(c.data.size());
                    c.cx[r] = {sing::Quad(z[0].toDouble(), z[1].toDouble()), sing::Quad(z[2].toDouble(), z[3].toDouble())};
                } else if (s == "inf" || s == "-inf") c.data[r] = s == "inf" ? HUGE_VAL : -HUGE_VAL;
                else c.data[r] = sing::marked(s == "div0" ? sing::Mark::DivZero : sing::Mark::NotANumber);
            }
        }
        if (const QJsonObject ref = co["reference"].toObject(); !ref.isEmpty() && c.isPotential()) {
            auto electrode = [](const QJsonObject& e) {
                return sing::Electrode{ss(e["id"].toString()), ss(e["name"].toString()), e["e0"].toDouble()};
            };
            sing::ReferenceState r;
            r.measured = electrode(ref["measured"].toObject());
            r.shown = electrode(ref["shown"].toObject());
            r.pH = ref["pH"].toDouble();
            r.kelvin = ref["kelvin"].toDouble(298.15);
            r.factor = c.parsedUnit().unit.factor;
            const QJsonArray hi = ref["original"].toArray(), lo = ref["originalLo"].toArray();
            for (int i = 0; i < hi.size(); ++i)
                r.original.push_back(hi[i].isNull() ? sing::Quad(std::nan("")) : sing::Quad(hi[i].toDouble(), i < lo.size() ? lo[i].toDouble() : 0.0));
            c.reference = std::move(r);
        }
        if (const QJsonObject f = co["filter"].toObject(); !f.isEmpty() && f["op"].toInt(-1) >= 0 && f["op"].toInt() <= sing::Filter::StartsWith) {
            sing::Filter& x = c.filter.emplace();
            x.op = static_cast<sing::Filter::Op>(f["op"].toInt());
            x.a = f["a"].toDouble();
            x.b = f["b"].toDouble();
            for (const auto& v : f["numbers"].toArray()) x.numbers.push_back(v.toDouble());
            for (const auto& v : f["texts"].toArray()) x.texts.push_back(ss(v.toString()));
        }
        for (const auto& m : co["masked"].toArray()) c.masked.insert(static_cast<size_t>(m.toInteger()));
        w.columns.push_back(std::move(c));
    }
    return w;
}

}  // namespace

bool Project::save(const QString& path, QString* err) {
    if (!writeTo(path, err)) return false;
    filePath = path;
    setModified(false);
    return true;
}

bool Project::writeTo(const QString& path, QString* err) const {
    emit aboutToWrite();
    QJsonArray sh, gr, an;
    for (const auto& s : sheets) sh.append(sheetJson(*s));
    for (const auto& g : graphs) gr.append(toJson(*g));
    for (const auto& a : analyses)
        an.append(QJsonObject{{"id", QString::number(a->id)}, {"kind", a->kind}, {"name", a->name}, {"state", a->state}});
    QJsonArray cal;
    for (const auto& c : calibrations) cal.append(toJson(c));
    QJsonArray la, pr, no;
    for (const auto& l : layouts) la.append(toJson(*l));
    for (const auto& s : presets) pr.append(QJsonObject{{"id", QString::number(s->id)}, {"kind", s->kind}, {"name", s->name}, {"data", s->data}});
    for (const auto& n : notes) no.append(QJsonObject{{"id", QString::number(n->id)}, {"name", n->name}, {"text", n->text}});
    QJsonObject root{{"layouts", la}, {"presets", pr}, {"notes", no}, {"constants", sheetJson(*constants_)}, {"format", "singularity"}, {"version", 1}, {"sheets", sh}, {"graphs", gr}, {"analyses", an}, {"calibrations", cal}};
    QJsonArray sc;
    for (const auto& s : scripts) sc.append(QJsonObject{{"id", QString::number(s->id)}, {"name", s->name}, {"text", s->text}});
    if (!sc.isEmpty()) root["scripts"] = sc;
    if (!reportChoices.isEmpty()) root["report"] = reportChoices;
    // the file of before stays whole until the new one is complete
    QSaveFile f(path);
    f.setDirectWriteFallback(true);  // folders where no other file can be made
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (err) *err = tx("Impossibile scrivere ") + path;
        return false;
    }
    return true;
}

bool Project::load(const QString& path, QString* err) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = tx("Impossibile aprire ") + path;
        return false;
    }
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (doc.isNull() || doc.object()["format"].toString() != "singularity") {
        if (err) *err = tx("Il file non è un progetto Singularity (") + pe.errorString() + ")";
        return false;
    }
    clear();
    QJsonObject root = doc.object();
    if (Worksheet k = sheetFrom(root["constants"].toObject());
        k.columns.size() == 3 && k.columns[0].kind == ColumnKind::Text && k.columns[1].kind == ColumnKind::Number &&
        k.columns[2].kind == ColumnKind::Text) {
        k.name = constants_->name;  // in the language of now
        *constants_ = k;
    }
    for (const auto& sv : root["sheets"].toArray()) {
        auto w = std::make_shared<Worksheet>(sheetFrom(sv.toObject()));
        w->constants = table_;
        sheets.push_back(w);
    }
    *table_ = sing::readConstants(*constants_, columnNames());
    for (const auto& s : sheets) s->recalc();
    for (const auto& gv : root["graphs"].toArray()) {
        auto g = std::make_shared<GraphSpec>(graphFromJson(gv.toObject()));
        sing::reserveObjectId(g->id);
        graphs.push_back(g);
    }
    for (const auto& cv : root["calibrations"].toArray()) {
        calibrations.push_back(calibrationFromJson(cv.toObject()));
        sing::reserveObjectId(calibrations.back().id);
    }
    for (const auto& av : root["analyses"].toArray()) {
        QJsonObject o = av.toObject();
        auto a = std::make_shared<AnalysisSpec>();
        a->id = o["id"].toString().toULongLong();
        a->kind = o["kind"].toString();
        a->name = o["name"].toString();
        a->state = o["state"].toObject();
        sing::reserveObjectId(a->id);
        analyses.push_back(a);
    }
    for (const auto& v : root["layouts"].toArray()) {
        auto l = std::make_shared<LayoutSpec>(layoutFromJson(v.toObject()));
        l->items.removeIf([this](const LayoutItem& i) { return !graph(i.graph); });
        sing::reserveObjectId(l->id);
        layouts.push_back(l);
    }
    reportChoices = root["report"].toObject();
    for (const auto& v : root["presets"].toArray()) {
        const QJsonObject o = v.toObject();
        auto s = std::make_shared<PresetSpec>();
        s->id = o["id"].toString().toULongLong();
        s->kind = o["kind"].toString();
        s->name = o["name"].toString();
        s->data = o["data"].toObject();
        sing::reserveObjectId(s->id);
        presets.push_back(s);
    }
    for (const auto& v : root["notes"].toArray()) {
        const QJsonObject o = v.toObject();
        auto n = std::make_shared<NoteSpec>();
        n->id = o["id"].toString().toULongLong();
        n->name = o["name"].toString();
        n->text = o["text"].toString();
        sing::reserveObjectId(n->id);
        notes.push_back(n);
    }
    for (const auto& v : root["scripts"].toArray()) {
        const QJsonObject o = v.toObject();
        auto s = std::make_shared<ScriptSpec>();
        s->id = o["id"].toString().toULongLong();
        s->name = o["name"].toString();
        s->text = o["text"].toString();
        sing::reserveObjectId(s->id);
        scripts.push_back(s);
    }
    filePath = path;
    setModified(false);
    emit structureChanged();
    emit calibrationsChanged();
    return true;
}

void Project::clear() {
    sheets.clear();
    graphs.clear();
    analyses.clear();
    calibrations.clear();
    layouts.clear();
    presets.clear();
    notes.clear();
    scripts.clear();
    reportChoices = {};
    newConstants();
    undo_.clear();
    redo_.clear();
    graphHistory_.clear();
    filePath.clear();
    setModified(false);
    emit structureChanged();
}
