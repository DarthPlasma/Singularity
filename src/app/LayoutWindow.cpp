#include "app/LayoutWindow.h"
#include "app/Theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/Dialogs.h"
#include "app/Lang.h"
#include "app/PlotDialogs.h"
#include "app/Presets.h"
#include "app/Settings.h"

// =================================================================== view

LayoutView::LayoutView(Project* p, quint64 id, QWidget* parent) : QWidget(parent), project_(p), id_(id) {
    painter_ = new PlotWidget(this);
    painter_->hide();
    painter_->setProvider([p](const SeriesSpec& s, PlotWidget::Data& d) { return p->seriesData(s, d); });
    setMouseTracking(true);
    setMinimumSize(200, 160);
    connect(p, &Project::sheetChanged, this, &LayoutView::refresh);
    connect(p, &Project::graphChanged, this, &LayoutView::refresh);
    connect(p, &Project::graphDrawn, this, &LayoutView::refresh);
    connect(p, &Project::layoutChanged, this, &LayoutView::refresh);
    connect(prefs::notifier(), &prefs::Notifier::changed, this, &LayoutView::refresh);
}

QString LayoutView::pictureName() const {
    const LayoutSpec* l = project_->layout(id_);
    return l ? l->name : QString();
}

void LayoutView::refresh() {
    cache_.clear();
    update();
}

QVector<QRectF> LayoutView::places() const {
    const LayoutSpec* l = project_->layout(id_);
    return l ? project_->layoutPlaces(*l) : QVector<QRectF>{};
}

QRectF LayoutView::page() const {
    const LayoutSpec* l = project_->layout(id_);
    QRectF all;
    if (l)
        for (const QRectF& r : places()) all |= r.adjusted(0, -layoutIndexHeight(*l), 0, 0);
    return all.isEmpty() ? QRectF(QPointF(0, 0), presetSize(GraphSize::DoubleColumn)) : all;
}

void LayoutView::view(QRectF& pg, double& zoom, QPointF& origin) const {
    pg = drag_ >= 0 ? dragPage_ : page();
    zoom = drag_ >= 0 ? dragZoom_ : std::min({(width() - 28) / pg.width(), (height() - 28) / pg.height(), 2.0});
    zoom = std::max(zoom, 0.05);
    origin = {std::round((width() - pg.width() * zoom) / 2), std::round((height() - pg.height() * zoom) / 2)};
}

QRectF LayoutView::onScreen(int item) const {
    QRectF pg;
    double z;
    QPointF o;
    view(pg, z, o);
    const auto r = places();
    if (item < 0 || item >= r.size()) return {};
    return {o + (r[item].topLeft() - pg.topLeft()) * z, r[item].size() * z};
}

int LayoutView::itemAt(QPointF px) const {
    for (int k = static_cast<int>(places().size()) - 1; k >= 0; --k)
        if (onScreen(k).contains(px)) return k;
    return -1;
}

bool LayoutView::onCorner(int item, QPointF px) const {
    const QRectF r = onScreen(item);
    return QRectF(r.right() - 14, r.bottom() - 14, 14, 14).contains(px);
}

void LayoutView::drawIndex(QPainter& p, const LayoutSpec& l, int item, const QRectF& r) const {
    const QString t = layoutIndexText(l.index, item);
    if (t.isEmpty()) return;
    QFont f = QApplication::font();
    // the same letters as the numbers of the graph
    if (const GraphSpec* g = project_->graph(l.items[item].graph); g && !g->layers.isEmpty() && !g->layers[0].x.numbers.family.isEmpty())
        f.setFamilies(fontWithSubstitutes(g->layers[0].x.numbers.family));
    f.setPixelSize(100);
    f.setBold(l.indexBold);
    const double k = l.indexPt * 96 / 72 / 100;
    p.save();
    p.translate(r.left() + 2, r.top() - layoutIndexHeight(l) + QFontMetricsF(f).ascent() * k);
    p.scale(k, k);
    p.setFont(f);
    p.setPen(Qt::black);
    p.drawText(QPointF(0, 0), t);
    p.restore();
}

void LayoutView::render(QPainter& p, const QRectF& target) {
    const LayoutSpec* l = project_->layout(id_);
    const QRectF pg = page();
    p.save();
    p.fillRect(target, Qt::white);
    p.translate(target.topLeft());
    p.scale(target.width() / pg.width(), target.height() / pg.height());
    p.translate(-pg.topLeft());
    const auto r = places();
    for (int k = 0; l && k < r.size(); ++k) {
        painter_->setGraph(project_->graph(l->items[k].graph));
        painter_->setClear(l->items[k].clear);
        painter_->render(p, r[k]);
        drawIndex(p, *l, k, r[k]);
    }
    p.restore();
}

