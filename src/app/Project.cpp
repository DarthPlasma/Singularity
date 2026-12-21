#include "app/Lang.h"
#include "app/Project.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string ss(const QString& s) { return s.toStdString(); }

Worksheet* Project::sheet(quint64 id) const {
    for (const auto& s : sheets)
        if (s->id == id) return s.get();
    return nullptr;
}

GraphSpec* Project::graph(quint64 id) const {
    for (const auto& g : graphs)
        if (g->id == id) return g.get();
    return nullptr;
}

QString Project::uniqueName(const QString& base) const {
    auto used = [&](const QString& n) {
        for (const auto& s : sheets)
            if (qs(s->name) == n) return true;
        for (const auto& g : graphs)
            if (g->name == n) return true;
        return false;
    };
    // the generic names numbered from 1 (Foglio1 / Sheet1), in the chosen language
    bool generic = base == "Foglio" || base == "Grafico";
    QString b = generic ? tx(base.toUtf8().constData()) : base;
    if (!generic && !used(b)) return b;
    for (int k = generic ? 1 : 2;; ++k) {
        QString n = generic ? b + QString::number(k) : QString("%1 (%2)").arg(b).arg(k);
        if (!used(n)) return n;
    }
}

Worksheet* Project::addSheet(const QString& base) {
    auto ws = std::make_shared<Worksheet>();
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

void Project::removeSheet(quint64 id) {
    sheets.erase(std::remove_if(sheets.begin(), sheets.end(), [id](auto& s) { return s->id == id; }), sheets.end());
    undo_.erase(id);
    redo_.erase(id);
    setModified();
    emit structureChanged();
}

void Project::removeGraph(quint64 id) {
    graphs.erase(std::remove_if(graphs.begin(), graphs.end(), [id](auto& g) { return g->id == id; }), graphs.end());
    setModified();
    emit structureChanged();
}

bool Project::rename(quint64 id, const QString& name) {
    QString n = name.trimmed();
    if (n.isEmpty()) return false;
    for (const auto& s : sheets)
        if (qs(s->name) == n && s->id != id) return false;
    for (const auto& g : graphs)
        if (g->name == n && g->id != id) return false;
    if (Worksheet* w = sheet(id)) w->name = ss(n);
    else if (GraphSpec* g = graph(id)) g->name = n;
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
    if (Worksheet* w = sheet(id)) w->recalc();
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
    emit graphChanged(id);
}

void Project::setModified(bool m) {
    if (modified_ == m) return;
    modified_ = m;
    emit modifiedChanged(m);
}

bool Project::seriesData(const SeriesSpec& s, PlotWidget::Data& d) const {
    Worksheet* w = sheet(s.sheet);
    if (!w) return false;
    const Column* yc = w->byId(s.yCol);
    if (!yc || yc->kind != ColumnKind::Number) return false;
    d.y = QVector<double>(yc->data.begin(), yc->data.end());
    d.yLabel = qs(yc->axisLabel());
    d.name = qs(yc->displayName());
    const Column* xc = s.xCol ? w->byId(s.xCol) : nullptr;
    if (xc && xc->kind == ColumnKind::Number) {
        d.x = QVector<double>(xc->data.begin(), xc->data.end());
        d.xLabel = qs(xc->axisLabel());
    } else {
        d.x.resize(d.y.size());
        for (int i = 0; i < d.y.size(); ++i) d.x[i] = i + 1;
        d.xLabel = tx("Riga");
    }
    if (const Column* ec = s.errCol ? w->byId(s.errCol) : nullptr)
        d.err = QVector<double>(ec->data.begin(), ec->data.end());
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
        if (c.kind == ColumnKind::Text) {
            QJsonArray t;
            for (const auto& s : c.text) t.append(qs(s));
            o["text"] = t;
        } else {
            o["data"] = numbers(c.data);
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
        }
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
    QJsonArray sh, gr;
    for (const auto& s : sheets) sh.append(sheetJson(*s));
    for (const auto& g : graphs) gr.append(toJson(*g));
    QJsonObject root{{"format", "singularity"}, {"version", 1}, {"sheets", sh}, {"graphs", gr}};
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (err) *err = tx("Impossibile scrivere ") + path;
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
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
    for (const auto& sv : root["sheets"].toArray()) {
        auto w = std::make_shared<Worksheet>(sheetFrom(sv.toObject()));
        w->recalc();
        sheets.push_back(w);
    }
    for (const auto& gv : root["graphs"].toArray()) {
        auto g = std::make_shared<GraphSpec>(graphFromJson(gv.toObject()));
        sing::reserveObjectId(g->id);
        graphs.push_back(g);
    }
    filePath = path;
    setModified(false);
    emit structureChanged();
    return true;
}

void Project::clear() {
    sheets.clear();
    graphs.clear();
    undo_.clear();
    redo_.clear();
    filePath.clear();
    setModified(false);
    emit structureChanged();
}
