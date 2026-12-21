// Graph window: a PlotWidget bound to a GraphSpec of the project.
#pragma once

#include <QWidget>

#include "app/PlotWidget.h"
#include "app/Project.h"

class QLabel;

class GraphWindow : public QWidget {
    Q_OBJECT
public:
    GraphWindow(Project* p, quint64 graphId, QWidget* parent = nullptr);
    quint64 graphId() const { return id_; }
    GraphSpec* graph() const { return project_->graph(id_); }
    PlotWidget* plot() const { return plot_; }

    void properties(int layer = 0, bool addSeries = false);
    void exportImage();

private:
    Project* project_;
    quint64 id_;
    PlotWidget* plot_;
    QLabel* status_;
};