void LayoutView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::tint(QColor(214, 219, 226)));
    const LayoutSpec* l = project_->layout(id_);
    if (!l) return;
    QRectF pg;
    double z;
    QPointF o;
    view(pg, z, o);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(QRectF(o, pg.size() * z).adjusted(-6, -6, 6, 6), Qt::white);
    if (l->items.isEmpty()) {
        p.setPen(QColor(90, 90, 90));
        p.drawText(rect(), Qt::AlignCenter, tx("Layout vuoto: aggiungi i grafici con il tasto destro › Proprietà del layout…"));
        return;
    }
    const auto r = places();
    cache_.resize(r.size());
    const double dpr = devicePixelRatioF();
    for (int k = 0; k < r.size(); ++k) {
        const QSize px((r[k].size() * z * dpr).toSize().expandedTo({1, 1}));
        if (cache_[k].size() != px) {
            cache_[k] = QPixmap(px);
            cache_[k].fill(Qt::transparent);
            QPainter g(&cache_[k]);
            g.scale(px.width() / r[k].width(), px.height() / r[k].height());
            painter_->setGraph(project_->graph(l->items[k].graph));
            painter_->setClear(l->items[k].clear);
            painter_->render(g, QRectF(QPointF(0, 0), r[k].size()));
        }
        const QRectF at(o + (r[k].topLeft() - pg.topLeft()) * z, r[k].size() * z);
        // on whole pixels, or it would be drawn blurred
        const QPointF whole(std::round(at.x() * dpr) / dpr, std::round(at.y() * dpr) / dpr);
        if (k == drag_ && moved_) p.setOpacity(0.6);  // to see what it goes over
        p.drawPixmap(QRectF(whole, QSizeF(px) / dpr), cache_[k], QRectF(cache_[k].rect()));
        p.setOpacity(1);
        p.save();
        p.translate(o - pg.topLeft() * z);
        p.scale(z, z);
        drawIndex(p, *l, k, r[k]);
        p.restore();
        if (k == drag_ || (l->arrangement == LayoutSpec::Free && underMouse() && at.contains(mapFromGlobal(QPointF(QCursor::pos()))))) {
            p.setPen(QPen(QColor(31, 119, 180), 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(at);
            p.fillRect(QRectF(at.right() - 8, at.bottom() - 8, 8, 8), QColor(31, 119, 180));
        }
    }
}

void LayoutView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    const int k = itemAt(e->position());
    if (k < 0) return;
    const LayoutSpec* l = project_->layout(id_);
    QPointF o;
    QRectF pg;
    double z;
    view(pg, z, o);
    resizing_ = l->arrangement == LayoutSpec::Free && onCorner(k, e->position());
    dragPage_ = pg;
    dragZoom_ = z;
    drag_ = k;
    moved_ = false;
    start_ = e->position();
    was_ = places()[k];
}

