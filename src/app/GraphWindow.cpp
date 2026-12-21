#include "app/Lang.h"
#include "app/GraphWindow.h"

#include <QLabel>
#include <QVBoxLayout>

#include "app/Dialogs.h"
#include "app/PlotDialogs.h"

GraphWindow::GraphWindow(Project* p, quint64 id, QWidget* parent) : QWidget(parent), project_(p), id_(id) {
    plot_ = new PlotWidget(this);
    plot_->setGraph(p->graph(id));
    plot_->setProvider([p](const SeriesSpec& s, PlotWidget::Data& d) { return p->seriesData(s, d); });
    status_ = new QLabel(" ");
    status_->setStyleSheet("color:#555; padding:2px 6px;");
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(plot_, 1);
    lay->addWidget(status_);
    connect(plot_, &PlotWidget::hover, status_, &QLabel::setText);
    connect(plot_, &PlotWidget::edited, this, [this] { project_->setModified(); });
    connect(plot_, &PlotWidget::propertiesRequested, this, [this](int l) { properties(l); });
    connect(plot_, &PlotWidget::addSeriesRequested, this, [this](int l) { properties(l, true); });
    connect(plot_, &PlotWidget::exportRequested, this, &GraphWindow::exportImage);
    connect(p, &Project::sheetChanged, plot_, [this] { plot_->update(); });
    connect(p, &Project::graphChanged, plot_, [this](quint64 g) {
        if (g == id_) {
            plot_->setGraph(project_->graph(id_));
            plot_->update();
        }
    });
    status_->setText(tx("Rotella: zoom (su un asse: solo quello) · trascina: sposta · Maiusc+trascina: zoom su un rettangolo · doppio clic: scala automatica"));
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
