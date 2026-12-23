// Window of a layout: the page with its graphs, and the dialog that chooses
// them and how they are arranged.
#pragma once

#include <QCache>
#include <QDialog>
#include <QMap>
#include <QPixmap>
#include <QWidget>
#include <functional>

#include "app/PlotWidget.h"
#include "app/Project.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;

// The page. In the free arrangement the graphs are dragged, and resized by
// their lower right corner; dragging one in the other arrangements makes them free.
class LayoutView : public QWidget, public Picture {
    Q_OBJECT
public:
    LayoutView(Project* p, quint64 id, QWidget* parent = nullptr);

    void render(QPainter& p, const QRectF& target) override;
    QSizeF pictureSize() const override { return page().size(); }
    QString pictureName() const override;
    bool fixedShape() const override { return true; }

    QVector<QRectF> places() const;  // of the graphs, on the page
    QRectF page() const;             // everything drawn, indices too
    QRectF onScreen(int item) const;
    int itemAt(QPointF px) const;
    void refresh();  // graphs or their data changed

signals:
    void edited();
    void openRequested(quint64 graph);
    void menuRequested(const QPoint& global, const QPoint& at);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    Project* project_;
    quint64 id_;
    PlotWidget* painter_;  // never shown: draws the graphs
    QVector<QPixmap> cache_;
    int drag_ = -1;
    bool resizing_ = false, moved_ = false;
    QPointF start_;
    QRectF was_, dragPage_;  // the page does not move while dragging
    double dragZoom_ = 1;

    void view(QRectF& page, double& zoom, QPointF& origin) const;
    void drawIndex(QPainter& p, const LayoutSpec& l, int item, const QRectF& r) const;
    bool onCorner(int item, QPointF px) const;
};

// The graphs of the layout with the same intervals on X, on the left Y or on
// both: from the lowest to the highest number shown now, each in its own unit.
// Nothing changes, and err says why, when the quantities are not the same.
bool commonScale(Project& p, const LayoutSpec& l, bool x, bool y, QString* err);
void automaticScale(Project& p, const LayoutSpec& l);

class LayoutDialog : public QDialog {
    Q_OBJECT
public:
    // Works on the layout at once; closed with Annulla it puts back what was there.
    LayoutDialog(Project* p, quint64 id, QWidget* parent = nullptr);
    void reject() override;
    void done(int result) override;
    // From the button Scala comune.
    bool scaleTogether(bool x, bool y, QString* err);
    QVector<quint64> editedGraphs() const { return graphsBefore_.keys(); }
    void add(quint64 graph);
    void removeGraph(quint64 graph);

private:
    Project* project_;
    quint64 id_;
    LayoutSpec before_;
    QMap<quint64, GraphSpec> graphsBefore_;  // those changed from here
    bool loading_ = false;
    QComboBox *add_, *remove_, *type_, *index_, *span_;
    QPushButton *addButton_, *removeButton_, *up_, *down_;
    QListWidget* list_;
    QDoubleSpinBox *size_, *gap_;
    QCheckBox *bold_, *clear_;

    LayoutSpec* spec() const { return project_->layout(id_); }
    void load(int row);
    void changed(int row);
    void move(int by);
    void hold();
};

class LayoutWindow : public QWidget {
    Q_OBJECT
public:
    LayoutWindow(Project* p, quint64 id, QWidget* parent = nullptr);
    quint64 layoutId() const { return id_; }
    LayoutView* view() const { return view_; }
    bool properties();  // the dialog; false when closed with Annulla
    void exportImage();
    // at: where the right click was; over a graph, also what changes it.
    void fillMenu(QMenu& m, QPointF at = {-1, -1});
    // Annulla and Ripeti, on the graphs last changed from here. False: nothing.
    bool step(bool back);

signals:
    void graphRequested(quint64 id);

private:
    Project* project_;
    quint64 id_;
    LayoutView* view_;
    QLabel* status_;
    PlotWidget* editor_;  // never shown: the graph that a dialog is changing
    QVector<quint64> lastEdited_;
    void showStatus();
    bool edit(int item);  // editor_ takes that graph, as large as it is here
    void change(const QVector<quint64>& graphs, const std::function<void()>& dialog);
};