void LayoutView::mouseMoveEvent(QMouseEvent* e) {
    LayoutSpec* l = project_->layout(id_);
    if (!l) return;
    if (drag_ < 0) {
        const int k = itemAt(e->position());
        const bool corner = k >= 0 && l->arrangement == LayoutSpec::Free && onCorner(k, e->position());
        setCursor(corner ? Qt::SizeFDiagCursor : k >= 0 ? Qt::OpenHandCursor : Qt::ArrowCursor);
        if (l->arrangement == LayoutSpec::Free) update();
        return;
    }
    const QPointF by = (e->position() - start_) / dragZoom_;
    if (!moved_ && std::hypot(by.x(), by.y()) * dragZoom_ < 5) return;
    if (!moved_) {
        moved_ = true;
        const auto now = places();
        for (int k = 0; k < l->items.size(); ++k) l->items[k].rect = now[k];
        l->arrangement = LayoutSpec::Free;
        setCursor(resizing_ ? Qt::SizeFDiagCursor : Qt::ClosedHandCursor);
    }
    // sides and columns of the others attract
    const double near_ = 6 / dragZoom_;
    QVector<double> xs, ys;
    for (int k = 0; k < l->items.size(); ++k) {
        if (k == drag_) continue;
        const QRectF q = l->items[k].rect;
        xs << q.left() << q.right();
        ys << q.top() << q.bottom();
    }
    auto pull = [near_](double v, const QVector<double>& to) {
        double best = near_, d = 0;
        for (double t : to)
            if (std::fabs(t - v) < best) best = std::fabs(t - v), d = t - v;
        return d;
    };
    const double strip = layoutIndexHeight(*l);
    QRectF r = was_;
    if (resizing_) {
        r.setRight(std::max(was_.left() + 30 * kMm, was_.right() + by.x()));
        r.setBottom(std::max(was_.top() + 20 * kMm, was_.bottom() + by.y()));
        r.setRight(std::max(r.left() + 20 * kMm, r.right() + pull(r.right(), xs)));
        r.setBottom(std::max(r.top() + 15 * kMm, r.bottom() + pull(r.bottom(), ys)));
    } else {
        r.translate(by);
        // beside another one, or at the usual distance from it
        QVector<double> left = xs, right = xs, top = ys, bottom = ys;
        for (int k = 0; k < l->items.size(); ++k) {
            if (k == drag_) continue;
            const QRectF q = l->items[k].rect;
            left << q.right() + l->gap();
            right << q.left() - l->gap();
            top << q.bottom() + l->gap() + strip;
            bottom << q.top() - l->gap() - strip;
        }
        double dx = pull(r.left(), left), dy = pull(r.top(), top);
        if (dx == 0) dx = pull(r.right(), right);
        if (dy == 0) dy = pull(r.bottom(), bottom);
        r.translate(dx, dy);
    }
    l->items[drag_].rect = r;
    update();
}

void LayoutView::mouseReleaseEvent(QMouseEvent*) {
    if (drag_ < 0) return;
    drag_ = -1;
    if (moved_) {
        project_->notifyLayout(id_);
        emit edited();
    }
    moved_ = false;
    setCursor(Qt::ArrowCursor);
    update();
}

void LayoutView::mouseDoubleClickEvent(QMouseEvent* e) {
    const LayoutSpec* l = project_->layout(id_);
    if (const int k = itemAt(e->position()); l && k >= 0) emit openRequested(l->items[k].graph);
}

void LayoutView::contextMenuEvent(QContextMenuEvent* e) { emit menuRequested(e->globalPos(), e->pos()); }

// ============================================================ common scale

namespace {

// What an axis measures: its unit and its reference electrode.
struct Measure {
    quint64 graph = 0;
    int layer = 0;
    QString name;  // of the graph
    sing::UnitParse unit;
    QString written, reference;
    double lo = 0, hi = 0;
    bool log = false;
    QString shown() const { return unit.ok ? (unit.unit.isPlain() ? tx("numeri senza unità") : qs(unit.unit.pretty())) : written; }
};

AxisSpec& axisOf(LayerSpec& L, int axis) { return axis == 0 ? L.x : L.y; }

bool measure(const Project& p, const GraphSpec& g, int layer, int axis, Measure& m, bool& any, QString* err) {
    any = false;
    for (const SeriesSpec& s : g.layers[layer].series) {
        const sing::Worksheet* w = p.sheet(s.sheet);
        if (!w || (axis == 1 && s.y2)) continue;
        const bool table = !s.zCols.isEmpty();
        if (!table && !w->byId(s.yCol)) continue;
        const sing::Column* c = axis == 0 ? (s.xCol ? w->byId(s.xCol) : nullptr) : table ? nullptr : w->byId(s.yCol);
        if (c && c->kind != sing::ColumnKind::Number) c = nullptr;
        Measure now;
        now.unit = c ? c->parsedUnit() : sing::parseUnit("");
        now.written = c ? qs(c->unit) : QString();
        now.reference = c && c->reference ? qs(c->reference->shown.name) : QString();
        if (!any) {
            m.unit = now.unit;
            m.written = now.written;
            m.reference = now.reference;
        } else if (m.shown() != now.shown()) {
            *err = QString(tx("«%1» ha già unità diverse sullo stesso asse (%2, %3).")).arg(g.name, m.shown(), now.shown());
            return false;
        }
        any = true;
    }
    return true;
}

QString quantity(const Measure& m) {
    const QString q = m.unit.ok && !m.unit.unit.isPlain() ? qs(sing::quantityName(m.unit.unit.dim)) : QString();
    return q.isEmpty() ? m.shown() : m.shown() + " (" + q + ")";
}

}  // namespace

