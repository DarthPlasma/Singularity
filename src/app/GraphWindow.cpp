#include "app/Lang.h"
#include "app/GraphWindow.h"

#include <QActionGroup>
#include <QLabel>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

#include "app/Dialogs.h"
#include "app/ImpedanceGraph.h"
#include "app/PlotDialogs.h"
#include "app/Presets.h"

GraphWindow::GraphWindow(Project* p, quint64 id, QWidget* parent) : QWidget(parent), project_(p), id_(id) {
    plot_ = new PlotWidget(this);
    plot_->setGraph(p->graph(id));
    plot_->setProvider([p](const SeriesSpec& s, PlotWidget::Data& d) { return p->seriesData(s, d); });
    status_ = new QLabel(" ");
    status_->setStyleSheet("color:#555; padding:2px 6px;");
    status_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);  // the window may be narrower
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(plot_, 1);
    warning_ = new QLabel;
    warning_->setObjectName("mixedUnits");
    warning_->setStyleSheet("background:#fff3cd; color:#664d03; border-top:1px solid #e0c36a; padding:3px 6px;");
    warning_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    warning_->setToolTip(tx("I numeri sono disegnati come sono nel foglio, senza convertirli: con unità diverse le altezze non si possono confrontare.\n"
                            "Porta le colonne alla stessa unità, oppure sposta una serie sull'asse Y destro (Proprietà del grafico).\n"
                            "L'avviso non compare nelle immagini esportate."));
    warning_->hide();
    lay->addWidget(warning_);
    lay->addWidget(status_);
    connect(plot_, &PlotWidget::hover, this, [this](const QString& t) {
        if (!plot_->maskMode() && !plot_->insetMode()) status_->setText(t);
    });
    connect(plot_, &PlotWidget::maskModeChanged, this, [this](bool on) {
        status_->setText(on ? tx("Clic su un punto: lo esclude o lo include di nuovo · trascina: esclude un rettangolo (Maiusc: include) · Esc: fine") : QString(" "));
        status_->setToolTip(on ? status_->text() : QString());  // a narrow window cuts it
        status_->setStyleSheet(on ? "color:#084298; background:#cfe2ff; padding:2px 6px;" : "color:#555; padding:2px 6px;");
    });
    connect(plot_, &PlotWidget::edited, this, [this] {
        project_->graphEdited(id_);
    });
    connect(plot_, &PlotWidget::maskRequested, this, [this](const QVector<PlotWidget::Pick>& points, bool on) {
        project_->maskPoints(id_, points, on);
        emit project_->notice(QString(on ? tx("Punti esclusi: %1. I numeri restano nel foglio, in grigio.") : tx("Punti inclusi di nuovo: %1.")).arg(points.size()));
    });
    connect(plot_, &PlotWidget::propertiesRequested, this, [this](int l) { properties(l); });
    connect(plot_, &PlotWidget::addSeriesRequested, this, [this](int l) { properties(l, true); });
    connect(plot_, &PlotWidget::exportRequested, this, &GraphWindow::exportImage);
    connect(plot_, &PlotWidget::axisRequested, this, &GraphWindow::axisStyle);
    connect(plot_, &PlotWidget::circuitRequested, this, &GraphWindow::circuit);
    auto held = [this](auto dialog) {  // shown while choosing: a single step to undo
        project_->holdGraph(id_);
        dialog();
        project_->releaseGraph(id_);
    };
    connect(plot_, &PlotWidget::annotationRequested, this, [this, held](int layer, int k, const AnnotationSpec& start) {
        held([&] { AnnotationDialog(plot_, layer, k, start, this).exec(); });
    });
    connect(plot_, &PlotWidget::insetRequested, this, [this, held](int layer, int k) {
        held([&] { InsetDialog(plot_, layer, k, this).exec(); });
    });
    connect(plot_, &PlotWidget::scaleRequested, this, [this, held](int layer) {
        held([&] { ColorScaleDialog(plot_, layer, this).exec(); });
    });
    connect(plot_, &PlotWidget::spaceRequested, this, [this, held](int layer) {
        held([&] { SpaceDialog(plot_, layer, this).exec(); });
    });
    connect(plot_, &PlotWidget::insetModeChanged, this, [this](bool on) {
        status_->setText(on ? tx("Traccia con il mouse un rettangolo sulla zona da ingrandire · Esc: annulla") : QString(" "));
        status_->setStyleSheet(on ? "color:#084298; background:#cfe2ff; padding:2px 6px;" : "color:#555; padding:2px 6px;");
    });
    connect(plot_, &PlotWidget::legendRequested, this, [this](int layer) {
        project_->holdGraph(id_);  // shown while choosing: a single step to undo
        LegendStyleDialog(plot_, layer, this).exec();
        project_->releaseGraph(id_);
    });
    connect(plot_, &PlotWidget::resized, this, [this] {
        if (checking_) return;
        checking_ = true;
        QTimer::singleShot(0, this, &GraphWindow::checkSize);  // when the state of the window is known
    });
    plot_->setMenuExtra([this](QMenu& m, int) { fillMenu(m); });
    connect(p, &Project::sheetChanged, plot_, [this] {
        plot_->update();
        checkUnits();
    });
    connect(p, &Project::graphChanged, plot_, [this](quint64 g) {
        if (g == id_) {
            plot_->setGraph(project_->graph(id_));
            plot_->update();
            checkUnits();
            applySize();
        }
    });
    status_->setText(tx("Rotella: zoom (su un asse: solo quello) · trascina: sposta · Maiusc+trascina: zoom su un rettangolo · doppio clic: scala automatica (su un asse: i suoi caratteri)"));
    checkUnits();
    plot_->installEventFilter(this);
    p->trackGraph(id_);
}

