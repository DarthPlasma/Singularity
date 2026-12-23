// The report: a document on numbered pages with graphs, layouts, analyses,
// sheets, results and notes of the project, in the order chosen. The choices
// stay in the project; the contents are always those of now.
#pragma once

#include <QJsonObject>
#include <QPainter>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <functional>
#include <map>
#include <memory>

#include "app/AnalysisView.h"

class LayoutView;
class MainWindow;
class PlotWidget;
class Project;
class QWidget;

namespace pdf {

struct Item {
    enum Width { AsIs, Half, Full };
    QString kind;  // "graph", "layout", "analysis", "sheet", "note", "log", "heading", "text", "break"
    quint64 id = 0;
    QString caption;  // empty: the name in the project; of a "log" its title
    QString text;     // of "heading", "text", and the html of "log"
    int width = AsIs;
    int rows = 30;    // of a sheet at most, 0 = all
    int digits = 5;
    QVector<quint64> columns;  // empty: all those with something in them
    QVector<int> views = {0};  // pictures of an analysis
    bool table = true;         // and its results
};

struct Spec {
    QString title, author;
    bool date = true, landscape = false;
    QString paper = "A4";  // or "Letter"
    QVector<Item> items;
};
QJsonObject toJson(const Spec& s);
Spec fromJson(const QJsonObject& o);
Spec saved(const Project& p);          // the choices kept in the project
void keep(Project& p, const Spec& s);  // marks it as changed only if they are different
Spec suggested(const Project& p);      // what most would want: no long sheets

QString nameOf(const Project& p, const Item& i);  // empty: no longer in the project

// The windows of layouts and analyses, never shown, that draw their pictures.
// They hold while the project does not change.
class Sources {
public:
    explicit Sources(MainWindow& mw);
    ~Sources();
    PlotWidget* graph() { return graph_.get(); }
    LayoutView* layout(quint64 id);
    AnalysisView* analysis(quint64 id);  // nullptr: unknown
    MainWindow& mw() { return mw_; }

private:
    MainWindow& mw_;
    std::unique_ptr<PlotWidget> graph_;
    std::map<quint64, std::unique_ptr<LayoutView>> layouts_;
    std::map<quint64, std::unique_ptr<QWidget>> analyses_;
};

class Document {
public:
    Document(Sources& sources, const Spec& spec);
    int pages() const { return static_cast<int>(pages_.size()); }
    QSizeF pageSize() const { return page_; }  // in 1/96 inch
    void paint(QPainter& p, int page) const;
    int pageOf(int item) const { return item >= 0 && item < where_.size() ? where_[item] : 0; }  // where it starts
    bool write(const QString& path, QString* err) const;
    int missing() const { return missing_; }  // items no longer in the project

private:
    friend class Composer;
    using Op = std::function<void(QPainter&)>;
    QSizeF page_;
    Spec spec_;
    QVector<QVector<Op>> pages_;
    QVector<int> where_;
    int missing_ = 0;
};

QString plainNumber(double v, int digits);       // 1,5·10⁻⁶
QString withError(double v, double e, int digits);  // as many digits as the error allows

}  // namespace pdf