bool commonScale(Project& p, const LayoutSpec& l, bool x, bool y, QString* err) {
    PlotWidget plot;  // never shown: tells the intervals drawn now
    plot.setProvider([&p](const SeriesSpec& s, PlotWidget::Data& d) { return p.seriesData(s, d); });
    const QVector<QRectF> places = p.layoutPlaces(l);
    QVector<Measure> all[2];
    for (int k = 0; k < l.items.size(); ++k) {
        GraphSpec* g = p.graph(l.items[k].graph);
        if (!g) continue;
        plot.setGraph(g);
        plot.resize(places[k].size().toSize());
        plot.grab();
        for (int layer = 0; layer < g->layers.size(); ++layer)
            for (int axis = 0; axis < 2; ++axis) {
                if (!(axis == 0 ? x : y)) continue;
                Measure m;
                m.graph = g->id;
                m.layer = layer;
                m.name = g->name;
                m.log = axisOf(g->layers[layer], axis).log;
                bool any = false;
                if (!measure(p, *g, layer, axis, m, any, err)) return false;
                if (any && plot.shownRange(layer, axis, m.lo, m.hi)) all[axis].append(m);
            }
    }
    plot.setGraph(nullptr);
    // all is checked before anything changes
    double range[2][2] = {};
    for (int axis = 0; axis < 2; ++axis) {
        if (!(axis == 0 ? x : y)) continue;
        const QString where = axis == 0 ? tx("Asse X") : tx("Asse Y");
        if (all[axis].size() < 2) {
            *err = tx("Servono almeno due grafici con dei dati.");
            return false;
        }
        const Measure& a = all[axis][0];
        double lo = HUGE_VAL, hi = -HUGE_VAL;
        for (const Measure& b : all[axis]) {
            const bool same = a.unit.ok && b.unit.ok ? a.unit.unit.dim == b.unit.unit.dim && a.unit.unit.isPlain() == b.unit.unit.isPlain() : a.unit.ok == b.unit.ok && a.written == b.written;
            if (!same) {
                *err = where + ": " + QString(tx("grandezze non compatibili. «%1» è in %2, «%3» in %4.")).arg(a.name, quantity(a), b.name, quantity(b));
                return false;
            }
            if (!a.reference.isEmpty() && !b.reference.isEmpty() && a.reference != b.reference) {
                *err = where + ": " + QString(tx("elettrodi di riferimento diversi. «%1» è vs %2, «%3» vs %4: converti prima i potenziali.")).arg(a.name, a.reference, b.name, b.reference);
                return false;
            }
            if (a.log != b.log) {
                *err = where + ": " + QString(tx("«%1» ha la scala logaritmica e «%2» lineare.")).arg(a.log ? a.name : b.name, a.log ? b.name : a.name);
                return false;
            }
            const double u = b.unit.ok ? b.unit.unit.toSI(b.lo) : b.lo, v = b.unit.ok ? b.unit.unit.toSI(b.hi) : b.hi;
            lo = std::min(lo, std::min(u, v));
            hi = std::max(hi, std::max(u, v));
        }
        range[axis][0] = lo;
        range[axis][1] = hi;
    }
    QVector<quint64> touched;
    for (int axis = 0; axis < 2; ++axis)
        for (const Measure& m : all[axis]) {
            AxisSpec& a = axisOf(p.graph(m.graph)->layers[m.layer], axis);
            a.autoRange = false;
            a.min = m.unit.ok ? m.unit.unit.fromSI(range[axis][0]) : range[axis][0];
            a.max = m.unit.ok ? m.unit.unit.fromSI(range[axis][1]) : range[axis][1];
            if (!touched.contains(m.graph)) touched << m.graph;
        }
    for (quint64 id : touched) p.notifyGraph(id);
    return true;
}

void automaticScale(Project& p, const LayoutSpec& l) {
    for (const LayoutItem& i : l.items)
        if (GraphSpec* g = p.graph(i.graph)) {
            for (LayerSpec& L : g->layers) L.x.autoRange = L.y.autoRange = true;
            p.notifyGraph(i.graph);
        }
}

// ================================================================= dialog