GraphWindow::~GraphWindow() { endDrag(); }

bool GraphWindow::eventFilter(QObject* o, QEvent* e) {
    if (o == plot_ && e->type() == QEvent::MouseButtonPress && !dragging_ &&
        static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
        dragging_ = true;
        project_->holdGraph(id_);
    } else if (o == plot_ && dragging_ && (e->type() == QEvent::MouseButtonRelease || e->type() == QEvent::Hide)) {
        QTimer::singleShot(0, this, &GraphWindow::endDrag);  // after the plot has done its part
    }
    return QWidget::eventFilter(o, e);
}

void GraphWindow::endDrag() {
    if (!dragging_) return;
    dragging_ = false;
    project_->releaseGraph(id_);
}

void GraphWindow::checkUnits() {
    const GraphSpec* g = graph();
    QStringList lines = g ? project_->mixedUnits(*g) : QStringList();
    for (QString& l : lines) l.prepend(QString::fromUtf8("⚠ "));
    const QString text = lines.join('\n');
    if (text == warning_->text()) return;
    // the window grows or shrinks, not the graph
    const bool was = checking_;
    checking_ = true;
    warning_->setText(text);
    warning_->setVisible(!text.isEmpty());
    layout()->activate();
    if (g && !g->size.isEmpty()) applySize();
    checking_ = was;
}

void GraphWindow::properties(int layer, bool addSeries) {
    GraphSpec* g = graph();
    if (!g) return;
    GraphPropertiesDialog dlg(*g, layer, project_, plot_, this);
    if (addSeries) dlg.addSeries();
    if (dlg.exec() != QDialog::Accepted) return;
    *g = dlg.graph();
    project_->notifyGraph(id_);
}

void GraphWindow::exportImage() {
    if (GraphSpec* g = graph()) ExportDialog::run(plot_, g->name, this);
}

void GraphWindow::axisStyle(int layer, int axis) {
    if (!graph()) return;
    project_->holdGraph(id_);
    AxisStyleDialog(plot_, layer, axis, this).exec();
    project_->releaseGraph(id_);
}

