#include "app/LayoutSpec.h"

#include <QJsonArray>
#include <algorithm>
#include <numeric>

#include "app/GraphSpec.h"
#include "app/Lang.h"

QStringList layoutIndexNames() { return {tx("Nessuno"), "A, B, C", "a, b, c", "1, 2, 3", "A), B), C)", "a), b), c)", "1), 2), 3)"}; }

QString layoutIndexText(int style, int item) {
    if (style <= 0 || style > 6 || item < 0) return {};
    const int kind = (style - 1) % 3;
    QString t;
    if (kind == 2) t = QString::number(item + 1);
    else
        for (int k = item + 1; k > 0; k = (k - 1) / 26) t.prepend(QChar((kind == 0 ? 'A' : 'a') + (k - 1) % 26));
    return style > 3 ? t + ")" : t;
}

double layoutIndexHeight(const LayoutSpec& l) { return l.index > 0 ? l.indexPt * 96 / 72 * 1.35 : 0; }

// One or two columns: rows from the top, each as high as its highest graph.
static QVector<QRectF> inColumns(const LayoutSpec& l, const QVector<int>& which, bool two, double top, const GraphSizes& sizes) {
    const double column = presetSize(GraphSize::SingleColumn).width(), both = 2 * column + l.gap();
    const double strip = layoutIndexHeight(l);
    QVector<QRectF> out;
    QVector<int> spans;
    double page = 0;
    for (int k : which) {
        int own = 0;
        const QSizeF s = sizes(l.items[k].graph, own);
        const int span = l.items[k].span ? l.items[k].span : own ? own : 1;
        // a size of its own is kept in its shape, as wide as the column
        const double w = span == 2 ? both : column;
        out.append(QRectF(0, 0, w, s.width() > 0 ? w * s.height() / s.width() : w * 0.75));
        spans.append(span);
        page = std::max(page, w);
    }
    if (two) page = both;
    double y = top, row = 0;
    bool left = true;  // the next goes on the left
    for (int k = 0; k < out.size(); ++k) {
        if (!two || spans[k] == 2 || left) {
            if (row > 0) y += row + strip + l.gap();
            row = 0;
            left = true;
        }
        const double x = !two ? (page - out[k].width()) / 2 : left ? 0 : both - column;
        out[k].moveTopLeft({x, y + strip});
        row = std::max(row, out[k].height());
        left = !two || spans[k] == 2 || !left;
    }
    return out;
}

QVector<QRectF> arrange(const LayoutSpec& l, const GraphSizes& sizes) {
    QVector<int> which;
    if (l.arrangement != LayoutSpec::Free) {
        for (int k = 0; k < l.items.size(); ++k) which.append(k);
        return inColumns(l, which, l.arrangement == LayoutSpec::DoubleColumn, 0, sizes);
    }
    QVector<QRectF> out;
    double left = 0, bottom = 0;
    bool any = false;
    for (int k = 0; k < l.items.size(); ++k) {
        const QRectF r = l.items[k].rect;
        out.append(r);
        if (r.isEmpty()) which.append(k);
        else {
            left = any ? std::min(left, r.left()) : r.left();
            bottom = any ? std::max(bottom, r.bottom()) : r.bottom();
            any = true;
        }
    }
    const QVector<QRectF> rest = inColumns(l, which, true, any ? bottom + l.gap() : 0, sizes);
    for (int k = 0; k < which.size(); ++k) out[which[k]] = rest[k].translated(left, 0);
    return out;
}

void setLayoutGap(LayoutSpec& l, double mm) {
    const double by = (mm - l.gapMm) * 96 / 25.4;
    l.gapMm = mm;
    if (l.arrangement != LayoutSpec::Free) return;
    QVector<QRectF> was;
    for (const LayoutItem& i : l.items) was.append(i.rect);
    // each moves as many times as there are graphs in a row before it
    auto spread = [&](bool across) {
        auto from = [&](int k) { return across ? was[k].left() : was[k].top(); };
        auto to = [&](int k) { return across ? was[k].right() : was[k].bottom(); };
        auto beside = [&](int a, int b) {
            return across ? was[a].top() < was[b].bottom() && was[b].top() < was[a].bottom() : was[a].left() < was[b].right() && was[b].left() < was[a].right();
        };
        QVector<int> order(was.size()), before(was.size(), 0);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return from(a) < from(b); });
        for (int k : order)
            for (int j : order)
                if (j != k && to(j) <= from(k) + 1 && beside(j, k)) before[k] = std::max(before[k], before[j] + 1);
        for (int k : order) l.items[k].rect.translate(across ? before[k] * by : 0, across ? 0 : before[k] * by);
    };
    spread(true);
    spread(false);
}

static QJsonObject itemJson(const LayoutItem& i) {
    return {{"graph", QString::number(i.graph)}, {"span", i.span}, {"clear", i.clear}, {"rect", QJsonArray{i.rect.x(), i.rect.y(), i.rect.width(), i.rect.height()}}};
}

QJsonObject toJson(const LayoutSpec& l) {
    QJsonArray items;
    for (const LayoutItem& i : l.items) items.append(itemJson(i));
    return {{"id", QString::number(l.id)}, {"name", l.name}, {"arrangement", static_cast<int>(l.arrangement)},
            {"index", l.index}, {"indexPt", l.indexPt}, {"indexBold", l.indexBold}, {"gap", l.gapMm}, {"items", items}};
}

LayoutSpec layoutFromJson(const QJsonObject& o) {
    LayoutSpec l;
    l.id = o["id"].toString().toULongLong();
    l.name = o["name"].toString();
    l.arrangement = static_cast<LayoutSpec::Arrangement>(std::clamp(o["arrangement"].toInt(1), 0, 2));
    l.index = std::clamp(o["index"].toInt(1), 0, 6);
    l.indexPt = std::clamp(o["indexPt"].toDouble(12), 4.0, 72.0);
    l.indexBold = o["indexBold"].toBool(true);
    l.gapMm = std::clamp(o["gap"].toDouble(5), 0.0, 50.0);
    for (const auto& v : o["items"].toArray()) {
        const QJsonObject i = v.toObject();
        LayoutItem item;
        item.graph = i["graph"].toString().toULongLong();
        item.span = std::clamp(i["span"].toInt(), 0, 2);
        item.clear = i["clear"].toBool();
        const QJsonArray r = i["rect"].toArray();
        if (r.size() == 4) item.rect = QRectF(r[0].toDouble(), r[1].toDouble(), r[2].toDouble(), r[3].toDouble());
        if (item.rect.width() < 1 || item.rect.height() < 1) item.rect = QRectF();
        l.items.append(item);
    }
    return l;
}

QJsonObject layoutPreset(const LayoutSpec& l) {
    LayoutSpec p = l;
    for (LayoutItem& i : p.items) i.graph = 0;
    QJsonObject o = toJson(p);
    o.remove("id");
    o.remove("name");
    return o;
}

void applyLayoutPreset(LayoutSpec& l, const QJsonObject& preset) {
    const LayoutSpec p = layoutFromJson(preset);
    l.arrangement = p.arrangement;
    l.index = p.index;
    l.indexPt = p.indexPt;
    l.indexBold = p.indexBold;
    l.gapMm = p.gapMm;
    for (int k = 0; k < l.items.size(); ++k) {
        l.items[k].span = k < p.items.size() ? p.items[k].span : 0;
        l.items[k].clear = k < p.items.size() && p.items[k].clear;
        l.items[k].rect = k < p.items.size() ? p.items[k].rect : QRectF();
    }
}
