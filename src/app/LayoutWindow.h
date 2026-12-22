// Window of a layout: the page with its graphs, and the dialog that chooses
// them and how they are arranged.
#pragma once

#include <QCache>
#include <QDialog>
#include <QPixmap>
#include <QWidget>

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
    void menuRequested(const QPoint& global);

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

class LayoutDialog : public QDialog {
    Q_OBJECT
public:
    // Works on the layout at once; closed with Annulla it puts back what was there.
    LayoutDialog(Project* p, quint64 id, QWidget* parent = nullptr);
    void reject() override;
    void add(quint64 graph);
    void removeGraph(quint64 graph);

private:
    Project* project_;
    quint64 id_;
    LayoutSpec before_;
    bool loading_ = false;
    QComboBox *add_, *remove_, *type_, *index_, *span_;
    QPushButton *addButton_, *removeButton_, *up_, *down_;
    QListWidget* list_;
    QDoubleSpinBox* size_;
    QCheckBox* bold_;

    LayoutSpec* spec() const { return project_->layout(id_); }
    void load(int row);
    void changed(int row);
    void move(int by);
};

class LayoutWindow : public QWidget {
    Q_OBJECT
public:
    LayoutWindow(Project* p, quint64 id, QWidget* parent = nullptr);
    quint64 layoutId() const { return id_; }
    LayoutView* view() const { return view_; }
    bool properties();  // the dialog; false when closed with Annulla
    void exportImage();
    void fillMenu(QMenu& m);

signals:
    void graphRequested(quint64 id);

private:
    Project* project_;
    quint64 id_;
    LayoutView* view_;
    QLabel* status_;
    void showStatus();
};