void GraphWindow::circuit(int layer) {
    GraphSpec* g = graph();
    if (!g || layer < 0 || layer >= g->layers.size()) return;
    impedance::CircuitBoxDialog dlg(g->layers[layer], *project_, this);
    if (dlg.exec() != QDialog::Accepted) return;
    dlg.apply(g->layers[layer]);
    project_->notifyGraph(id_);
}

void GraphWindow::fillMenu(QMenu& m) {
    const GraphSpec* g = graph();
    if (!g) return;
    QMenu* size = m.addMenu(tx("Dimensioni"));
    auto* group = new QActionGroup(size);
    auto mm = [](GraphSize s) {
        const QSizeF v = presetSize(s) / kMm;
        return QString(" (%1 × %2 mm)").arg(std::lround(v.width())).arg(std::lround(v.height()));
    };
    const std::pair<GraphSize, QString> choices[] = {{GraphSize::SingleColumn, tx("Singola colonna") + mm(GraphSize::SingleColumn)},
                                                     {GraphSize::DoubleColumn, tx("Doppia colonna") + mm(GraphSize::DoubleColumn)},
                                                     {GraphSize::Custom, tx("Personalizzata…")}};
    for (const auto& c : choices) {
        const GraphSize mode = c.first;
        QAction* a = size->addAction(c.second);
        a->setCheckable(true);
        a->setChecked(g->sizeMode == mode);
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, mode] {
            if (mode == GraphSize::Custom) askSize();
            else setSize(mode);
        });
    }
    presets::fillMenu(m, project_, "graph", this, [this] { return graphPreset(*graph()); }, [this](const QJsonObject& data) {
        if (!graph()) return;
        applyGraphPreset(*graph(), data);
        project_->notifyGraph(id_);
    });
    m.addAction(tx("Nuovo layout con questo grafico…"), this, [this] { emit layoutRequested(id_); });
}

void GraphWindow::askSize() {
    GraphSpec* g = graph();
    if (!g) return;
    GraphSizeDialog dlg(g->pageSize(), g->keepRatio, this);
    if (dlg.exec() != QDialog::Accepted) return;
    g->keepRatio = dlg.keepRatio();
    setSize(GraphSize::Custom, dlg.size());
}

void GraphWindow::setSize(GraphSize mode, QSizeF size) {
    GraphSpec* g = graph();
    if (!g) return;
    g->sizeMode = mode;
    g->size = mode == GraphSize::Custom ? size : presetSize(mode);
    // a size asked by hand is to be seen
    if (auto* sub = qobject_cast<QMdiSubWindow*>(parentWidget()); sub && sub->isMaximized()) sub->showNormal();
    project_->notifyGraph(id_);
}

void GraphWindow::applySize() {
    GraphSpec* g = graph();
    auto* sub = qobject_cast<QMdiSubWindow*>(parentWidget());
    if (!g || !sub || !sub->isVisible()) return;
    if (sub->isMaximized() || sub->isMinimized()) {
        pending_ = !g->size.isEmpty();
        return;
    }
    pending_ = false;
    if (g->size.isEmpty()) {
        g->size = plot_->size();
        project_->trackGraph(id_, true);
        return;
    }
    for (int k = 0; k < 2 && plot_->size() != g->size.toSize(); ++k) sub->resize(sub->size() + g->size.toSize() - plot_->size());
}

void GraphWindow::checkSize() {
    checking_ = false;
    GraphSpec* g = graph();
    auto* sub = qobject_cast<QMdiSubWindow*>(parentWidget());
    if (!g || !sub || !sub->isVisible() || sub->isMaximized() || sub->isMinimized()) return;
    if (pending_) return applySize();
    if (g->size.isEmpty() || plot_->size() == g->size.toSize()) return;
    if (g->sizeMode != GraphSize::Custom) status_->setText(tx("Finestra ridimensionata: la dimensione del grafico ora è «Personalizzata»."));
    g->sizeMode = GraphSize::Custom;
    g->size = plot_->size();
    project_->graphEdited(id_);
}
