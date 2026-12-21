#include "app/Lang.h"
#include "app/GraphWindow.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QSettings>
#include <QVBoxLayout>

#include "app/Dialogs.h"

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
    connect(plot_, &PlotWidget::propertiesRequested, this, &GraphWindow::properties);
    connect(plot_, &PlotWidget::exportRequested, this, &GraphWindow::exportImage);
    connect(p, &Project::sheetChanged, plot_, [this] { plot_->update(); });
    connect(p, &Project::graphChanged, plot_, [this](quint64 g) {
        if (g == id_) {
            plot_->setGraph(project_->graph(id_));
            plot_->update();
        }
    });
    status_->setText(tx("Rotella: zoom · trascina: sposta · Maiusc+trascina: zoom su un rettangolo · doppio clic: scala automatica"));
}

void GraphWindow::properties(int layer) {
    GraphSpec* g = graph();
    if (!g) return;
    GraphPropertiesDialog dlg(*g, layer, this);
    if (dlg.exec() != QDialog::Accepted) return;
    *g = dlg.graph();
    project_->notifyGraph(id_);
}

void GraphWindow::exportImage() {
    GraphSpec* g = graph();
    if (!g) return;
    QSettings st;
    QString dir = st.value("exportDir").toString();
    QString sel;
    QString path = QFileDialog::getSaveFileName(this, tx("Esporta grafico"), dir + "/" + g->name + ".png",
                                                tx("PNG (*.png);;SVG (*.svg);;PDF (*.pdf);;JPEG (*.jpg)"), &sel);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += sel.contains("svg") ? ".svg" : sel.contains("pdf") ? ".pdf" : sel.contains("jpg") ? ".jpg" : ".png";
    st.setValue("exportDir", QFileInfo(path).absolutePath());
    QString err;
    int w = std::max(plot_->width(), 640), h = std::max(plot_->height(), 480);
    if (!plot_->exportTo(path, w, h, &err)) QMessageBox::warning(this, tx("Esporta grafico"), err);
}