LayoutDialog::LayoutDialog(Project* p, quint64 id, QWidget* parent) : QDialog(parent), project_(p), id_(id), before_(*p->layout(id)) {
    setWindowTitle(tx("Proprietà del layout — ") + before_.name);
    resize(520, 480);
    add_ = new QComboBox;
    remove_ = new QComboBox;
    addButton_ = new QPushButton(tx("Aggiungi grafico"));
    removeButton_ = new QPushButton(tx("Togli grafico"));
    list_ = new QListWidget;
    up_ = new QPushButton(tx("Su"));
    down_ = new QPushButton(tx("Giù"));
    span_ = new QComboBox;
    span_->addItems({tx("Come il grafico"), tx("Una colonna"), tx("Due colonne")});
    type_ = new QComboBox;
    type_->addItems({tx("In linea, a singola colonna"), tx("A quadrato, in doppia colonna"), tx("Libero")});
    index_ = new QComboBox;
    index_->addItems(layoutIndexNames());
    size_ = new QDoubleSpinBox;
    size_->setRange(4, 72);
    size_->setDecimals(1);
    size_->setSuffix(" pt");
    bold_ = new QCheckBox(tx("Grassetto"));

    gap_ = new QDoubleSpinBox;
    gap_->setRange(0, 50);
    gap_->setDecimals(1);
    gap_->setSuffix(" mm");
    auto* scale = new QPushButton(tx("Scala comune"));
    scale->setObjectName("commonScale");
    scale->setAutoDefault(false);
    scale->setToolTip(tx("Gli stessi intervalli per tutti i grafici del layout, dal numero più basso al più alto fra quelli mostrati. Unità diverse della stessa grandezza (mA e A) sono convertite; l'asse Y destro resta com'è."));
    auto* which = new QMenu(scale);
    auto together = [this](bool x, bool y) {
        QString err;
        if (!scaleTogether(x, y, &err)) QMessageBox::warning(this, tx("Scala comune"), err);
    };
    which->addAction(tx("Assi X e Y"), this, [together] { together(true, true); });
    which->addAction(tx("Solo asse X"), this, [together] { together(true, false); });
    which->addAction(tx("Solo asse Y"), this, [together] { together(false, true); });
    which->addSeparator();
    which->addAction(tx("Torna alle scale automatiche"), this, [this] {
        hold();
        automaticScale(*project_, *spec());
    });
    scale->setMenu(which);

    for (QComboBox* c : {add_, remove_}) c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* choose = new QGridLayout;
    choose->addWidget(add_, 0, 0);
    choose->addWidget(addButton_, 0, 1);
    choose->addWidget(remove_, 1, 0);
    choose->addWidget(removeButton_, 1, 1);
    auto* order = new QVBoxLayout;
    order->addWidget(up_);
    order->addWidget(down_);
    order->addStretch(1);
    auto* mid = new QHBoxLayout;
    mid->addWidget(list_, 1);
    mid->addLayout(order);
    auto* idx = new QHBoxLayout;
    idx->addWidget(index_, 1);
    idx->addWidget(size_);
    idx->addWidget(bold_);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tx("Larghezza del grafico scelto:"), span_);
    clear_ = new QCheckBox(tx("Sfondo trasparente"));
    clear_->setToolTip(tx("Senza il bianco sotto il grafico scelto: dove si sovrappone a un altro si vedono tutti e due."));
    form->addRow("", clear_);
    form->addRow(tx("Disposizione:"), type_);
    form->addRow(tx("Spazio tra i grafici:"), gap_);
    form->addRow(tx("Indici:"), idx);
    form->addRow(tx("Assi dei grafici:"), scale);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(choose);
    lay->addWidget(new QLabel(tx("Grafici del layout, nell'ordine degli indici:")));
    lay->addLayout(mid, 1);
    lay->addLayout(form);
    lay->addWidget(bb);

    connect(addButton_, &QPushButton::clicked, this, [this] { add(add_->currentData().toULongLong()); });
    connect(removeButton_, &QPushButton::clicked, this, [this] { removeGraph(remove_->currentData().toULongLong()); });
    connect(up_, &QPushButton::clicked, this, [this] { move(-1); });
    connect(down_, &QPushButton::clicked, this, [this] { move(1); });
    connect(list_, &QListWidget::currentRowChanged, this, [this](int r) {
        if (!loading_) load(r);
    });
    connect(remove_, &QComboBox::activated, this, [this](int r) { load(r); });
    connect(span_, &QComboBox::activated, this, [this](int s) {
        const int r = list_->currentRow();
        if (r < 0) return;
        spec()->items[r].span = s;
        changed(r);
    });
    connect(clear_, &QCheckBox::toggled, this, [this](bool on) {
        const int r = list_->currentRow();
        if (loading_ || r < 0) return;
        spec()->items[r].clear = on;
        changed(r);
    });
    connect(type_, &QComboBox::activated, this, [this](int t) {
        LayoutSpec* l = spec();
        if (t == l->arrangement) return;
        // free ones start where two columns put them
        l->arrangement = static_cast<LayoutSpec::Arrangement>(t);
        for (LayoutItem& i : l->items) i.rect = QRectF();
        project_->placeAll(*l);
        changed(list_->currentRow());
    });
    connect(index_, &QComboBox::activated, this, [this](int s) {
        spec()->index = s;
        changed(list_->currentRow());
    });
    connect(gap_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (loading_) return;
        setLayoutGap(*spec(), v);
        changed(list_->currentRow());
    });
    connect(size_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (loading_) return;
        spec()->indexPt = v;
        changed(list_->currentRow());
    });
    connect(bold_, &QCheckBox::toggled, this, [this](bool on) {
        if (loading_) return;
        spec()->indexBold = on;
        changed(list_->currentRow());
    });
    load(0);
}

