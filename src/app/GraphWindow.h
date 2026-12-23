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
    ~GraphWindow() override;
    quint64 graphId() const { return id_; }
    GraphSpec* graph() const { return project_->graph(id_); }
    PlotWidget* plot() const { return plot_; }

    void properties(int layer = 0, bool addSeries = false);
    void exportImage();
    void setSize(GraphSize mode, QSizeF size = {});  // the window follows
    void askSize();
    void axisStyle(int layer, int axis);
    void circuit(int layer);  // the box with an equivalent circuit
    // Makes the window as big as the size of the graph; the first time takes the window's.
    void applySize();

signals:
    void layoutRequested(quint64 graph);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;  // a drag is a single step to undo

private:
    bool dragging_ = false;
    void endDrag();
    bool pending_ = false;   // a size to be given when the window is no longer maximized
    bool checking_ = false;  // checkSize() is about to run
    void checkSize();        // resized by hand: the size becomes a custom one
    void fillMenu(QMenu& m);
    Project* project_;
    quint64 id_;
    PlotWidget* plot_;
    QLabel* status_;
    QLabel* warning_;  // units or quantities mixed on an axis; not in the exported picture
    void checkUnits();
};
