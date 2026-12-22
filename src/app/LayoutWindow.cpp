#include "app/LayoutWindow.h"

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
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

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
        painter_->render(p, r[k]);
        drawIndex(p, *l, k, r[k]);
    }
    p.restore();
}

void LayoutView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(214, 219, 226));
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
            cache_[k].fill(Qt::white);
            QPainter g(&cache_[k]);
            g.scale(px.width() / r[k].width(), px.height() / r[k].height());
            painter_->setGraph(project_->graph(l->items[k].graph));
            painter_->render(g, QRectF(QPointF(0, 0), r[k].size()));
        }
        const QRectF at(o + (r[k].topLeft() - pg.topLeft()) * z, r[k].size() * z);
        // on whole pixels, or it would be drawn blurred
        const QPointF whole(std::round(at.x() * dpr) / dpr, std::round(at.y() * dpr) / dpr);
        p.drawPixmap(QRectF(whole, QSizeF(px) / dpr), cache_[k], QRectF(cache_[k].rect()));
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
            left << q.right() + kColumnGap;
            right << q.left() - kColumnGap;
            top << q.bottom() + kColumnGap + strip;
            bottom << q.top() - kColumnGap - strip;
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

void LayoutView::contextMenuEvent(QContextMenuEvent* e) { emit menuRequested(e->globalPos()); }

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
    form->addRow(tx("Disposizione:"), type_);
    form->addRow(tx("Indici:"), idx);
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
    type_->setCurrentIndex(l->arrangement);
    index_->setCurrentIndex(l->index);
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
    project_->notifyLayout(id_);
    QDialog::reject();
}

// ================================================================= window

LayoutWindow::LayoutWindow(Project* p, quint64 id, QWidget* parent) : QWidget(parent), project_(p), id_(id) {
    view_ = new LayoutView(p, id, this);
    status_ = new QLabel;
    status_->setStyleSheet("color:#555; padding:2px 6px;");
    status_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(view_, 1);
    lay->addWidget(status_);
    connect(view_, &LayoutView::openRequested, this, &LayoutWindow::graphRequested);
    connect(view_, &LayoutView::menuRequested, this, [this](const QPoint& at) {
        QMenu m(this);
        fillMenu(m);
        m.exec(at);
    });
    connect(p, &Project::layoutChanged, this, &LayoutWindow::showStatus);
    connect(p, &Project::graphChanged, this, &LayoutWindow::showStatus);
    connect(p, &Project::graphDrawn, this, &LayoutWindow::showStatus);
    showStatus();
}

void LayoutWindow::showStatus() {
    if (!project_->layout(id_)) return;
    const QSizeF mm = view_->page().size() / kMm;
    QString t = QString(tx("%1 × %2 mm · tasto destro: proprietà · trascina un grafico per spostarlo · doppio clic: lo apre")).arg(std::lround(mm.width())).arg(std::lround(mm.height()));
    if (mm.width() > 210 || mm.height() > 297) t = tx("Più grande di un foglio A4 (210 × 297 mm) · ") + t;
    status_->setText(t);
}

void LayoutWindow::fillMenu(QMenu& m) {
    m.addAction(tx("Proprietà del layout…"), this, [this] { properties(); });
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

bool LayoutWindow::properties() { return project_->layout(id_) && LayoutDialog(project_, id_, this).exec() == QDialog::Accepted; }

void LayoutWindow::exportImage() { ExportDialog::run(view_, view_->pictureName(), this); }