void LayoutDialog::load(int row) {
    loading_ = true;
    const LayoutSpec* l = spec();
    add_->clear();
    remove_->clear();
    list_->clear();
    for (const auto& g : project_->graphs)
        if (std::none_of(l->items.begin(), l->items.end(), [&](const LayoutItem& i) { return i.graph == g->id; }))
            add_->addItem(g->name, QVariant::fromValue<quint64>(g->id));
    for (int k = 0; k < l->items.size(); ++k) {
        const GraphSpec* g = project_->graph(l->items[k].graph);
        const QString name = g ? g->name : QString("?");
        const QString size = !g || g->sizeMode == GraphSize::Custom ? tx("personalizzata") : g->sizeMode == GraphSize::SingleColumn ? tx("singola colonna") : tx("doppia colonna");
        remove_->addItem(name, QVariant::fromValue<quint64>(l->items[k].graph));
        const QString i = layoutIndexText(l->index, k);
        list_->addItem((i.isEmpty() ? QString() : i + "   ") + name + "   (" + size + ")");
    }
    row = std::clamp<int>(row, -1, static_cast<int>(l->items.size()) - 1);
    if (row < 0 && !l->items.isEmpty()) row = 0;
    list_->setCurrentRow(row);
    remove_->setCurrentIndex(row);
    addButton_->setEnabled(add_->count() > 0);
    removeButton_->setEnabled(remove_->count() > 0);
    up_->setEnabled(row > 0);
    down_->setEnabled(row >= 0 && row + 1 < l->items.size());
    span_->setEnabled(row >= 0 && l->arrangement != LayoutSpec::Free);
    span_->setCurrentIndex(row >= 0 ? l->items[row].span : 0);
    clear_->setEnabled(row >= 0);
    clear_->setChecked(row >= 0 && l->items[row].clear);
    type_->setCurrentIndex(l->arrangement);
    index_->setCurrentIndex(l->index);
    gap_->setValue(l->gapMm);
    size_->setValue(l->indexPt);
    bold_->setChecked(l->indexBold);
    size_->setEnabled(l->index > 0);
    bold_->setEnabled(l->index > 0);
    loading_ = false;
}

void LayoutDialog::changed(int row) {
    project_->notifyLayout(id_);
    load(row);
}

void LayoutDialog::add(quint64 graph) {
    LayoutSpec* l = spec();
    if (!project_->graph(graph)) return;
    for (const LayoutItem& i : l->items)
        if (i.graph == graph) return;
    LayoutItem item;
    item.graph = graph;
    l->items.append(item);
    project_->placeAll(*l);
    changed(static_cast<int>(l->items.size()) - 1);
}

void LayoutDialog::removeGraph(quint64 graph) {
    LayoutSpec* l = spec();
    l->items.removeIf([graph](const LayoutItem& i) { return i.graph == graph; });
    changed(list_->currentRow());
}

void LayoutDialog::move(int by) {
    LayoutSpec* l = spec();
    const int r = list_->currentRow(), to = r + by;
    if (r < 0 || to < 0 || to >= l->items.size()) return;
    l->items.swapItemsAt(r, to);
    changed(to);
}

void LayoutDialog::reject() {
    *spec() = before_;
    for (auto it = graphsBefore_.begin(); it != graphsBefore_.end(); ++it)
        if (GraphSpec* g = project_->graph(it.key())) {
            *g = it.value();
            project_->notifyGraph(it.key());
        }
    project_->notifyLayout(id_);
    QDialog::reject();
}

void LayoutDialog::done(int result) {
    for (quint64 id : graphsBefore_.keys()) project_->releaseGraph(id);
    QDialog::done(result);
}

// The graphs as they are now, for Annulla; a single step to undo at the end.
void LayoutDialog::hold() {
    for (const LayoutItem& i : spec()->items)
        if (const GraphSpec* g = project_->graph(i.graph); g && !graphsBefore_.contains(i.graph)) {
            graphsBefore_[i.graph] = *g;
            project_->trackGraph(i.graph);
            project_->holdGraph(i.graph);
        }
}

bool LayoutDialog::scaleTogether(bool x, bool y, QString* err) {
    hold();
    return commonScale(*project_, *spec(), x, y, err);
}

// ================================================================= window

LayoutWindow::LayoutWindow(Project* p, quint64 id, QWidget* parent) : QWidget(parent), project_(p), id_(id) {
    view_ = new LayoutView(p, id, this);
    editor_ = new PlotWidget(this);
    editor_->hide();
    editor_->setProvider([p](const SeriesSpec& s, PlotWidget::Data& d) { return p->seriesData(s, d); });
    connect(editor_, &PlotWidget::edited, this, [this] {
        if (const GraphSpec* g = editor_->graph()) project_->graphEdited(g->id);
    });
    status_ = new QLabel;
    status_->setStyleSheet("color:#555; padding:2px 6px;");
    status_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(view_, 1);
    lay->addWidget(status_);
    connect(view_, &LayoutView::openRequested, this, &LayoutWindow::graphRequested);
    connect(view_, &LayoutView::menuRequested, this, [this](const QPoint& global, const QPoint& at) {
        QMenu m(this);
        fillMenu(m, at);
        m.exec(global);
    });
    connect(p, &Project::layoutChanged, this, &LayoutWindow::showStatus);
    connect(p, &Project::graphChanged, this, &LayoutWindow::showStatus);
    connect(p, &Project::graphDrawn, this, &LayoutWindow::showStatus);
    showStatus();
}

void LayoutWindow::showStatus() {
    if (!project_->layout(id_)) return;
    const QSizeF mm = view_->page().size() / kMm;
    QString t = QString(tx("%1 × %2 mm · tasto destro su un grafico: assi, caratteri, sfondo · trascina un grafico per spostarlo · doppio clic: lo apre")).arg(std::lround(mm.width())).arg(std::lround(mm.height()));
    if (mm.width() > 210 || mm.height() > 297) t = tx("Più grande di un foglio A4 (210 × 297 mm) · ") + t;
    status_->setText(t);
}

bool LayoutWindow::edit(int item) {
    const LayoutSpec* l = project_->layout(id_);
    GraphSpec* g = l && item >= 0 && item < l->items.size() ? project_->graph(l->items[item].graph) : nullptr;
    if (!g) return false;
    editor_->setGraph(g);
    editor_->resize(view_->places()[item].size().toSize());
    editor_->grab();  // drawn once: the dialogs ask it the intervals and where things are
    return true;
}

void LayoutWindow::change(const QVector<quint64>& graphs, const std::function<void()>& dialog) {
    for (quint64 g : graphs) {
        project_->trackGraph(g);
        project_->holdGraph(g);  // shown while choosing: a single step to undo
    }
    dialog();
    for (quint64 g : graphs) project_->releaseGraph(g);
    lastEdited_ = graphs;
}

bool LayoutWindow::step(bool back) {
    bool any = false;
    for (quint64 g : lastEdited_) any = (back ? project_->undoGraph(g) : project_->redoGraph(g)) || any;
    return any;
}

void LayoutWindow::fillMenu(QMenu& m, QPointF at) {
    m.addAction(tx("Proprietà del layout…"), this, [this] { properties(); });
    if (const int item = view_->itemAt(at); edit(item)) {
        const quint64 id = editor_->graph()->id;
        const QRectF r = view_->onScreen(item);
        const QPointF px((at.x() - r.left()) / r.width() * editor_->width(), (at.y() - r.top()) / r.height() * editor_->height());
        int over = -1;
        const int part = editor_->partAt(px, over), layer = std::max(over, 0);
        const LayerSpec& L = editor_->graph()->layers[layer];
        // the graph may have been changed since the menu was made
        auto add = [this, item, id, layer](QMenu* to, const QString& text, const std::function<void()>& dialog) {
            return to->addAction(text, this, [this, item, id, layer, dialog] {
                if (edit(item) && editor_->graph()->id == id && layer < editor_->graph()->layers.size()) change({id}, dialog);
            });
        };
        auto axis = [this, layer](int k) { return [this, layer, k] { AxisStyleDialog(editor_, layer, k, this).exec(); }; };
        double lo, hi;
        const bool right = editor_->shownRange(layer, 2, lo, hi);
        const QString letter = layoutIndexText(project_->layout(id_)->index, item), name = editor_->graph()->name;
        m.addSeparator();
        m.addAction(letter.isEmpty() ? name : letter + "  " + name)->setEnabled(false);
        if (part == PlotWidget::X || part == PlotWidget::Y || part == PlotWidget::Y2)
            add(&m, tx("Caratteri dell'asse…"), axis(part == PlotWidget::X ? 0 : part == PlotWidget::Y ? 1 : 2));
        QMenu* fonts = m.addMenu(tx("Caratteri degli assi"));
        add(fonts, tx("Asse X…"), axis(0));
        add(fonts, tx("Asse Y…"), axis(1));
        if (right) add(fonts, L.space.on ? tx("Asse Z…") : tx("Asse Y destro…"), axis(2));
        if (L.space.on) add(&m, tx("Aspetto 3D…"), [this, layer] { SpaceDialog(editor_, layer, this).exec(); });
        add(&m, tx("Intervallo degli assi…"), [this, layer] { AxisRangeDialog(editor_, layer, this).exec(); });
        add(&m, tx("Caratteri della legenda…"), [this, layer] { LegendStyleDialog(editor_, layer, this).exec(); })->setEnabled(L.legend);
        add(&m, tx("Proprietà del grafico…"), [this, layer] {
            GraphSpec* g = editor_->graph();
            const quint64 graph = g->id;
            GraphPropertiesDialog dlg(*g, layer, project_, editor_, this);
            if (dlg.exec() != QDialog::Accepted) return;
            *g = dlg.graph();
            project_->notifyGraph(graph);
        });
        QAction* clear = m.addAction(tx("Sfondo trasparente"));
        clear->setCheckable(true);
        clear->setChecked(project_->layout(id_)->items[item].clear);
        connect(clear, &QAction::triggered, this, [this, item](bool on) {
            LayoutSpec* l = project_->layout(id_);
            if (!l || item >= l->items.size()) return;
            l->items[item].clear = on;
            project_->notifyLayout(id_);
        });
        m.addAction(tx("Apri il grafico"), this, [this, id] { emit graphRequested(id); });
    }
    if (const LayoutSpec* l = project_->layout(id_); l && l->items.size() > 1) {
        m.addSeparator();
        QMenu* scale = m.addMenu(tx("Scala comune"));
        auto graphs = [this] {
            QVector<quint64> ids;
            for (const LayoutItem& i : project_->layout(id_)->items) ids << i.graph;
            return ids;
        };
        auto together = [this, graphs](bool x, bool y) {
            QString err;
            bool done = false;
            change(graphs(), [&] { done = commonScale(*project_, *project_->layout(id_), x, y, &err); });
            if (!done) QMessageBox::warning(this, tx("Scala comune"), err);
        };
        scale->addAction(tx("Assi X e Y"), this, [together] { together(true, true); });
        scale->addAction(tx("Solo asse X"), this, [together] { together(true, false); });
        scale->addAction(tx("Solo asse Y"), this, [together] { together(false, true); });
        scale->addSeparator();
        scale->addAction(tx("Torna alle scale automatiche"), this, [this, graphs] {
            change(graphs(), [this] { automaticScale(*project_, *project_->layout(id_)); });
        });
    }
    m.addSeparator();
    presets::fillMenu(m, project_, "layout", this, [this] {
        LayoutSpec l = *project_->layout(id_);
        return layoutPreset(l);
    }, [this](const QJsonObject& data) {
        LayoutSpec* l = project_->layout(id_);
        if (!l) return;
        applyLayoutPreset(*l, data);
        project_->placeAll(*l);
        project_->notifyLayout(id_);
    });
    m.addSeparator();
    m.addAction(tx("Esporta immagine…"), this, &LayoutWindow::exportImage);
    m.addAction(tx("Copia immagine"), this, [this] { QApplication::clipboard()->setImage(view_->toImage(view_->pictureSize(), 2.0)); });
}

bool LayoutWindow::properties() {
    if (!project_->layout(id_)) return false;
    LayoutDialog d(project_, id_, this);
    if (d.exec() != QDialog::Accepted) return false;
    if (!d.editedGraphs().isEmpty()) lastEdited_ = d.editedGraphs();
    return true;
}

void LayoutWindow::exportImage() { ExportDialog::run(view_, view_->pictureName(), this); }
